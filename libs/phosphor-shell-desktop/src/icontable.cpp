// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "icontable.h"

#include <PhosphorShellDesktop/IconKind.h>

#include <QSet>

#include <algorithm>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace PhosphorShellDesktop {

namespace {
/// False for the trash. Its row is there also when the folder shows nothing. This reads the source, so ask only until
/// the first file.
bool isFile(const QModelIndex& index)
{
    const int kindRole = index.model()->roleNames().key("kind", -1);
    return kindRole < 0 || index.data(kindRole).toInt() != IconKind::Trash;
}

/// So many arrangements of the monitors are kept in memory.
constexpr std::size_t kMaxPictures = 8;

} // namespace

IconTable::IconTable(PlaceBook saved, std::chrono::milliseconds wait)
    : patience(wait)
    , book(std::move(saved))
{
    for (const SavedPlace& place : std::as_const(book.places)) {
        lastGone = std::max(lastGone, place.goneNumber);
    }
}

bool IconTable::takeGrids(const QList<DesktopMonitor>& given, bool alignToGrid)
{
    std::vector<DesktopMonitor> present = orderedMonitors(given);
    const bool alignChanged = std::exchange(align, alignToGrid) != alignToGrid;
    if (present == monitors) {
        return alignChanged;
    }

    std::erase_if(pictures, [this](const Picture& picture) {
        return picture.monitors == monitors;
    });
    if (pictures.size() >= kMaxPictures) {
        pictures.erase(pictures.begin());
    }
    Picture last{monitors, {}};
    last.places.reserve(qsizetype(entries.size()));
    for (const Entry& entry : entries) {
        last.places.insert(entry.name, entry.place);
    }
    pictures.push_back(std::move(last));

    std::vector<int> now(monitors.size());
    for (int i = 0; i < int(monitors.size()); ++i) {
        now[i] = sameMonitor(monitors, i, present);
    }
    const auto known = std::ranges::find(pictures, present, &Picture::monitors);
    for (Entry& entry : entries) {
        if (known != pictures.end() && known->places.contains(entry.name)) {
            entry.place = known->places.value(entry.name);
        } else if (entry.place.isSet()) {
            entry.place.monitor = now[entry.place.monitor];
        }
    }
    left.clear();
    monitors = std::move(present);
    bookChanged = refreshMonitors(book, monitors) || bookChanged;
    return true;
}

int IconTable::monitorNamed(const QString& name) const
{
    const auto monitor = std::ranges::find(monitors, name, &DesktopMonitor::name);
    return monitor == monitors.end() ? -1 : int(monitor - monitors.begin());
}

bool IconTable::isTaken(const Placement& place) const
{
    return std::ranges::any_of(entries, [&place](const Entry& entry) {
        return entry.place.monitor == place.monitor && wholeCell(entry.place.cell) == wholeCell(place.cell);
    });
}

void IconTable::giveBack(const Placement& place)
{
    if (!place.isSet()) {
        return;
    }
    const auto isThere = [&place](int monitor, const Cell& cell) {
        return monitor == place.monitor && wholeCell(cell) == wholeCell(place.cell);
    };
    for (Entry& entry : entries) {
        if (!isThere(entry.place.monitor, entry.place.cell)) {
            continue;
        }
        const auto saved = book.places.constFind(entry.name);
        const bool isGuest =
            saved == book.places.cend() || !isThere(findMonitor(book.monitors, saved->monitor, monitors), saved->cell);
        if (isGuest) {
            entry.place = {};
        } else if (entry.isInFirstFree && !entry.newUntil.hasExpired()) {
            book.places.erase(saved);
            bookChanged = true;
            entry.place = {};
        }
    }
}

void IconTable::renumber()
{
    indexOf.clear();
    indexOf.reserve(qsizetype(entries.size()));
    for (int i = 0; i < int(entries.size()); ++i) {
        indexOf.insert(entries[i].name, i);
    }
}

void IconTable::savePlace(const Entry& entry)
{
    const SavedPlace place{recordMonitor(book, monitors, entry.place.monitor), rounded(entry.place.cell), 0};
    const auto saved = book.places.constFind(entry.name);
    if (saved == book.places.cend() || *saved != place) {
        book.places.insert(entry.name, place);
        bookChanged = true;
    }
}

