// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

namespace PhosphorShellDesktop {

/// What a release does now. The text and the frame of the target show the same. QML reads the values from
/// `DropAction`, such as `DropAction.Place`.
namespace DropAction {
Q_NAMESPACE
QML_NAMED_ELEMENT(DropAction)

enum Action : quint8 {
    /// Nothing. The pointer shows that the desktop refuses the drag.
    Refuse,
    /// The icons go to another place. This shows no text.
    Place,
    CopyToDesktop,
    /// Only for files from another program.
    MoveToDesktop,
    MoveToFolder,
    CopyToFolder,
    MoveToTrash,
    /// As the entry of the menu for links to apps only.
    RemoveLinks,
};
Q_ENUM_NS(Action)

} // namespace DropAction

/// The icon below the pointer, for a drag.
enum class DropTarget {
    /// The free desktop, or an icon that takes no files.
    Desktop,
    Folder,
    Trash,
};

/// A drag of the icons, at one moment.
struct IconDragState
{
    DropTarget target = DropTarget::Desktop;
    /// The target is one of the icons of the drag.
    bool isOntoItself = false;
    /// The trash is one of them. It stays on the desktop.
    bool hasTrash = false;
    /// The link of an app is one of them. As in the menu, it has no cut and no copy.
    bool hasAppLink = false;
    /// Another icon is one of them: a file, a folder or the link to a location.
    bool hasFile = false;
    /// The app copies and moves files.
    bool acceptsFiles = false;
    /// The folder is on the disk of the desktop.
    bool isSameDisk = false;
    /// The user locked the places of the icons.
    bool isLocked = false;
    Qt::KeyboardModifiers modifiers;
};

/// Ctrl always copies. Without it, files move into a folder on the same disk, and Shift moves them to another disk too.
/// An action is for all icons of the drag, or it is refused.
[[nodiscard]] DropAction::Action planIconDrop(const IconDragState& drag);

/// A drag of files from another program, at one moment.
struct FileDragState
{
    DropTarget target = DropTarget::Desktop;
    /// The app copies and moves files.
    bool acceptsFiles = false;
    /// What the other program allows.
    bool allowsCopy = false;
    bool allowsMove = false;
    /// The last line of the list has its end. Without it, the list can be cut in the middle of a path.
    bool hasLineEnd = false;
    /// The folder is one of the files, or it is in one of them.
    bool isOntoItself = false;
    Qt::KeyboardModifiers modifiers;
};

/// The files are copied to the desktop or into the folder, and Shift alone moves them where that is safe. The answer to
/// the other program is always "copy", so there is nothing for one that allows no copy.
[[nodiscard]] DropAction::Action planFileDrop(const FileDragState& drag);

} // namespace PhosphorShellDesktop
