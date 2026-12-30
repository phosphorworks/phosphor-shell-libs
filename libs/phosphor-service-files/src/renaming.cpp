// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "renaming.h"

#include "actionfolder.h"
#include "nametext.h"

#include <PhosphorServiceFiles/FileName.h>

#include <QHash>
#include <QSet>

#include <algorithm>
#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

/// The characters that Unicode calls "Default_Ignorable_Code_Point".
bool isIgnorable(char32_t character)
{
    static constexpr std::pair<char32_t, char32_t> kRanges[] = {
        {0x00AD, 0x00AD},   {0x034F, 0x034F},   {0x061C, 0x061C}, {0x115F, 0x1160}, {0x17B4, 0x17B5},
        {0x180B, 0x180F},   {0x200B, 0x200F},   {0x202A, 0x202E}, {0x2060, 0x206F}, {0x3164, 0x3164},
        {0xFE00, 0xFE0F},   {0xFEFF, 0xFEFF},   {0xFFA0, 0xFFA0}, {0xFFF0, 0xFFF8}, {0x1BCA0, 0x1BCA3},
        {0x1D173, 0x1D17A}, {0xE0000, 0xE0FFF},
    };
    return std::ranges::any_of(kRanges, [character](const auto& range) {
        return character >= range.first && character <= range.second;
    });
}

/// Two names with one key can be one name on a disk that ignores case. Such a disk can ignore
/// characters that nobody sees too.
QString caseKey(const QByteArray& name)
{
    QList<uint> characters = decodeUtf8(name).normalized(QString::NormalizationForm_D).toCaseFolded().toUcs4();
    characters.removeIf([](uint character) {
        return isIgnorable(character);
    });
    return QString::fromUcs4(reinterpret_cast<const char32_t*>(characters.constData()), characters.size());
}

QString renameText(const QByteArray& from, const QByteArray& to)
{
    return QStringLiteral("Cannot rename %1 to %2").arg(quotedName(from), quotedName(to));
}

/// Where an entry is after its last step.
struct Place
{
    QByteArray name;
    NodeId id;
    std::optional<ActionProblem> problem = {};
    /// The new name was taken, and the entry has its old one.
    bool isTaken = false;
};

/// After an error of the rename. A network disk can do a rename and still report one, so the
/// disk tells where the entry is.
Place placeAfterError(const Descriptor& folder, const RenamedEntry& entry, const HeldEntry& held, int error,
                      const QString& what)
{
    const auto old = freshNodeAt(folder.get(), entry.from);
    if (old && held.is(*old) && !held.hasLeft(*old)) {
        return {entry.from, entry.id, renameProblem(folder, error, what), error == EEXIST};
    }
    const auto now = freshNodeAt(folder.get(), entry.to);
    if (now && held.is(*now)) {
        return {entry.to, now->id};
    }
    if (!old && old.error() != ENOENT) {
        return {entry.from, entry.id, renameProblem(folder, error, what)};
    }
    if (!now && now.error() == ENOENT) {
        return {entry.from, entry.id, old ? changedProblem(what) : systemProblem(folder, ENOENT, what)};
    }
    const QString place = QLatin1String(". It can have the name ") + quotedName(entry.to) + QLatin1String(" now");
    if (now && (error == EEXIST || error == ENOENT)) {
        // Most likely, another program has the name, and the rename did nothing. So the file there is
        // not for the undo.
        ActionProblem problem = old ? changedProblem(what) : systemProblem(folder, ENOENT, what);
        problem.reason += place;
        return {entry.from, entry.id, std::move(problem)};
    }
    // The new name was free before. So this can be the file that another program put at the old name
    // just before the rename.
    ActionProblem problem = renameProblem(folder, error, what);
    problem.leftAt = entry.to;
    problem.reason += place;
    return {entry.to, now ? now->id : entry.id, std::move(problem)};
}