void IconTable::dropGoneUnder(const std::vector<int>& moved)
{
    std::set<std::tuple<int, double, double>> cells;
    const auto cellOf = [](const SavedPlace& place) {
        const Cell cell = wholeCell(place.cell);
        return std::tuple(place.monitor, cell.column, cell.row);
    };
    for (const int entry : moved) {
        cells.insert(cellOf(book.places.value(entries[entry].name)));
    }
    book.places.removeIf([&](const auto& place) {
        return place->goneNumber != 0 && cells.contains(cellOf(*place)) && !renames.contains(place.key())
            && !expected.contains(place.key());
    });
}

bool IconTable::saveExpected(const QByteArray& name, const Expected& place)
{
    const int monitor = monitorNamed(place.monitor);
    if (monitor < 0 || monitors[monitor].columns == 0 || monitors[monitor].rows == 0) {
        return false;
    }
    const Cell cell{std::clamp(place.cell.column, 0.0, double(monitors[monitor].columns - 1)),
                    std::clamp(place.cell.row, 0.0, double(monitors[monitor].rows - 1))};
    savePlace({name, {monitor, align ? wholeCell(cell) : cell}, {}, {}});
    return true;
}

void IconTable::carry(const QByteArray& from, const QByteArray& to)
{
    const auto saved = book.places.constFind(from);
    const bool wasSaved = saved != book.places.cend();
    if (wasSaved) {
        SavedPlace place = *saved;
        place.goneNumber = 0;
        book.places.remove(from);
        book.places.insert(to, place);
        bookChanged = true;
    }
    for (Picture& picture : pictures) {
        if (picture.places.contains(from)) {
            picture.places.insert(to, picture.places.take(from));
        }
    }

    std::optional<Expected> wanted;
    if (expected.contains(from)) {
        wanted = expected.take(from);
    }
    const int source = indexOf.value(from, -1);
    const int target = indexOf.value(to, -1);
    const Left last = left.take(from);
    if (source >= 0 && target >= 0) {
        entries[target].place = entries[source].place;
        entries[target].isInFirstFree = false;
        entries.erase(entries.begin() + source);
        renumber();
    } else if (source >= 0) {
        entries[source].name = to;
        renumber();
        nameChanges.emplace_back(from, to);
    } else if (target >= 0 && (wasSaved || last.place.isSet())) {
        // The new name is there already and got a place of its own.
        entries[target].place = {};
        entries[target].isInFirstFree = false;
        giveBack(last.place);
        if (last.place.isSet() && !isTaken(last.place)) {
            entries[target].place = last.place;
        }
    } else if (last.place.isSet()) {
        left.insert(to, last);
    }
    if (wanted) {
        want(to, *wanted);
    }
}

QByteArray IconTable::renamed(QByteArray name) const
{
    const auto rename = renames.constFind(name);
    return rename == renames.cend() || rename->isReplace || rename->isOldNameGone ? name : rename->to;
}

QByteArrayList IconTable::awaitedNames() const
{
    QByteArrayList names;
    for (const Rename& rename : renames) {
        if (!rename.isReplace && !rename.sawNewName && !rename.deadline.hasExpired()) {
            names.append(rename.to);
        }
    }
    return names;
}

void IconTable::settleRenames(const QHash<QByteArray, QModelIndex>& present)
{
    QByteArrayList names = renames.keys();
    std::ranges::sort(names, {}, [this](const QByteArray& name) {
        return renames.value(name).number;
    });
    for (const QByteArray& from : names) {
        Rename& rename = renames[from];
        const QByteArray to = rename.to;
        const auto row = present.constFind(from);
        rename.isOldNameGone = rename.isOldNameGone || (rename.sawOldName && row == present.cend());
        if (row != present.cend() && !rename.isReplace && rename.sawOldRow && rename.oldRow != *row) {
            rename.isOldNameGone = true; // a program wrote a new file with the old name
        }
        const bool hasOldName = row != present.cend() && !rename.isOldNameGone;
        rename.sawOldName = rename.sawOldName || hasOldName;
        const bool hasNewName = present.contains(to);
        if (hasOldName && !rename.sawOldRow) {
            rename.oldRow = *row;
            rename.sawOldRow = true;
        }
        const bool isOver = rename.deadline.hasExpired();
        bool isDone = hasNewName && !hasOldName;
        if (rename.isReplace) {
            if (isDone) {
                carry(from, to);
            }
        } else {
            isDone = isDone || (!hasNewName && rename.sawNewName); // the file went away again
            rename.sawNewName = hasNewName;
            if (isOver && !isDone && hasOldName && !hasNewName) {
                carry(to, from); // there was no rename
            }
        }
        if (isDone || isOver) {
            renames.remove(from);
        }
    }
}

