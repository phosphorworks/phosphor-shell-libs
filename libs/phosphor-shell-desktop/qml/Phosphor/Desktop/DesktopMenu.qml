// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick

// The menu of the empty desktop. It shows the settings that the app gives, and it changes none of them: a signal asks
// the app for each action and for each change.
//
// An entry that applies but cannot run now is dim, so the menu keeps its shape.
//
//   DesktopIcons {
//       onMenuRequested: (position, onIcons) => { if (!onIcons) menu.open(position); }
//
//       DesktopMenu {
//           id: menu
//           anchors.fill: parent
//           canPaste: root.clipboardHasFiles
//           onPasteRequested: root.paste()
//       }
//   }
PopupMenu {
    id: root

    enum SortKey {
        NoSort,
        Name,
        Type,
        Size,
        Date
    }

    // ── What is possible ────────────────────────────────────────────────────
    property bool canPaste: false
    // The last action with "Undo", for example "Undo rename". Empty when there is nothing to undo.
    property string undoText
    // The names in the Templates folder. They must be safe to show.
    property list<string> templates
    // The program that shows these pages is installed.
    property bool hasDisplays: false
    property bool hasAppearance: false
    // The folder of the desktop is the home folder. The desktop then shows no icons.
    property bool isHomeFolder: false

    // ── The settings of View ────────────────────────────────────────────────
    // A value of DesktopIcon.Size.
    property int iconSize: DesktopIcon.Medium
    property bool arrangeAutomatically: false
    property bool alignToGrid: true
    property bool lockPlaces: false
    property bool previews: true
    property bool trashShown: true
    property bool iconsShown: true

    // ── The settings of Sort by ─────────────────────────────────────────────
    // A value of SortKey. NoSort after the user moved an icon.
    property int sortKey: DesktopMenu.Name
    property bool reverseOrder: false
    property bool foldersFirst: true

    signal newFolderRequested
    signal newTextFileRequested
    signal newAppLinkRequested
    signal newLocationLinkRequested
    // The index in `templates`.
    signal templateRequested(int index)
    signal pasteRequested
    signal undoRequested
    signal selectAllRequested
    signal filesRequested
    signal terminalRequested
    signal wallpaperRequested
    signal displaysRequested
    signal appearanceRequested

    signal iconSizeRequested(int size)
    signal arrangeAutomaticallyRequested(bool on)
    signal alignToGridRequested(bool on)
    signal lockPlacesRequested(bool on)
    signal cleanUpRequested
    signal previewsRequested(bool on)
    signal trashShownRequested(bool on)
    signal iconsShownRequested(bool on)

    signal sortRequested(int key)
    signal reverseOrderRequested(bool on)
    signal foldersFirstRequested(bool on)

    readonly property var _line: ({
            "separator": true
        })

    function _heading(label: string): var {
        return {
            "section": true,
            "label": label
        };
    }

    // `run` does the action. An entry with a submenu has none.
    function _entry(label: string, icon: string, run: var, more: var): var {
        return Object.assign({
            "label": label,
            "icon": icon,
            "run": run
        }, more ?? {});
    }

    function _check(label: string, on: bool, run: var, more: var): var {
        return Object.assign({
            "label": label,
            "checkable": true,
            "checked": on,
            "run": run
        }, more ?? {});
    }

    function _newEntries(): var {
        const list = [_entry(qsTr("Folder"), "folder", () => root.newFolderRequested(), {
                "shortcut": "Ctrl+Shift+N"
            }), _entry(qsTr("Text file"), "file", () => root.newTextFileRequested()), _line, _entry(qsTr("Link to an app"), "grid", () => root.newAppLinkRequested()), _entry(qsTr("Link to a location"), "link", () => root.newLocationLinkRequested())];
        if (templates.length > 0)
            list.push(_line, _heading(qsTr("Templates")), ...Array.from(templates).map((name, index) => _entry(name, "file", () => root.templateRequested(index))));
        return list;
    }

    // An automatic arrangement sets each place, so the entries for places are off while it is on.
    function _viewEntries(): var {
        const free = {
            "enabled": !arrangeAutomatically
        };
        const size = (label, value) => _check(label, iconSize === value, () => root.iconSizeRequested(value));
        return [_heading(qsTr("Icon size")), size(qsTr("Small"), DesktopIcon.Small), size(qsTr("Medium"), DesktopIcon.Medium), size(qsTr("Large"), DesktopIcon.Large), _line, _check(qsTr("Arrange automatically"), arrangeAutomatically, () => root.arrangeAutomaticallyRequested(!root.arrangeAutomatically)), _check(qsTr("Align to grid"), alignToGrid, () => root.alignToGridRequested(!root.alignToGrid), free), _check(qsTr("Lock places"), lockPlaces, () => root.lockPlacesRequested(!root.lockPlaces), free), _entry(qsTr("Clean up"), "", () => root.cleanUpRequested(), {
                "enabled": !arrangeAutomatically && !lockPlaces
            }), _line, _check(qsTr("Previews"), previews, () => root.previewsRequested(!root.previews)), _check(qsTr("Trash"), trashShown, () => root.trashShownRequested(!root.trashShown)), _check(qsTr("Desktop icons"), iconsShown && !isHomeFolder, () => root.iconsShownRequested(!root.iconsShown), {
                "enabled": !isHomeFolder
            })];
    }

    function _sortEntries(): var {
        const by = (label, key) => _check(label, sortKey === key, () => root.sortRequested(key));
        return [by(qsTr("Name"), DesktopMenu.Name), by(qsTr("Type"), DesktopMenu.Type), by(qsTr("Size"), DesktopMenu.Size), by(qsTr("Date changed"), DesktopMenu.Date), _line, _check(qsTr("Reverse order"), reverseOrder, () => root.reverseOrderRequested(!root.reverseOrder)), _check(qsTr("Folders first"), foldersFirst, () => root.foldersFirstRequested(!root.foldersFirst))];
    }

    accessibleName: qsTr("Desktop")
    entries: {
        const list = [_entry(qsTr("New"), "plus", null, {
                "submenu": _newEntries(),
                "enabled": !isHomeFolder
            }), _entry(qsTr("Paste"), "paste", () => root.pasteRequested(), {
                "shortcut": "Ctrl+V",
                "enabled": canPaste && !isHomeFolder
            }), _entry(undoText === "" ? qsTr("Undo") : undoText, "undo", () => root.undoRequested(), {
                "shortcut": "Ctrl+Z",
                "enabled": undoText !== "" && !isHomeFolder
            }), _entry(qsTr("Select all"), "selectAll", () => root.selectAllRequested(), {
                "shortcut": "Ctrl+A",
                "enabled": !isHomeFolder
            }), _line, _entry(qsTr("View"), "viewIcons", null, {
                "submenu": _viewEntries()
            }), _entry(qsTr("Sort by"), "swapVertical", null, {
                "submenu": _sortEntries()
            }), _line, _entry(qsTr("Open in Files"), "folder", () => root.filesRequested()), _entry(qsTr("Open a terminal here"), "terminal", () => root.terminalRequested()), _line, _entry(qsTr("Wallpaper"), "image", () => root.wallpaperRequested())];
        if (hasDisplays)
            list.push(_entry(qsTr("Displays"), "screen", () => root.displaysRequested()));
        if (hasAppearance)
            list.push(_entry(qsTr("Appearance"), "palette", () => root.appearanceRequested()));
        return list;
    }

    onTriggered: (id, entry) => entry.run()
}