/// Renames an entry only while it is the one with this id. When another program replaces it
/// at that moment, the file of that program goes back. But a file of `callIds` stays, because
/// another program can have exchanged it with the entry after the rename. The way back would
/// then give it the old name of the entry.
Place renameOnce(const Descriptor& folder, const RenamedEntry& entry, const std::vector<NodeId>& callIds)
{
    const QString what = renameText(entry.from, entry.to);
    const HeldEntry held(folder.get(), entry.from);
    if (!held.node()) {
        return {entry.from, entry.id, systemProblem(folder, held.node().error(), what)};
    }
    if (held.node()->id != entry.id) {
        return {entry.from, entry.id, changedProblem(what)};
    }
    const int fd = folder.get();
    if (const auto moved = moveKnown(fd, entry.from, fd, entry.to, entry.id); !moved) {
        return placeAfterError(folder, entry, held, moved.error(), what);
    }
    const auto after = freshNodeAt(fd, entry.to);
    if (!after || held.is(*after)) {
        return {entry.to, after ? after->id : entry.id};
    }
    Place place{entry.from, entry.id, changedProblem(what)};
    const bool isBack =
        !std::ranges::contains(callIds, after->id) && moveKnown(fd, entry.to, fd, entry.from, after->id).has_value();
    // Another program can have taken its file away.
    if (!isBack && canBeThere(fd, entry.to)) {
        place.name = entry.to;
        place.id = after->id;
        tellNewName(*place.problem, entry.to, entry.from);
    }
    return place;
}

/// Gives the entry the next free name. `number` is the last one that is used.
Place renameToNext(const Descriptor& folder, RenamedEntry entry, const NumberedName& numbered,
                   const QHash<QString, int>& oldNames, const std::vector<NodeId>& callIds, int& number, int lastNumber)
{
    while (number < lastNumber) {
        entry.to = numbered.withEachNumber(++number);
        if (entry.to == entry.from) {
            return {entry.from, entry.id};
        }
        const QString key = caseKey(entry.to);
        const int own = key == caseKey(entry.from) ? 1 : 0;
        if (oldNames.value(key) > own) {
            continue;
        }
        const auto taken = nodeAt(folder.get(), entry.to);
        if (taken) {
            continue;
        }
        if (taken.error() != ENOENT) {
            return {entry.from, entry.id, systemProblem(folder, taken.error(), renameText(entry.from, entry.to))};
        }
        Place place = renameOnce(folder, entry, callIds);
        if (!place.isTaken) {
            return place;
        }
    }
    return {entry.from, entry.id,
            ActionProblem{.error = FileActionError::Exists,
                          .reason = QLatin1String("Cannot rename ") + quotedName(entry.from)
                              + QLatin1String(": each number of the name ") + quotedName(numbered.stem)
                              + QLatin1String(" is taken")}};
}

void addFailure(RenamedEntries& result, const QByteArray& name, ActionProblem problem)
{
    if (result.failures.isEmpty()) {
        result.nameError = problem.nameError;
    }
    result.failures.append(failureOf(name, std::move(problem)));
}

/// Looks at the disk after the last step. `places` has the place of each of `names`.
RenamedEntries resultOf(const Descriptor& folder, const std::vector<QByteArray>& names, std::vector<Place> places)
{
    RenamedEntries result;
    for (std::size_t i = 0; i < places.size(); ++i) {
        const QByteArray& from = names[i];
        Place& place = places[i];
        if (!place.problem || place.name != from) {
            const auto now = freshNodeAt(folder.get(), place.name);
            if (now || now.error() != ENOENT) {
                result.entries.push_back({from, place.name, now ? now->id : place.id});
                if (place.name != from) {
                    result.undo.entries.push_back({from, place.name, place.id});
                }
            } else if (!place.problem) {
                place.problem = systemProblem(folder, ENOENT, renameText(from, place.name));
            }
        }
        if (place.problem) {
            addFailure(result, from, std::move(*place.problem));
        }
    }
    return result;
}

/// On a disk that ignores case, two names of the call can be one entry. Only the name that
/// is in the folder counts then. Two hard links are both in the folder.
void refuseWrongSpellings(const Descriptor& folder, const std::vector<QByteArray>& names,
                          const QHash<QString, int>& oldNames, RenamedEntries& result)
{
    QSet<QByteArray> wrong;
    for (const QByteArray& name : names) {
        if (oldNames.value(caseKey(name)) > 1) {
            wrong.insert(name);
        }
    }
    if (wrong.isEmpty()) {
        return;
    }
    const Listing listing = openListing(folder.get());
    while (const char* const name = listing ? nextName(listing) : nullptr) {
        wrong.remove(name);
    }
    const int error = errno != 0 ? errno : ENOENT; // 0 at the end of the list
    for (const QByteArray& name : names) {
        if (wrong.contains(name)) {
            addFailure(result, name, systemProblem(folder, error, QLatin1String("Cannot rename ") + quotedName(name)));
        }
    }
}

} // namespace

