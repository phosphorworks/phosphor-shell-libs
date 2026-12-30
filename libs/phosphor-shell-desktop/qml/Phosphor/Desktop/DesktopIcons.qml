// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import Phosphor.Design

// The desktop icons of one monitor. It has no ground: the wallpaper is behind it. The app gives the
// places, one selection for all monitors and the settings, and does each action that a signal asks for.
//
// `columns` and `rows` tell the grid that fits, for the entry of this monitor in DesktopPlaces.monitors.
//
// The icons are one Tab stop. The arrow keys move the current icon, Shift with an arrow key selects
// more, and Space selects or clears the current icon. Return opens, F2 renames one icon, and the
// app gets F2 when several are selected. Escape clears the selection, and the Menu key or Shift+F10
// asks for the menu. The pointer selects with a click, with Ctrl and a click, and with a frame.
//
//   DesktopIcons {
//       places: root.places
//       selection: root.selection
//       monitor: screen.name
//       onOpenRequested: names => root.open(names)
//       onRenameRequested: (name, newName) => root.rename(name, newName)
//   }
FocusScope {
    id: root

    enum Problem {
        NoProblem,
        Missing,
        Unreadable
    }

    required property DesktopPlaces places
    required property IconSelection selection
    // The name of the connector.
    required property string monitor

    // A value of DesktopIcon.Size.
    property int iconSize: DesktopIcon.Medium
    property bool previews: true
    property bool iconsShown: true
    // Why the folder cannot show, a value of Problem. A message then takes the place of the icons.
    property int problem: DesktopIcons.NoProblem
    // The space around the icons. A bar needs more on its side.
    property real inset: Metrics.screenInset
    property real leftInset: inset
    property real topInset: inset
    property real rightInset: inset
    property real bottomInset: inset

    // The whole cells that fit. 0 until the size is known.
    readonly property int columns: width > 0 && height > 0 ? _fitting(width - leftInset - rightInset, probe.implicitWidth) : 0
    readonly property int rows: width > 0 && height > 0 ? _fitting(height - topInset - bottomInset, probe.implicitHeight) : 0
    readonly property real cellWidth: probe.implicitWidth + Metrics.space4
    readonly property real cellHeight: probe.implicitHeight + Metrics.space4
    readonly property bool isRenaming: _field !== null
    // The text for finishRename() when another file has the name.
    readonly property string nameTakenText: qsTr("The desktop has a file with this name")

    // The names are `placeName`, as bytes. An app that the user did not allow (`mayLaunch`) can be one of
    // them. The app then asks the user first, and starts nothing before the answer.
    signal openRequested(list<var> names)
    // The app renames the file, and then calls finishRename().
    signal renameRequested(var name, string newName)
    // `onIcons` is true for the menu of the selected icons, and false for the menu of the desktop.
    // `position` is in this item.
    signal menuRequested(point position, bool onIcons)
    signal folderRequested

    readonly property MonitorIconsModel _model: iconsShown && problem === DesktopIcons.NoProblem ? places.iconsOn(monitor) : null
    // The ring shows.
    property bool _keys: false
    // Where the current icon is or was, in cells. Another icon near it is the next current one.
    property point _place: Qt.point(0, 0)
    // The icon with the field of a rename.
    property DesktopIcon _field: null
    property string _renameError
    property bool _renameWaits: false
    // How long the field stays after a rename that does not change its row, in ms.
    property int _renameEndTime: 1000
    // After the field went away on its own, the icons take no keys until the user makes a pause of this length, in ms.
    property int _calmTime: Application.styleHints.mouseDoubleClickInterval
    readonly property bool _isCalm: calm.running
    // The user can still hold a key from then. Its first repeat can come after the pause.
    property bool _dropsRepeats: false
    // The name that the app renames, and the new one. The new one is empty until the user confirms, and after an error.
    property var _renamed
    property string _newName
    // The name that the file got then. The icon can come later. Null when a later rename makes it unsure.
    property var _finalName
    // Whether the window was active before the present event.
    property bool _windowWasActive: false

    // Opens the field of a rename on an icon of this monitor. False when it is not here or has no rename.
    function startRename(name: var): bool {
        const icon = _iconNamed(name);
        if (icon === null || icon.kind === IconKind.Trash)
            return false;
        _endRename();
        selection.select([name]);
        selection.current = name;
        _newName = "";
        _finalName = undefined;
        _field = icon;
        return true;
    }

    // The app tells the end of a rename. `name` and `newName` are the ones from renameRequested(), and
    // `error` is the text for the user, or empty. The field shows the error and stays open. False when the
    // field of this rename is not there any more, so the app shows the error itself.
    function finishRename(name: var, newName: string, error: string): bool {
        const isLast = selection.isSameName(name, _renamed) && newName === _newName;
        if (isLast && error !== "")
            _newName = "";
        if (_field === null || !_renameWaits || !isLast)
            return false;
        if (error !== "") {
            _renameWaits = false;
            _renameError = error;
        } else {
            // The field ends with the change of the row, so that the old name does not show again.
            renameEnd.start();
        }
        return true;
    }

    // Gives the keys to the icons, without the ring.
    function focusIcons(): void {
        _focusIcons(false);
    }

    function _fitting(space: real, size: real): int {
        return Math.max(0, Math.floor((space + Metrics.space4) / (size + Metrics.space4)));
    }

    function _iconNamed(name: var): DesktopIcon {
        const row = _model?.rowOf(name) ?? -1;
        return row >= 0 ? icons.itemAt(row) as DesktopIcon : null;
    }

    function _endRename(): void {
        renameEnd.stop();
        _endCalm();
        _field = null;
        _renameError = "";
        _renameWaits = false;
    }

    // The field ends, and the user did nothing for it. The keys that come now are still for the field. An icon
    // that takes them could open, or go to the trash.
    function _loseField(): void {
        _focusIcons(true);
        _dropsRepeats = true;
        calm.start();
    }

    function _endCalm(): void {
        calm.stop();
        _dropsRepeats = false;
    }

    // True for a key that is still for the field. It starts the time again. Tab and Shift+Tab move the focus on
    // at any time.
    function _dropKey(event: KeyEvent): bool {
        const isTab = event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab;
        if (isTab && (event.modifiers & ~Qt.ShiftModifier) === 0)
            return false;
        if (!calm.running && !event.isAutoRepeat) {
            // A held key repeats on after the press of one of these.
            if ([Qt.Key_Shift, Qt.Key_Control, Qt.Key_Alt, Qt.Key_AltGr, Qt.Key_Meta, Qt.Key_Super_L, Qt.Key_Super_R, Qt.Key_Hyper_L, Qt.Key_Hyper_R, Qt.Key_CapsLock, Qt.Key_NumLock, Qt.Key_ScrollLock].includes(event.key))
                return false;
            _dropsRepeats = false;
        }
        if (_dropsRepeats)
            calm.restart();
        return _dropsRepeats;
    }

    // Gives the focus to the icons, and ends a rename.
    function _focusIcons(byKeys: bool): void {
        _endRename();
        board.forceActiveFocus();
        _keys = byKeys;
    }

    function _submit(name: string, changed: bool): void {
        if (_renameWaits)
            return;
        if (!changed) {
            _focusIcons(true);
            return;
        }
        _renameError = name.trim() === "" ? qsTr("Type a name") : name.includes("/") ? qsTr("A name cannot contain /") : "";
        if (_renameError !== "")
            return;
        _renameWaits = true;
        _renamed = (_field as Delegate).placeName;
        _newName = name;
        renameRequested(_renamed, name);
    }

    function _currentRow(): int {
        return _model?.rowOf(selection.current) ?? -1;
    }

    // The keys work on this icon next. The last one went away, or it is on another monitor.
    function _takeNearIcon(): void {
        if (_model !== null && _currentRow() < 0)
            selection.standIn(_model.nameAt(_model.rowNear(_place.x, _place.y)));
    }

    function _step(step: int, extend: bool): void {
        if (_model === null || _model.count === 0)
            return;
        const row = _currentRow();
        const isEnd = step === MonitorIconsModel.First || step === MonitorIconsModel.Last;
        const next = row < 0 && !isEnd ? _model.rowNear(_place.x, _place.y) : _model.rowBeside(row, step);
        if (next < 0)
            return;
        const name = _model.nameAt(next);
        _keys = true;
        selection.current = name;
        if (extend)
            selection.add(name);
        else
            selection.select([name]);
    }

    // Return and F2 use the current icon when the user selected none.
    function _pickCurrent(): void {
        if (selection.count === 0 && _keys && _currentRow() >= 0)
            selection.select([selection.current]);
    }

    function _open(): void {
        if (selection.count > 0)
            openRequested(selection.names);
    }

    // The menu of the selected icons is at the current one, or else at the first one on this monitor.
    function _keyMenu(): void {
        let icon = selection.contains(selection.current) ? _iconNamed(selection.current) : null;
        for (const name of selection.names)
            icon = icon ?? _iconNamed(name);
        const at = icon !== null ? icon.mapToItem(root, icon.width / 2, icon.implicitHeight / 2) : Qt.point(leftInset, topInset);
        _endRename();
        menuRequested(at, selection.count > 0);
    }

    // No icon and no message is at `at`. A handler of the ground also gets the presses on the items above it.
    function _isEmpty(at: point): bool {
        const inLayer = board.mapFromItem(root, at);
        return board.childAt(inLayer.x, inLayer.y) === null && !(plate.visible && plate.contains(plate.mapFromItem(root, at)));
    }

    function _selectInside(area: rect): void {
        if (_model === null)
            return;
        const left = area.left - board.x;
        const top = area.top - board.y;
        selection.select(_model.namesBetween((left - probe.implicitWidth) / cellWidth, (top - probe.implicitHeight) / cellHeight, (left + area.width) / cellWidth, (top + area.height) / cellHeight));
    }

    on_ModelChanged: {
        if (_field !== null)
            _loseField();
        if (_model === null)
            selection.clear();
    }

    Window.onActiveChanged: Qt.callLater(() => root._windowWasActive = root.Window.active)
    Component.onCompleted: _windowWasActive = Window.active

    Connections {
        target: root.selection

        // A file went away, or went to another monitor. The ring stays in this place.
        function onChanged(): void {
            if (root._keys && board.activeFocus && root._currentRow() < 0)
                root._takeNearIcon();
            // The folder showed the rename of the user in two steps, and the ring is on this icon again.
            if (root._currentRow() >= 0 && root.selection.isCurrent(root._finalName))
                calm.stop();
        }
    }

    Connections {
        target: root.places

        function onRenamed(from: var, to: var): void {
            const isIt = name => root.selection.isSameName(name, root._finalName);
            if (root._finalName !== undefined) {
                if (isIt(from) || isIt(to))
                    root._finalName = null;
            } else if (root._newName !== "" && root.selection.isSameName(from, root._renamed)) {
                root._finalName = to;
            }
        }
    }

    Timer {
        id: calm

        interval: root._calmTime
    }

    // When a new name does not change the row, for example the one of an app, the field ends too.
    Timer {
        id: renameEnd

        interval: root._renameEndTime
        onTriggered: root._focusIcons(true)
    }

    Item {
        id: ground

        anchors.fill: parent

        TapHandler {
            onTapped: eventPoint => {
                if (!root._isEmpty(eventPoint.position))
                    return;
                root.selection.clear();
                root._focusIcons(false);
            }
        }

        TapHandler {
            acceptedButtons: Qt.RightButton
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
            gesturePolicy: TapHandler.WithinBounds
            onTapped: eventPoint => {
                if (!root._isEmpty(eventPoint.position))
                    return;
                root.selection.clear();
                root._focusIcons(false);
                root.menuRequested(eventPoint.position, false);
            }
        }

        DragHandler {
            id: framer

            readonly property point from: centroid.pressPosition
            readonly property point to: centroid.position
            property bool drawing: false

            target: null
            onToChanged: {
                if (!drawing)
                    return;
                frame.x = Math.min(from.x, to.x);
                frame.y = Math.min(from.y, to.y);
                frame.width = Math.abs(to.x - from.x);
                frame.height = Math.abs(to.y - from.y);
                root._selectInside(Qt.rect(frame.x, frame.y, frame.width, frame.height));
            }
            onActiveChanged: {
                drawing = active && root._isEmpty(from);
                if (drawing)
                    root._focusIcons(false);
                if (!active) {
                    frame.width = 0;
                    frame.height = 0;
                }
            }
        }
    }

    // The selection frame. It is below the icons, so that it does not change the color of a name.
    Rectangle {
        id: frame

        objectName: "frame"
        visible: width > 0 && height > 0
        radius: Metrics.radiusInner
        color: Theme.selected
        border.width: Metrics.lineWidth
        border.color: Theme.accent
    }

    component Delegate: DesktopIcon {
        id: self

        required property int index
        // The exact bytes.
        required property var placeName
        required property real column
        required property real row
        readonly property point _cell: Qt.point(column, row)
        // A name can go to another icon, so the selection tells it and not the row.
        readonly property bool _isCurrent: root.selection.revision >= 0 && root.selection.isCurrent(placeName)

        x: column * root.cellWidth
        y: row * root.cellHeight
        iconSize: root.iconSize
        previews: root.previews
        selected: root.selection.revision >= 0 && root.selection.contains(placeName)
        current: root._keys && _isCurrent
        renaming: root._field === self
        renameError: renaming ? root._renameError : ""
        renameWaits: renaming && root._renameWaits

        on_IsCurrentChanged: if (_isCurrent)
            root._place = _cell
        on_CellChanged: if (_isCurrent)
            root._place = _cell
        onLabelChanged: if (renaming && renameEnd.running)
            root._focusIcons(true)
        onPressed: modifiers => {
            root._focusIcons(false);
            root.selection.current = placeName;
            if (modifiers & Qt.ControlModifier)
                root.selection.toggle(placeName);
            else
                root.selection.select([placeName]);
        }
        onOpened: {
            root.selection.select([placeName]);
            root._open();
        }
        onMenuRequested: position => {
            if (!selected)
                root.selection.select([placeName]);
            root._focusIcons(false);
            root.selection.current = placeName;
            root.menuRequested(self.mapToItem(root, position), true);
        }
        onRenamed: (name, changed) => root._submit(name, changed)
        onRenameEdited: root._renameError = ""
        onRenameCanceled: root._focusIcons(true)
        // Tab or a different item took the focus.
        onRenameLeft: if (renaming)
            root._endRename()
    }

    Item {
        id: board

        x: root.leftInset
        y: root.topInset
        width: root.width - root.leftInset - root.rightInset
        height: root.height - root.topInset - root.bottomInset
        focus: true
        // Qt refuses to change it while the item has the focus.
        activeFocusOnTab: root._model !== null || activeFocus

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Desktop")
        Accessible.focusable: true
        Accessible.focused: activeFocus && !root._keys

        // Tab gives the focus and shows the ring. The pointer, and a window that comes back, do not.
        onActiveFocusChanged: {
            if (!activeFocus) {
                root._endCalm();
                if (Window.active)
                    root._keys = false;
            } else if (root._windowWasActive) {
                root._keys = true;
                root._takeNearIcon();
            }
        }

        // A shortcut of the app gets no key either.
        Keys.onShortcutOverride: event => event.accepted = root._dropKey(event)
        Keys.onPressed: event => {
            if (root._dropKey(event)) {
                event.accepted = true;
                return;
            }
            // The field of a rename has the keys.
            if (root.isRenaming)
                return;
            // A held key does not open a file or a menu again and again. A held Escape ends a rename, and
            // the selection stays.
            if (event.isAutoRepeat && [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space, Qt.Key_F2, Qt.Key_F10, Qt.Key_Menu, Qt.Key_Escape].includes(event.key)) {
                event.accepted = true;
                return;
            }
            const shift = (event.modifiers & Qt.ShiftModifier) !== 0;
            const steps = {
                [Qt.Key_Up]: MonitorIconsModel.Up,
                [Qt.Key_Down]: MonitorIconsModel.Down,
                [Qt.Key_Left]: MonitorIconsModel.Left,
                [Qt.Key_Right]: MonitorIconsModel.Right,
                [Qt.Key_Home]: MonitorIconsModel.First,
                [Qt.Key_End]: MonitorIconsModel.Last
            };
            if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && shift)) {
                root._keyMenu();
            } else if (steps[event.key] !== undefined) {
                root._step(steps[event.key], shift);
            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & ~Qt.KeypadModifier) === Qt.NoModifier) {
                root._pickCurrent();
                root._open();
            } else if (event.key === Qt.Key_Space && root._currentRow() >= 0) {
                root.selection.toggle(root.selection.current);
            } else if (event.key === Qt.Key_A && event.modifiers === Qt.ControlModifier) {
                if (root._model !== null)
                    root.selection.selectAll();
            } else if (event.key === Qt.Key_F2) {
                root._pickCurrent();
                // The app renames several icons, so it gets the key.
                if (root.selection.count > 1)
                    return;
                if (root.selection.count === 1)
                    root.startRename(root.selection.names[0]);
            } else if (event.key === Qt.Key_Escape) {
                root.selection.clear();
            } else {
                return;
            }
            event.accepted = true;
        }

        Repeater {
            id: icons

            model: root._model
            // The field goes away with its file, and the keys go back to the icons.
            onItemRemoved: (index, item) => {
                if (item === root._field)
                    root._loseField();
            }

            delegate: Delegate {}
        }
    }

    // The desktop folder has a problem. The message has a plate, as each part on the wallpaper.
    Rectangle {
        id: plate

        objectName: "problem"
        x: root.leftInset
        y: root.topInset
        width: Math.min(440, root.width - root.leftInset - root.rightInset)
        height: message.implicitHeight
        visible: root.problem !== DesktopIcons.NoProblem
        radius: Metrics.radiusCard
        color: Theme.shellSurface

        InlineMessage {
            id: message

            width: parent.width
            kind: "warning"
            text: root.problem === DesktopIcons.Missing ? qsTr("The desktop folder does not exist.") : qsTr("You do not have permission to read the desktop folder.")

            PushButton {
                visible: root.problem === DesktopIcons.Missing
                text: qsTr("Create the folder")
                onClicked: root.folderRequested()
            }
        }
    }

    // The size of one icon.
    DesktopIcon {
        id: probe

        visible: false
        iconSize: root.iconSize
        label: ""
        name: ""
        kind: IconKind.File
        icon: ""
        path: ""
        modified: 0
        isSymlink: false
        mayLaunch: false
    }
}