void IconTable::takeRows(std::vector<SourceRow> rows, bool isComplete)
{
    rawNames.clear();
    for (const auto& [name, index] : rows) {
        rawNames.insert(name);
    }
    vanished.removeIf([this](const auto& name) {
        return rawNames.contains(name.key());
    });
    for (const QByteArray& name : std::as_const(seenNames)) {
        if (!rawNames.contains(name)) {
            vanished.insert(name, {seenNames, QDeadlineTimer(patience)});
        }
    }
    seenNames = rawNames;
    // While a rename is on its way, the source can show the old name, both
    // names or none. All of them are one entry with the new name.
    if (!renames.isEmpty()) {
        QHash<QByteArray, QModelIndex> present;
        present.reserve(qsizetype(rows.size()));
        for (const auto& [name, index] : rows) {
            present.insert(name, index);
        }
        settleRenames(present);
        std::erase_if(rows, [&](auto& row) {
            const QByteArray to = renamed(row.first);
            if (to == row.first) {
                return false;
            }
            const bool isDouble = present.contains(to);
            present.insert(to, row.second);
            row.first = to;
            return isDouble;
        });
    }
    takeEntries(rows, isComplete);
}

void IconTable::takeEntries(const std::vector<SourceRow>& rows, bool isComplete)
{
    const auto show = [](Entry& entry, const QModelIndex& index) {
        if (entry.source != index) {
            entry.source = index;
        }
    };
    QHash<QByteArray, int> numbers;
    numbers.reserve(qsizetype(rows.size()));

    waitingNames.clear();
    if (!isComplete) {
        for (int i = 0; i < int(rows.size()); ++i) {
            numbers.insert(rows[i].first, i);
            if (!indexOf.contains(rows[i].first)) {
                waitingNames.append(rows[i].first);
            }
        }
        for (Entry& entry : entries) {
            const int row = numbers.value(entry.name, -1);
            show(entry, row < 0 ? QModelIndex() : rows[row].second);
        }
        return;
    }

    std::vector<Entry> now;
    now.reserve(rows.size());
    std::vector<bool> isKept(entries.size());
    std::vector<int> back;
    for (const auto& [rowName, index] : rows) {
        // A source with text names can have the same name twice. A slash is in
        // no file name, so the second one gets a name that is not saved.
        QByteArray name = rowName;
        for (int number = 2; numbers.contains(name); ++number) {
            name = rowName + '/' + QByteArray::number(number);
        }
        numbers.insert(name, int(now.size()));
        const int known = indexOf.value(name, -1);
        if (known >= 0) {
            isKept[known] = true;
            now.push_back(std::move(entries[known]));
            show(now.back(), index);
            continue;
        }
        now.push_back({name, {}, index, bookIsChecked ? QDeadlineTimer(patience) : QDeadlineTimer()});
        const auto wanted = expected.constFind(name);
        if (wanted != expected.cend()) {
            saveExpected(name, *wanted);
            expected.erase(wanted);
        } else if (left.contains(name)) {
            back.push_back(int(now.size()) - 1);
        }
        const auto saved = book.places.find(name);
        if (saved != book.places.end() && saved->goneNumber != 0) {
            saved->goneNumber = 0;
            bookChanged = true;
        }
    }

    // The files that go away in one update have the same number.
    const qint64 number = std::min(lastGone + 1, kMaxGoneNumber);
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (isKept[i]) {
            continue;
        }
        Entry& entry = entries[i];
        if (std::ranges::any_of(renames, [&entry](const Rename& rename) {
                return rename.to == entry.name && !rename.isReplace;
            })) {
            // Its new name is about to appear, so it keeps its cell.
            entry.source = QPersistentModelIndex();
            numbers.insert(entry.name, int(now.size()));
            now.push_back(std::move(entry));
            continue;
        }
        const auto saved = book.places.find(entry.name);
        if (saved != book.places.end()) {
            markGone(*saved, number);
        }
        left.insert(entry.name, {entry.place, QDeadlineTimer(patience), entry.isInFirstFree});
    }
    entries = std::move(now);
    indexOf = std::move(numbers);

    for (const int entry : back) {
        const Left last = left.take(entries[entry].name);
        giveBack(last.place);
        if (last.place.isSet() && !isTaken(last.place)) {
            entries[entry].place = last.place;
            entries[entry].isInFirstFree = last.isInFirstFree;
            // The icon that left the cell first owns it, so a later one does not get it back.
            left.removeIf([&last](const auto& other) {
                return other->place.monitor == last.place.monitor
                    && wholeCell(other->place.cell) == wholeCell(last.place.cell) && last.deadline < other->deadline;
            });
        }
    }
    if (!bookIsChecked) {
        for (auto place = book.places.begin(); place != book.places.end(); ++place) {
            if (place->goneNumber == 0 && !indexOf.contains(place.key())) {
                markGone(*place, number);
            }
        }
        bookIsChecked = true;
    }
    const bool hasFiles = std::ranges::any_of(rows, [](const SourceRow& row) {
        return isFile(row.second);
    });
    if (hasFiles && pruneGone(book)) {
        bookChanged = true;
    }
}

