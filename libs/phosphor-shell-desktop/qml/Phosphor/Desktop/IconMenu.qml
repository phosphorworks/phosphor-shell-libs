// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick

// The menu of the selected icons. openFor() reads what they are, and the app says what is possible. A signal asks the
// app for each action, and the menu changes nothing itself. The action is for `names` of the selection.
//
//   DesktopIcons {
//       onMenuRequested: (position, onIcons) => { if (onIcons) menu.openFor(selection, position); }
//
//       IconMenu {
//           id: menu
//           anchors.fill: parent
//           onTrashRequested: root.trashSelected()
//           onRemoveRequested: root.trashSelected()
//       }
//   }
//
// The names in `apps` and `appActions` come from other programs. They must be safe to show.
EntryMenu {
    id: root

    // ── What the icons are, from openFor() ──────────────────────────────────
    // The kind of each icon, as a value of IconKind.
    property list<int> kinds
    // The text of the one icon, for a screen reader.
    property string label
    // The one icon is a symbolic link.
    property bool isSymlink: false
    // The user allowed each app link in the selection.
    property bool mayLaunch: false
    // It starts with no approval, so there is nothing to switch.
    property bool isSystemApp: false

    // ── What is possible ────────────────────────────────────────────────────
    // The apps for the file, each with `id`, `name` and `isDefault`.
    property var apps: []
    // The actions of the app link, each with `id` and `name`.
    property var appActions: []
    property bool canPaste: false
    property bool pinned: false
    // False when the launcher does not have the app of the link, so that it cannot be pinned.
    property bool canPin: true
    property bool trashIsEmpty: true

    signal openRequested
    signal openWithRequested(string appId)
    signal otherAppRequested
    signal appActionRequested(string actionId)
    signal terminalRequested
    signal wallpaperRequested
    signal showInFilesRequested
    signal showOriginalRequested
    signal cutRequested
    signal copyRequested
    signal pasteRequested
    signal copyPathRequested
    signal duplicateRequested
    signal linkRequested
    signal newFolderRequested
    signal renameRequested
    signal archiveRequested
    signal trashRequested
    // The same as trashRequested() for a selection of only app links. The apps stay installed.
    signal removeRequested
    signal pinRequested(bool on)
    // With true, the app first shows the command to the user. The menu does not show it.
    signal launchingRequested(bool on)
    signal emptyTrashRequested
    signal propertiesRequested

    // Opens the menu for the selected icons. `position` is in this item.
    function openFor(selection: IconSelection, position: point): void {
        // The files can go away before the app calls.
        if (selection.count === 0) {
            close();
            return;
        }
        const launch = selection.values("mayLaunch");
        kinds = selection.values("kind");
        label = selection.count === 1 ? selection.values("label")[0] ?? "" : "";
        isSymlink = selection.count === 1 && selection.values("isSymlink")[0] === true;
        isSystemApp = selection.count === 1 && selection.values("isSystemApp")[0] === true;
        mayLaunch = kinds.every((kind, index) => kind !== IconKind.AppLink || launch[index] === true);
        open(position);
    }

    function _open(label: string, enabled: bool): var {
        return _entry(label, "external", () => root.openRequested(), {
            "shortcut": "Enter",
            "enabled": enabled
        });
    }

    function _rename(): var {
        return _entry(qsTr("Rename"), "edit", () => root.renameRequested(), {
            "shortcut": "F2"
        });
    }

    function _toTrash(): var {
        return _entry(qsTr("Move to the trash"), "trash", () => root.trashRequested(), {
            "shortcut": "Del"
        });
    }

    function _remove(): var {
        return _entry(qsTr("Remove from desktop"), "close", () => root.removeRequested(), {
            "shortcut": "Del"
        });
    }

    function _properties(): var {
        return _entry(qsTr("Properties"), "info", () => root.propertiesRequested(), {
            "shortcut": "Alt+Enter"
        });
    }

    function _cutAndCopy(): var {
        return [_entry(qsTr("Cut"), "cut", () => root.cutRequested(), {
                "shortcut": "Ctrl+X"
            }), _entry(qsTr("Copy"), "copy", () => root.copyRequested(), {
                "shortcut": "Ctrl+C"
            })];
    }

    function _copyPath(label: string): var {
        return _entry(label, "text", () => root.copyPathRequested(), {
            "shortcut": "Ctrl+Shift+C"
        });
    }

    function _duplicate(): var {
        return _entry(qsTr("Duplicate"), "layers", () => root.duplicateRequested(), {
            "shortcut": "Ctrl+D"
        });
    }

    function _archive(): var {
        return _entry(qsTr("Pack into an archive"), "package", () => root.archiveRequested());
    }

    function _openWithEntries(): var {
        const list = Array.from(apps, app => _check(app.name, app.isDefault === true, () => root.openWithRequested(app.id)));
        if (list.length > 0)
            list.push(_line);
        list.push(_entry(qsTr("Other app"), "", () => root.otherAppRequested()));
        return list;
    }

    function _fileEntries(kind: int): var {
        const folder = kind === IconKind.Folder;
        const list = [_open(qsTr("Open"), true)];
        if (folder)
            list.push(_entry(qsTr("Open a terminal here"), "terminal", () => root.terminalRequested()));
        else
            list.push(_entry(qsTr("Open with"), "grid", null, {
                "submenu": _openWithEntries()
            }));
        if (kind === IconKind.Picture)
            list.push(_entry(qsTr("Set as wallpaper"), "image", () => root.wallpaperRequested()));
        if (isSymlink && kind !== IconKind.LocationLink)
            list.push(_entry(qsTr("Show the original"), "folder", () => root.showOriginalRequested()));
        else
            list.push(_entry(qsTr("Show in Files"), "folder", () => root.showInFilesRequested()));
        list.push(_line, ..._cutAndCopy());
        if (folder)
            list.push(_entry(qsTr("Paste into the folder"), "paste", () => root.pasteRequested(), {
                "enabled": canPaste
            }));
        list.push(_copyPath(qsTr("Copy the path")), _duplicate(), _entry(qsTr("Make a link"), "link", () => root.linkRequested()), _line, _rename(), _archive(), _toTrash(), _line, _properties());
        return list;
    }

    // The id of an action is the same in each language, so it tells which one opens a private window.
    function _actionIcon(id: string): string {
        return /private|incognito/i.test(id) ? "eyeOff" : "windowNew";
    }

    // The icon is a link, so "Remove from desktop" keeps the app.
    function _appEntries(): var {
        const pin = !pinned;
        const allow = !mayLaunch;
        const actions = Array.from(appActions, action => _entry(action.name, _actionIcon(action.id), () => root.appActionRequested(action.id), {
                "enabled": mayLaunch
            }));
        const launching = isSystemApp ? [] : [_check(qsTr("Allow launching"), mayLaunch, () => root.launchingRequested(allow), {
                "icon": "shield"
            })];
        return [_open(qsTr("Open"), mayLaunch), ...actions, _line, _entry(pinned ? qsTr("Unpin from launcher") : qsTr("Pin to launcher"), "pin", () => root.pinRequested(pin), {
                "enabled": canPin || pinned
            }), ...launching, _line, _rename(), _remove(), _line, _properties()];
    }

    function _trashEntries(): var {
        return [_open(qsTr("Open"), true), _entry(qsTr("Empty the trash"), "trash", () => root.emptyTrashRequested(), {
                "danger": true,
                "enabled": !trashIsEmpty
            }), _line, _properties()];
    }

    // Only the entries that apply to all of them. The trash can only open.
    function _severalEntries(): var {
        const hasTrash = kinds.includes(IconKind.Trash);
        const hasApp = kinds.includes(IconKind.AppLink);
        const list = [_heading(qsTr("%n selected", "", kinds.length)), _open(qsTr("Open all"), mayLaunch), _line];
        if (hasTrash)
            list.push(_properties());
        else if (!hasApp)
            list.push(..._cutAndCopy(), _copyPath(qsTr("Copy the paths")), _duplicate(), _line, _entry(qsTr("Move to a new folder"), "folder", () => root.newFolderRequested()), _rename(), _archive(), _toTrash(), _line, _properties());
        else
            list.push(kinds.every(kind => kind === IconKind.AppLink) ? _remove() : _toTrash(), _line, _properties());
        return list;
    }

    accessibleName: label !== "" ? label : qsTr("Selected icons")
    entries: {
        if (kinds.length !== 1)
            return kinds.length === 0 ? [] : _severalEntries();
        const kind = kinds[0];
        return kind === IconKind.AppLink ? _appEntries() : kind === IconKind.Trash ? _trashEntries() : _fileEntries(kind);
    }
}
