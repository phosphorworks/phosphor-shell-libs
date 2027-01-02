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
// more, and Space selects or clears the current icon. Return opens, and F2 renames the selected icons
// with one field at the first of them. The app gets F2 when this view cannot rename them. Escape
// clears the selection, and the Menu key or Shift+F10 asks for the menu. Ctrl+X, Ctrl+C and Ctrl+V ask
// for a cut, a copy and a paste. The pointer selects with a click, with Ctrl and a click, and with a
// frame. It drags the icons to another place or monitor, onto a folder and onto the trash, and to
// other programs.
//
//   DesktopIcons {
//       places: root.places
//       selection: root.selection
//       monitor: screen.name
//       onOpenRequested: names => root.open(names)
//       onRenameRequested: (name, newName) => root.rename(name, newName)
//       onRenameAllRequested: (names, fileIds, newName) => root.renameAll(names, fileIds, newName)
//   }
FocusScope {
    id: root

    enum Problem {
        NoProblem,
        Missing,
        Unreadable,
        NotAFolder
    }

    required property DesktopPlaces places
    required property IconSelection selection
    // The name of the connector.
    required property string monitor

    // A value of DesktopIcon.Size.
    property int iconSize: DesktopIcon.Medium
    property bool previews: true
    property bool iconsShown: true
    // The files that the user cut, until the paste: their names, and the role `fileId` of each in the same order.
    // The icon of such a file has the look of a cut one.
    property list<var> cutNames: []
    property list<string> cutIds: []
    // The app copies and moves files. Without it, a drag on the desktop only changes the places of the icons, and the
    // desktop takes nothing from other programs.
    property bool acceptsFiles: false
    // The folders on the disk of the desktop, by their names. Icons that the user drags there move, and those for
    // another folder are copied. Files from another program are copied to each folder, and only Shift moves them.
    property list<var> sameDiskFolders: []
    // What other programs get of a drag. The function gets the names of the icons, and it returns the bytes of a
    // "text/uri-list" with their files. With null or an empty list, other programs take nothing.
    property var fileListOf: null
    // It lets browsers in a sandbox read these files, for example a `FileShare` of phosphor-service-files.
    property QtObject fileShare: null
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
    // The same for several files, with one text for all of them. The app gives each one a number, in this order.
    // The first name is the one of the icon with the field, and finishRename() gets it. `fileIds` has the role
    // `fileId` of each file, or an empty text when the source has none.
    signal renameAllRequested(list<var> names, list<string> fileIds, string newName)
    // Ctrl+X, Ctrl+C and Ctrl+V. The names and the ids are as above. Nothing is cut or copied before the app does it.
    signal cutRequested(list<var> names, list<string> fileIds)
    signal copyRequested(list<var> names)
    signal pasteRequested
    // The user dropped icons. The view changes the places itself, and the app does these with the files. `folder` is
    // the name of a folder icon, and `folderId` is its role `fileId`. `column` and `row` are where the first copy goes.
    signal copyHereRequested(list<var> names, real column, real row)
    signal copyIntoRequested(list<var> names, var folder, string folderId)
    signal moveIntoRequested(list<var> names, list<string> fileIds, var folder, string folderId)
    // Another program drags files over the view. `list` has the bytes of its "text/uri-list". The app reads it, and then
    // calls setDragList() or refuseDragList() with the id. The desktop refuses the drag until then.
    signal dragListRead(real id, var list)
    // The user dropped these files, and the app copies or moves them. The answer to the other program is always "copy",
    // so that it deletes nothing. The README tells where this is not enough. `column` and `row` are where the first file goes.
    signal filesDropped(list<var> paths, bool isMove, real column, real row)
    // The same onto a folder icon. `folder` is its name, and `folderId` is its role `fileId`.
    signal filesDroppedInto(list<var> paths, bool isMove, var folder, string folderId)
    signal trashRequested(list<var> names, list<string> fileIds)
    // The same as trashRequested() for links to apps only, as in the menu. The apps stay installed.
    signal removeRequested(list<var> names, list<string> fileIds)
    // `onIcons` is true for the menu of the selected icons, and false for the menu of the desktop.
    // `position` is in this item.
    signal menuRequested(point position, bool onIcons)
    signal folderRequested

    readonly property MonitorIconsModel _model: iconsShown && problem === DesktopIcons.NoProblem ? places.iconsOn(monitor) : null
    // Each icon looks for itself here. A look in the lists would take too long with many cut files.
    readonly property var _cutKeys: new Set(selection.keysOf(cutNames, cutIds))
    // The ring shows.
    property bool _keys: false
    // Where the current icon is or was, in cells. Another icon near it is the next current one.
    property point _place: Qt.point(0, 0)
    // The icon with the field of a rename.
    property DesktopIcon _field: null
    // The file of this icon, and how many icons the field renames.
    property string _fieldId
    property int _fieldCount: 0
    // The user selected other icons while the app renames the files.
    property bool _fieldIsOld: false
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
    // The number of the present press that moves. A picture that comes late must not start a drag for a later one.
    property int _hold: 0
    // Whether the window was active before the present event.
    property bool _windowWasActive: false

    // Opens the field of a rename on an icon of this monitor. False when it is not here or has no rename.
    function startRename(name: var): bool {
        const icon = _iconNamed(name);
        if (icon === null || icon.kind === IconKind.Trash)
            return false;
        _endRename();
        selection.select([name]);
        return renameSelected();
    }

    // Opens the field for all selected icons, at the first one on this monitor. False when none is here, or when
    // one of them has no rename. As in the menu, that is the trash, and an app together with other icons.
    function renameSelected(): bool {
        const kinds = selection.values("kind");
        const icon = _iconNamed(places.inDesktopOrder(selection.names, monitor)[0]);
        if (icon === null || kinds.includes(IconKind.Trash) || (kinds.length > 1 && kinds.includes(IconKind.AppLink)))
            return false;
        _endRename();
        selection.renameStarted(root);
        selection.current = (icon as Delegate).placeName;
        _fieldId = _fileIds([selection.current])[0];
        _fieldCount = selection.count;
        _newName = "";
        _finalName = undefined;
        _field = icon;
        return true;
    }

    // The app tells the end of a rename, after places.rename() for each file with a new name. `name` and `newName`
    // are the ones from renameRequested(), or the first name and the text from renameAllRequested(). `error` is
    // the text for the user, or empty. The field shows the error and stays open, so give it only when no file has
    // a new name. False when the field of this rename is not there any more, so the app shows the error itself.
    function finishRename(name: var, newName: string, error: string): bool {
        const isLast = selection.isSameName(name, _renamed) && newName === _newName;
        if (isLast && error !== "")
            _newName = "";
        if (_field === null || !_renameWaits || !isLast)
            return false;
        if (error !== "") {
            if (_fieldIsOld) {
                _loseField(false);
                return false;
            }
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
        _fieldIsOld = false;
    }

    function _fileIds(names: list<var>): list<string> {
        return selection.valuesOf(names, "fileId").map(id => id ?? "");
    }

    // The field is for the icons that the user selected before it opened. Fewer of them can be left. The field ends
    // when the user selects others in the window of another monitor, and when an icon comes back with a new name.
    function _checkSelection(): void {
        if (_field === null)
            return;
        const isSame = selection.contains((_field as Delegate).placeName) && selection.count <= _fieldCount;
        if (isSame)
            _fieldCount = selection.count;
        else if (_renameWaits)
            _fieldIsOld = true;
        else
            _loseField(false);
    }

    // The field ends when another file has the name of its icon.
    function _checkFile(): void {
        if (_field === null)
            return;
        // The icon gets its new name after this call, and the model has it already.
        const name = _model.nameAt((_field as Delegate).index);
        if (_fileIds([name])[0] !== _fieldId)
            _loseField(true);
    }

    // The field ends, and the user did nothing for it. The keys that come now are still for the field. An icon
    // that takes them could open, or go to the trash.
    function _loseField(byKeys: bool): void {
        _focusIcons(byKeys);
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
        if (_fieldCount === 1) {
            renameRequested(_renamed, name);
            return;
        }
        // An icon can go to another place while the field is open. The text belongs to the icon with the field.
        const ordered = places.inDesktopOrder(selection.names, monitor);
        const names = [_renamed, ...ordered.filter(other => !selection.isSameName(other, _renamed))];
        renameAllRequested(names, _fileIds(names), name);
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

    // Return, F2, Ctrl+X and Ctrl+C use the current icon when the user selected none.
    function _pickCurrent(): void {
        if (selection.count === 0 && _keys && _currentRow() >= 0)
            selection.select([selection.current]);
    }

    // The selected icons for a cut or a copy. As in the menu, the trash and the link of an app have none.
    function _pickFiles(): list<var> {
        _pickCurrent();
        const kinds = selection.values("kind");
        return kinds.includes(IconKind.Trash) || kinds.includes(IconKind.AppLink) ? [] : selection.names;
    }

    function _askClipboard(key: int): void {
        if (key === Qt.Key_V) {
            pasteRequested();
            return;
        }
        const names = _pickFiles();
        if (names.length === 0)
            return;
        if (key === Qt.Key_X)
            cutRequested(names, _fileIds(names));
        else
            copyRequested(names);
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

    // The list of the selected files for other programs, or no bytes. A fault of the app does not stop the drag.
    function _fileList(): var {
        const none = new ArrayBuffer(0);
        const files = typeof fileListOf === "function" ? _pickFiles() : [];
        if (files.length === 0)
            return none;
        try {
            const list = fileListOf(files) ?? none;
            if (list instanceof ArrayBuffer)
                return list;
            console.warn("DesktopIcons: fileListOf returned no bytes, so other programs take nothing");
        } catch (error) {
            console.warn("DesktopIcons: fileListOf failed, so other programs take nothing:", error);
        }
        return none;
    }

    // A browser in a sandbox gets all files of a drag or none, and only files that are in the folder itself.
    function _canShare(): bool {
        const others = [IconKind.Folder, IconKind.AppLink, IconKind.LocationLink, IconKind.Trash];
        return !selection.values("kind").some(kind => others.includes(kind)) && !selection.values("isSymlink").includes(true);
    }

    // Starts the drag of the selected icons, or of this one alone. The picture needs a moment.
    function _drag(icon: Delegate): void {
        if (icon === null || icon === _field || (places.locked && !acceptsFiles && typeof fileListOf !== "function"))
            return;
        // The app can take its time for the list, and the user can hold another icon after that.
        const hold = _hold;
        if (!icon.selected)
            selection.select([icon.placeName]);
        _focusIcons(false);
        selection.current = icon.placeName;
        // A copy: the selection can change before the picture is there.
        const names = [...selection.names];
        const ids = _fileIds(names);
        const grabbed = names.findIndex(name => selection.isSameName(name, icon.placeName));
        const fileList = _fileList();
        if (hold !== _hold || (places.locked && !acceptsFiles && fileList.byteLength === 0))
            return;
        const share = fileList.byteLength > 0 && _canShare() ? fileShare : null;
        const scale = dragger.pictureScale();
        stack.count = names.length;
        stack.grabToImage(result => {
            if (hold === root._hold)
                dragger.start(names, ids, fileList, grabbed, result.image, Qt.size(stack.width, stack.height), share);
        }, Qt.size(Math.ceil(stack.width * scale), Math.ceil(stack.height * scale)));
    }

    // The answer of the app to dragListRead(): the exact bytes of absolute paths, and the name of the only file, which
    // must be safe to show. `refusedFolders` has the names of the folder icons that are among the files or in one of
    // them. They take nothing. A late answer does nothing.
    function setDragList(id: real, paths: list<var>, label: string, refusedFolders: list<var>): void {
        drops.setDragList(id, paths, label, refusedFolders);
    }

    // The desktop does not take the files. The reason goes to the log.
    function refuseDragList(id: real, reason: string): void {
        drops.refuseDragList(id, reason);
    }

    function _drop(action: int, names: list<var>, ids: list<string>, grabbed: int, target: var, targetId: string, column: real, row: real): void {
        switch (action) {
        case DropAction.Place:
            // The icon in the hand goes to the pointer, and the others keep their distance to it.
            places.move([names[grabbed], ...names.filter((name, index) => index !== grabbed)], monitor, column, row);
            break;
        case DropAction.CopyToDesktop:
            copyHereRequested(names, column, row);
            break;
        case DropAction.CopyToFolder:
            copyIntoRequested(names, target, targetId);
            break;
        case DropAction.MoveToFolder:
            moveIntoRequested(names, ids, target, targetId);
            break;
        case DropAction.MoveToTrash:
            trashRequested(names, ids);
            break;
        case DropAction.RemoveLinks:
            removeRequested(names, ids);
            break;
        }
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
            _loseField(true);
        if (_model === null)
            selection.clear();
    }

    // The monitor of the icons can go away before a delayed call runs. Then there is no root.
    Window.onActiveChanged: Qt.callLater(() => {
        if (root !== null)
            root._windowWasActive = root.Window.active;
    })
    Component.onCompleted: _windowWasActive = Window.active

    Connections {
        target: root.selection

        // One rename has one field, also when F2 comes in the window of another monitor.
        function onRenameStarted(view: Item): void {
            if (view === root || root._field === null)
                return;
            root._endRename();
            // The field had the focus of this window. The icons get the keys when the window is active again. The new
            // field gets its focus first, because the two views can be in one window.
            Qt.callLater(() => {
                if (root._field !== null)
                    return;
                board.focus = true;
                // The app opened the other field, and the user still types in this window.
                if (board.activeFocus) {
                    root._dropsRepeats = true;
                    calm.start();
                }
            });
        }

        // A file went away, or went to another monitor. The ring stays in this place.
        function onChanged(): void {
            root._checkSelection();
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

    Connections {
        target: root._model

        function onDataChanged(): void {
            root._checkFile();
        }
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
                ++root._hold;
                drawing = active && root._isEmpty(from);
                if (drawing)
                    root._focusIcons(false);
                else if (active && [PointerDevice.Mouse, PointerDevice.TouchPad].includes(centroid.device.type))
                    root._drag(board.childAt(from.x - board.x, from.y - board.y) as Delegate);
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
        // For the role that a source can leave out.
        required property var model
        // The exact bytes.
        required property var placeName
        required property real column
        required property real row
        readonly property point _cell: Qt.point(column, row)
        // A name can go to another icon, so the selection tells it and not the row.
        readonly property bool _isCurrent: root.selection.revision >= 0 && root.selection.isCurrent(placeName)

        x: column * root.cellWidth
        y: row * root.cellHeight
        fileId: model.fileId ?? ""
        iconSize: root.iconSize
        previews: root.previews
        selected: root.selection.revision >= 0 && root.selection.contains(placeName)
        current: root._keys && _isCurrent
        dropTarget: drops.target !== undefined && root.selection.isSameName(drops.target, placeName)
        cut: root._cutKeys.has(root.selection.keyOf(placeName, fileId))
        renaming: root._field === self
        renameCount: root._fieldCount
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

        objectName: "board"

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
            // The field of a rename has the keys. It leaves F2, and the app must not start another rename.
            if (root.isRenaming) {
                event.accepted = event.key === Qt.Key_F2;
                return;
            }
            // Other keys for the clipboard, such as Shift+Delete, can mean something else for files.
            const isClipboard = event.modifiers === Qt.ControlModifier && [Qt.Key_X, Qt.Key_C, Qt.Key_V].includes(event.key);
            // A held key does not open a file or a menu again and again. A held Escape ends a rename, and
            // the selection stays.
            if (event.isAutoRepeat && (isClipboard || [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space, Qt.Key_F2, Qt.Key_F10, Qt.Key_Menu, Qt.Key_Escape].includes(event.key))) {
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
            } else if (isClipboard) {
                root._askClipboard(event.key);
            } else if (event.key === Qt.Key_F2) {
                root._pickCurrent();
                if (!root.renameSelected())
                    return;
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
                    root._loseField(true);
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
            text: {
                switch (root.problem) {
                case DesktopIcons.Missing:
                    return qsTr("The desktop folder does not exist.");
                case DesktopIcons.NotAFolder:
                    return qsTr("A file has the name of the desktop folder.");
                }
                return qsTr("You do not have permission to read the desktop folder.");
            }

            PushButton {
                visible: root.problem === DesktopIcons.Missing
                text: qsTr("Create the folder")
                onClicked: root.folderRequested()
            }
        }
    }

    DesktopDropArea {
        id: drops

        anchors.fill: parent
        places: root.places
        origin: Qt.point(board.x, board.y)
        icons: root._model
        cellSize: Qt.size(root.cellWidth, root.cellHeight)
        iconSize: Qt.size(probe.implicitWidth, probe.implicitHeight)
        acceptsFiles: root.acceptsFiles
        sameDiskFolders: root.sameDiskFolders
        onIconsDropped: (action, names, fileIds, grabbed, target, targetId, column, row) => root._drop(action, names, fileIds, grabbed, target, targetId, column, row)
        onDragListRead: (id, list) => root.dragListRead(id, list)
        onFilesDropped: (paths, isMove, column, row) => root.filesDropped(paths, isMove, column, row)
        onFilesDroppedInto: (paths, isMove, folder, folderId) => root.filesDroppedInto(paths, isMove, folder, folderId)
    }

    DropText {
        action: drops.action
        count: drops.count
        label: drops.label
        targetLabel: drops.targetLabel
        pointer: drops.pointer
        bounds: Qt.rect(root.leftInset, root.topInset, board.width, board.height)
    }

    IconDrag {
        id: dragger
    }

    // The picture of a drag. Only grabToImage() draws it.
    Item {
        opacity: 0

        DragStack {
            id: stack

            objectName: "stack"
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
        changed: 0
        isSymlink: false
        mayLaunch: false
    }
}
