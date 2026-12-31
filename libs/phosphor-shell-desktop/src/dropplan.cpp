// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "dropplan.h"

namespace PhosphorShellDesktop {

DropAction::Action planIconDrop(const IconDragState& drag)
{
    using enum DropAction::Action;
    const bool copies = drag.modifiers.testFlag(Qt::ControlModifier);
    const bool hasOnlyFiles = drag.hasFile && !drag.hasTrash && !drag.hasAppLink;
    const DropAction::Action place = drag.isLocked ? Refuse : Place;
    // An icon that takes nothing counts as the free desktop.
    const DropTarget target = drag.acceptsFiles && !drag.isOntoItself ? drag.target : DropTarget::Desktop;

    if (copies && (!drag.acceptsFiles || !hasOnlyFiles)) {
        return Refuse;
    }
    switch (target) {
    case DropTarget::Desktop:
        return copies ? CopyToDesktop : place;
    case DropTarget::Folder:
        if (!drag.hasFile) {
            return place;
        }
        if (!hasOnlyFiles) {
            return Refuse;
        }
        return !copies && (drag.isSameDisk || drag.modifiers.testFlag(Qt::ShiftModifier)) ? MoveToFolder : CopyToFolder;
    case DropTarget::Trash:
        // Ctrl never moves a file, and there is no copy in the trash.
        if (copies || drag.hasTrash) {
            return Refuse;
        }
        return drag.hasFile ? MoveToTrash : RemoveLinks;
    }
    return Refuse;
}

} // namespace PhosphorShellDesktop
