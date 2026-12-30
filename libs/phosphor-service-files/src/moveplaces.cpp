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

bool isOriginalThere(const Descriptor& folder, const QByteArray& name, const OpenEntry& entry)
{
    return freshNodeAt(folder.get(), name) || hasPlace(entry.file, entry.node.id);
}

MovePlaces placesOf(const NewEntry& made, bool isOldThere, bool hasAll)
{
    if (made.isTaken()) {
        const QString taken = made.state == State::Gone ? QStringLiteral(". Another program took the new one away")
                                                        : QStringLiteral(". Another program replaced the new one");
        return isOldThere ? MovePlaces{FileOutcome::Unchanged, false, taken}
                          : MovePlaces{FileOutcome::OriginalGone, false,
                                       taken + QLatin1String(", and the old one is gone or cannot be read")};
    }
    if (isOldThere) {
        return {FileOutcome::BothStay, false,
                made.state == State::Unreadable ? QStringLiteral(", so the old one stays")
                                                : outcomeText(FileOutcome::BothStay, false)};
    }
    const bool isComplete = hasAll && made.state == State::There;
    return {FileOutcome::OriginalGone, isComplete, outcomeText(FileOutcome::OriginalGone, isComplete)};
}

} // namespace PhosphorServiceFiles