void IconTable::markGone(SavedPlace& place, qint64 number)
{
    place.goneNumber = number;
    lastGone = number;
    bookChanged = true;
}

qint64 IconTable::nextUpdate() const
{
    qint64 next = -1;
    for (const Rename& waiting : renames) {
        const qint64 wait = waiting.deadline.remainingTime();
        next = next < 0 ? wait : std::min(next, wait);
    }
    return next;
}

void IconTable::placeAll(bool gridsChanged)
{
    std::vector<QByteArray> names;
    std::vector<Placement> before;
    names.reserve(entries.size());
    before.reserve(entries.size());
    for (const Entry& entry : entries) {
        names.push_back(entry.name);
        before.push_back(entry.place);
    }
    const Layout layout = placeEntries({monitors, names, book, before, align, gridsChanged});
    for (std::size_t i = 0; i < entries.size(); ++i) {
        entries[i].place = layout.places[i];
    }
    for (const int entry : layout.toSave) {
        entries[entry].isInFirstFree = true;
        savePlace(entries[entry]);
    }
}

std::vector<Placement> IconTable::places() const
{
    std::vector<Placement> places;
    places.reserve(entries.size());
    for (const Entry& entry : entries) {
        places.push_back(entry.place);
    }
    return places;
}

bool IconTable::move(const QByteArrayList& names, Placement target, bool onlyFromOthers, bool isComplete)
{
    std::vector<int> group;
    QSet<int> known;
    for (const QByteArray& name : names) {
        const int entry = indexOf.value(name, -1);
        if (entry < 0 || known.contains(entry) || !entries[entry].place.isSet()
            || (onlyFromOthers && entries[entry].place.monitor == target.monitor)) {
            continue;
        }
        known.insert(entry);
        group.push_back(entry);
    }
    const std::vector<Placement> moved = moveGroup(monitors, places(), group, target, align);
    std::vector<int> changed;
    for (const int number : group) {
        Entry& entry = entries[number];
        if (entry.place != moved[number]) {
            entry.place = moved[number];
            entry.newUntil = {};
            entry.isInFirstFree = false;
            savePlace(entry);
            changed.push_back(number);
        }
    }
    // When the source has no files, they can be away for a moment only.
    const bool hasFiles = std::ranges::any_of(entries, [](const Entry& entry) {
        return entry.source.isValid() && isFile(entry.source);
    });
    if (isComplete && hasFiles && !changed.empty()) {
        dropGoneUnder(changed);
    }
    return !changed.empty();
}

void IconTable::sortOnce()
{
    const std::vector<Placement> ordered = inOrder(monitors, places());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (ordered[i].isSet()) {
            entries[i].place = ordered[i];
            entries[i].isInFirstFree = false;
            savePlace(entries[i]);
        }
    }
}