HeldEntry::HeldEntry(int folder, const QByteArray& name)
    : m_file(::openat(folder, name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC))
    , m_node(m_file.isValid() ? nodeOf(m_file.get()) : std::unexpected(errno))
{
}

bool HeldEntry::is(const Node& now) const
{
    if (!m_node || now.id == m_node->id) {
        return m_node.has_value();
    }
    // A disk that finds an open entry by its path can tell of another file there. So all that
    // a rename keeps must be the same.
    const auto open = freshNodeOf(m_file.get());
    NodeId known = m_node->id;
    known.inode = now.id.inode;
    return open && open->id == now.id && now.id == known && (now.mode & S_IFMT) == (m_node->mode & S_IFMT)
        && now.size == m_node->size && now.modified == m_node->modified;
}

bool HeldEntry::hasLeft(const Node& old) const
{
    const auto open = freshNodeOf(m_file.get());
    return open && open->id != old.id;
}

ActionProblem renameProblem(const Descriptor& folder, int error, const QString& what)
{
    ActionProblem problem = systemProblem(folder, error, what);
    if (problem.error == FileActionError::NotSupported) {
        problem.reason += QLatin1String(". The disk cannot promise to replace no file");
        if (error == EINVAL) {
            problem.reason += QLatin1String(", or it refuses a character of the name");
        }
    }
    return problem;
}

void tellNewName(ActionProblem& problem, const QByteArray& now, const QByteArray& expected)
{
    if (now != expected) {
        problem.leftAt = now;
        problem.reason += QLatin1String(". It has the name ") + quotedName(now) + QLatin1String(" now");
    }
}

std::expected<RenamedEntries, ActionProblem> renameNumbered(const Descriptor& folder, const QByteArrayList& names,
                                                            const std::optional<KnownIds>& ids, const QString& typed)
{
    RenamedEntries refused;
    std::vector<QByteArray> froms;
    std::vector<Node> nodes;
    QHash<QString, int> oldNames;
    for (const QByteArray& name : names) {
        const QString what = QLatin1String("Cannot rename ") + quotedName(name);
        if (auto valid = checkEntryName(name); !valid) {
            addFailure(refused, name, std::move(valid.error()));
        } else if (const auto node = nodeAt(folder.get(), name); !node) {
            addFailure(refused, name, systemProblem(folder, node.error(), what));
        } else if (auto other = checkId(ids, name, *node, what)) {
            addFailure(refused, name, std::move(*other));
        } else {
            froms.push_back(name);
            nodes.push_back(*node);
            ++oldNames[caseKey(name)];
        }
    }
    if (refused.failures.isEmpty()) {
        refuseWrongSpellings(folder, froms, oldNames, refused);
    }
    if (!refused.failures.isEmpty() || froms.empty()) {
        return refused;
    }

    const auto endingOf = [&](std::size_t i) {
        return numberedName(froms[i], S_ISDIR(nodes[i].mode)).extension;
    };
    QString base = typed;
    if (const QString ending = decodeUtf8(endingOf(0)); base.endsWith(ending)) {
        base.chop(ending.size());
    }
    if (const auto valid = checkFileName(base); !valid) {
        return std::unexpected(nameProblem(valid.error(), typed.toUtf8()));
    }
    std::vector<NodeId> callIds;
    for (const Node& node : nodes) {
        callIds.push_back(node.id);
    }
    std::vector<Place> places;
    int number = 0;
    for (std::size_t i = 0; i < froms.size(); ++i) {
        places.push_back(renameToNext(folder, {froms[i], {}, nodes[i].id}, {base.toUtf8(), endingOf(i)}, oldNames,
                                      callIds, number, kMaxNumber + int(froms.size())));
    }
    RenamedEntries result = resultOf(folder, froms, std::move(places));
    result.undo.callIds = std::move(callIds);
    return result;
}

RenamedEntries renameBack(const Descriptor& folder, const RenameUndo& undo)
{
    std::vector<QByteArray> froms;
    std::vector<Place> places;
    for (const RenamedEntry& entry : undo.entries) {
        froms.push_back(entry.to);
        places.push_back(renameOnce(folder, {entry.to, entry.from, entry.id}, undo.callIds));
    }
    return resultOf(folder, froms, std::move(places));
}

} // namespace PhosphorServiceFiles
