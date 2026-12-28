// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "icontable.h"

#include <QSet>

#include <algorithm>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace PhosphorShellDesktop {

namespace {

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
        entries.erase(entries.begin() + source);
        renumber();
    } else if (source >= 0) {
        entries[source].name = to;
        renumber();
    } else if (target >= 0 && (wasSaved || last.place.isSet())) {
        // The new name is there already and got a place of its own.
        entries[target].place = {};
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
    // rename() keeps the names free of a circle.
    for (auto next = renames.constFind(name); next != renames.cend() && !next->isReplace;
         next = renames.constFind(name)) {
        name = next->to;
    }
    return name;
}

void IconTable::settleRenames(const QHash<QByteArray, QModelIndex>& present)
{
    // The last name of each one first, because a rename can follow another.
    std::vector<std::pair<QByteArray, QByteArray>> names;
    for (auto rename = renames.cbegin(); rename != renames.cend(); ++rename) {
        names.emplace_back(rename.key(), renamed(rename->to));
    }
    for (const auto& [from, to] : names) {
        Rename& rename = renames[from];
        const auto row = present.constFind(from);
        const bool hasOldName = row != present.cend();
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
            // A program can write a new file with the old name at once.
            isDone = isDone || (hasNewName && rename.oldRow != *row);
            if (isOver && !isDone && hasOldName) {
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

    if (!isComplete) {
        for (int i = 0; i < int(rows.size()); ++i) {
            numbers.insert(rows[i].first, i);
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
        if (std::ranges::contains(renames, entry.name, &Rename::to)) {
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
        left.insert(entry.name, {entry.place, QDeadlineTimer(patience)});
    }
    entries = std::move(now);
    indexOf = std::move(numbers);

    for (const int entry : back) {
        const Left last = left.take(entries[entry].name);
        if (last.place.isSet() && !isTaken(last.place)) {
            entries[entry].place = last.place;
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
    if (!rows.empty() && pruneGone(book)) {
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
            savePlace(entry);
            changed.push_back(number);
        }
    }
    // Without rows, the files can be away for a moment only.
    const bool hasRows = std::ranges::any_of(entries, [](const Entry& entry) {
        return entry.source.isValid();
    });
    if (isComplete && hasRows && !changed.empty()) {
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
            savePlace(entries[i]);
        }
    }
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

void IconTable::rename(const QByteArray& from, const QByteArray& to)
{
    Rename rename{.to = to, .deadline = QDeadlineTimer(patience), .oldRow = {}};
    const int source = indexOf.value(from, -1);
    if (source >= 0) {
        rename.oldRow = entries[source].source;
        rename.sawOldRow = true;
        rename.isReplace = indexOf.contains(to);
    }
    if (!rename.isReplace) {
        carry(from, to);
    }
    // The new name is the last one now, so there is no circle.
    renames.remove(to);
    renames.insert(from, rename);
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
}

} // namespace PhosphorShellDesktop