bool IconTable::isSorted() const
{
    const std::vector<Placement> ordered = inOrder(monitors, places());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (ordered[i].isSet() && !(ordered[i] == entries[i].place)) {
            return false;
        }
    }
    return true;
}

void IconTable::cleanUp()
{
    for (Entry& entry : entries) {
        const auto saved = book.places.find(entry.name);
        if (!entry.place.isSet() || saved == book.places.end()) {
            continue;
        }
        const Cell cell = wholeCell(entry.place.cell);
        entry.place.cell = cell;
        // An icon that is only a guest here keeps its saved place.
        const int home = findMonitor(book.monitors, saved->monitor, monitors);
        if (home == entry.place.monitor && wholeCell(saved->cell) == cell && saved->cell != cell) {
            saved->cell = cell;
            bookChanged = true;
        }
    }
}

bool IconTable::rename(const QByteArray& from, const QByteArray& to)
{
    if (const auto open = renames.constFind(to); open != renames.cend() && open->isReplace) {
        // `to` is the name of another file now, so the replace is over.
        const QByteArray target = open->to;
        renames.erase(open);
        carry(to, target);
    }
    Rename rename{.to = to, .deadline = QDeadlineTimer(patience), .number = ++lastRename, .oldRow = {}};
    const int source = indexOf.value(from, -1);
    const bool wasSeen = seenNames.contains(from);
    rename.sawNewName = seenNames.contains(to);
    rename.sawOldName = rawNames.contains(from);
    rename.isOldNameGone = !rename.sawOldName && vanished.contains(from);
    const bool wereBothSeen = wasSeen && rename.sawNewName;
    if (!wereBothSeen) {
        seenNames.remove(from); // or else a new file can have it
    }
    seenNames.insert(to);
    if (source >= 0) {
        rename.oldRow = entries[source].source;
        rename.sawOldRow = true;
        rename.isReplace = wereBothSeen && indexOf.contains(to);
    }
    if (!rename.isReplace) {
        carry(from, to);
    }
    // An open rename of the same file leads to the new name too, because the
    // source can still show each older name. So no new name is an old one of
    // another rename.
    for (auto open = renames.begin(); open != renames.end();) {
        if (open->to == from) {
            rename.sawOldRow = false; // the row of the entry is not its own
            if (open->sawNewName) {
                // The source showed `from` already, so a new file can have the
                // older name.
                open = renames.erase(open);
                continue;
            }
            open->to = to;
            open->sawNewName = rename.sawNewName;
            // The file has its first name again.
            rename.sawNewName = rename.sawNewName || (open.key() == to && rawNames.contains(to));
        }
        ++open;
    }
    if (const auto open = renames.find(to); open != renames.end()) {
        if (open->sawNewName || open->to == to) {
            renames.erase(open);
        } else {
            open->isOldNameGone = true; // its new name still comes
        }
    }
    renames.insert(from, rename);
    if (wasSeen) {
        return !wereBothSeen;
    }
    const auto last = vanished.constFind(from);
    return last != vanished.cend() && !last->beside.contains(to);
}

void IconTable::expect(const QByteArray& name, const QString& monitor, Cell cell)
{
    want(name, {monitor, cell, QDeadlineTimer(patience)});
}

void IconTable::want(const QByteArray& name, const Expected& wanted)
{
    const int known = indexOf.value(name, -1);
    if (known < 0 || entries[known].newUntil.hasExpired()) {
        expected.insert(name, wanted);
        return;
    }
    Entry& entry = entries[known];
    entry.newUntil = {};
    entry.isInFirstFree = false;
    if (saveExpected(name, wanted)) {
        entry.place = {};
    }
}

void IconTable::dropExpired()
{
    const auto isOver = [](const auto& waiting) {
        return waiting.value().deadline.hasExpired();
    };
    expected.removeIf(isOver);
    left.removeIf(isOver);
    vanished.removeIf(isOver);
}

QByteArrayList IconTable::lostNames() const
{
    QByteArrayList names;
    for (const Rename& rename : renames) {
        if (!rename.isReplace && !rename.sawNewName && rename.deadline.hasExpired()) {
            names.append(rename.to);
        }
    }
    return names;
}

} // namespace PhosphorShellDesktop
