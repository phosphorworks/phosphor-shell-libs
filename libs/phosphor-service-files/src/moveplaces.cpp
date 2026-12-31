// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "moveplaces.h"

#include "actionproblem.h"
#include "entrymove.h"
#include "folderplace.h"

#include <cerrno>

namespace PhosphorServiceFiles {

using State = NewEntry::State;

NewEntry lookAtNew(const CopyTarget& target, const CopiedEntry& copy)
{
    const auto made = freshNodeAt(target.folder.get(), copy.name);
    if (!made) {
        return {made.error() == ENOENT ? State::Gone : State::Unreadable, made.error()};
    }
    // Before the comparison, because such a disk can give the copy another number.
    if (!copy.hasSureId) {
        return {State::NotSure};
    }
    return {made->id == copy.node.id ? State::There : State::Replaced};
}

Original lookForOriginal(const Descriptor& folder, const QByteArray& name, const OpenEntry& entry)
{
    const auto now = freshNodeAt(folder.get(), name);
    if (now || hasPlace(entry.file, entry.node.id)) {
        return Original::There;
    }
    // A free name alone is no proof, because the original can have a place that the disk does not
    // show.
    return now.error() == ENOENT && isDeleted(entry.file, entry.node) ? Original::Gone : Original::Unknown;
}

Original lookForParts(const Descriptor& folder, const QByteArray& name, const OpenEntry& entry, const TreeRecord& known,
                      const std::function<bool()>& shouldStop)
{
    const bool hasMissing = lookAtRest(folder, name, known, shouldStop).hasMissing;
    // After the look at the parts, because the whole original can go during it.
    const Original original = lookForOriginal(folder, name, entry);
    return hasMissing && original == Original::There ? Original::Partial : original;
}

MovePlaces placesOf(const NewEntry& made, Original original, bool hasAll)
{
    const bool isOldThere = original == Original::There || original == Original::Partial;
    const bool canBeThere = original == Original::Unknown;
    if (made.isTaken()) {
        const QString taken = made.state == State::Gone ? QStringLiteral(". Another program took the new one away")
                                                        : QStringLiteral(". Another program replaced the new one");
        return isOldThere ? MovePlaces{FileOutcome::Unchanged, false, false, taken}
                          : MovePlaces{FileOutcome::OriginalGone, false, canBeThere,
                                       taken + QLatin1String(", and the old one is gone or cannot be read")};
    }
    if (original == Original::Partial) {
        // Nobody may take the original for the whole one. What is left can have changed too, so nothing
        // tells that the new one has all of it.
        return {FileOutcome::OriginalPartial, false, false, outcomeText(FileOutcome::OriginalPartial, false)};
    }
    if (isOldThere) {
        return {FileOutcome::BothStay, false, false,
                made.state == State::Unreadable ? QStringLiteral(", so the old one stays")
                                                : outcomeText(FileOutcome::BothStay, false)};
    }
    const bool isComplete = hasAll && made.state == State::There;
    return {FileOutcome::OriginalGone, isComplete, canBeThere, outcomeText(FileOutcome::OriginalGone, isComplete)};
}

} // namespace PhosphorServiceFiles
