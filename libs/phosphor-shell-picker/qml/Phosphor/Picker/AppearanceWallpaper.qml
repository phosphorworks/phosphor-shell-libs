// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Style as Style
import QtQuick.Controls.Basic as Basic

// The wallpaper. The pictures show in one of two forms. The ribbon is one row, and its current picture
// is open to its full shape. The library is a grid of all the pictures. A press on a picture, or an
// arrow key, previews it on the desktop. The footer of the window applies or reverts it.
FocusScope {
    id: root
    required property var controller
    // The picture that the shell draws while the user chose none.
    property Component fallbackWallpaper: null
    signal imagesRequested
    property string view: "ribbon"
    property string filter: "All"
    property string query: ""
    property bool options: false
    readonly property var screens: controller.screens
    readonly property bool several: screens.length > 1
    readonly property var assignments: Appearance.settings.wallpapers
    readonly property var assignment: assignments[controller.selectedScreen] || assignments[""] || ({})
    readonly property var library: AppearanceLibrary.wallpapers
    readonly property var wallpaper: entryOf(current)
    // The picture that the user pressed, until the store has it: the library reads its colors first.
    property string _pressed: ""
    property bool _reading: false
    readonly property string current: _reading && AppearanceLibrary.busy ? _pressed : assignment.path || ""
    // The picture that the desktop has without the preview.
    readonly property string saved: {
        const walls = AppearanceStore.savedValues.wallpapers;
        return (walls[controller.selectedScreen] || walls[""] || {}).path || "";
    }
    // The colors that the shell takes from this wallpaper.
    readonly property var colors: Appearance.wallpaperStops(assignment.path || "") || AppearanceLibrary.wallpaper(assignment.path || "").colors || Appearance.settings.wallpaperColors
    // The first entry is the picture of the shell, which has no path.
    readonly property var all: (fallbackWallpaper ? [
            {
                path: "",
                name: qsTr("Default")
            }
        ] : []).concat(library)
    readonly property var _byPath: new Map(all.map(wall => [wall.path, wall]))
    // The lists have only what a picture shows: the colors of a picture that the library reads later
    // must not make the pictures again.
    readonly property var filtered: all.filter(wall => (filter === "All" || wall.collection === filter) && wall.name.toLocaleLowerCase().includes(query.trim().toLocaleLowerCase())).map(wall => face(wall))
    readonly property bool grid: view === "library" || query.trim() !== ""
    // The pictures of the ribbon in their order: the one of the desktop is the first. The order stays
    // while the page is open, so that a picture does not move below the pointer. The library has all the
    // pictures: the ribbon has the first ones only, because each of them holds a decoded picture.
    readonly property int ribbonLimit: 24
    property var _order: []
    readonly property var ribbon: _order.map(path => entryOf(path)).filter(wall => wall.name !== undefined).map(wall => face(wall))
    readonly property var shown: grid ? filtered : ribbon
    readonly property int columns: width < 480 ? 2 : 5
    // The room around a picture for its plate and for the focus ring outside the plate.
    readonly property real edge: Design.Metrics.space4 + Design.Metrics.focusOffset
    implicitHeight: options ? optionsColumn.implicitHeight : main.implicitHeight

    function face(wall: var): var {
        return {
            path: wall.path,
            name: wall.name
        };
    }
    function entryOf(path: string): var {
        return _byPath.get(path) || (path !== "" ? AppearanceLibrary.wallpaper(path) : {});
    }
    function choose(path: string, fit: string): void {
        if (path === "") {
            _reading = false;
            AppearanceLibrary.clearWallpaper(controller.linked ? "" : controller.selectedScreen, screens.map(screen => screen.value));
            return;
        }
        _pressed = path;
        _reading = AppearanceLibrary.chooseWallpaper(path, controller.linked ? "" : controller.selectedScreen, fit || assignment.fit || "fill");
    }
    function move(by: int): void {
        if (shown.length === 0)
            return;
        const at = shown.findIndex(wall => wall.path === current);
        const next = at < 0 ? 0 : Math.max(0, Math.min(shown.length - 1, at + by));
        if (next !== at)
            choose(shown[next].path, "");
    }
    function pictureOf(name: string): string {
        return (assignments[name] || assignments[""] || {}).path || "";
    }
    // Puts the pictures that are new in the library at the end of the ribbon, and a picture that the
    // user chose in the library at its start.
    function arrange(): void {
        const first = _order.includes(current) ? _order : [current].concat(_order);
        const taken = new Set(first);
        const order = first.concat(all.map(wall => wall.path).filter(path => !taken.has(path))).slice(0, ribbonLimit);
        if (order.length !== _order.length || order.some((path, index) => path !== _order[index]))
            _order = order;
    }
    function leaveOptions(): void {
        options = false;
        optionsButton.forceActiveFocus(Qt.OtherFocusReason);
    }
    // The map goes away with the second screen, and a control beside it gets the focus first.
    function followScreens(): void {
        if (!several && screenMap.activeFocus)
            optionsButton.forceActiveFocus(root.Window.window.activeFocusItem.visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason);
        else if (!several && screenMap.focus)
            optionsButton.focus = true;
        screenMap.active = several;
    }
    onSeveralChanged: followScreens()
    onAllChanged: arrange()
    onCurrentChanged: arrange()
    Keys.onEscapePressed: event => {
        event.accepted = options;
        if (options)
            leaveOptions();
    }
    Component.onCompleted: {
        arrange();
        followScreens();
    }

    Column {
        id: main
        width: parent.width
        visible: !root.options
        spacing: Design.Metrics.gapLoose

        Item {
            width: parent.width
            height: Design.Metrics.fieldHeight
            Design.SearchField {
                id: search
                objectName: "wallpaperSearch"
                anchors.left: parent.left
                anchors.right: tools.left
                anchors.rightMargin: Design.Metrics.gap
                placeholderText: qsTr("Search")
                Accessible.name: qsTr("Search the pictures")
                onTextChanged: root.query = text
            }
            Row {
                id: tools
                anchors.right: parent.right
                height: parent.height
                spacing: Design.Metrics.gap
                Loader {
                    id: screenMap
                    anchors.verticalCenter: parent.verticalCenter
                    active: false
                    visible: active
                    sourceComponent: LookScreens {
                        objectName: "screenMap"
                        screens: root.screens
                        linked: root.controller.linked
                        current: root.controller.selectedScreen
                        fallback: root.fallbackWallpaper
                        pictureOf: root.pictureOf
                        onPicked: name => {
                            root.controller.linked = false;
                            root.controller.selectedScreen = name;
                        }
                        onLinkToggled: {
                            root.controller.linked = !root.controller.linked;
                            if (root.controller.linked)
                                root.choose(root.assignment.path || "", "");
                        }
                    }
                }
                Design.IconButton {
                    objectName: "wallpaperView"
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: root.query.trim() === ""
                    iconName: root.grid ? "chevronUp" : "grid"
                    text: root.grid ? qsTr("Ribbon") : qsTr("Library")
                    LookTip {}
                    onClicked: root.view = root.grid ? "ribbon" : "library"
                }
                Design.IconButton {
                    id: optionsButton
                    objectName: "wallpaperOptions"
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "tune"
                    text: qsTr("Options")
                    LookTip {}
                    onClicked: {
                        root.options = true;
                        back.forceActiveFocus(Qt.OtherFocusReason);
                    }
                }
            }
        }

        Item {
            width: parent.width
            height: Design.Metrics.controlHeight
            visible: root.grid
            LookSegmented {
                label: qsTr("Source")
                options: [["All", qsTr("All")], ["Abstract", qsTr("Abstract")], ["Nature", qsTr("Nature")], ["Added", qsTr("Added")]].map(entry => ({
                            value: entry[0],
                            text: entry[1]
                        }))
                current: root.filter
                onChosen: kind => root.filter = kind
            }
            Design.IconButton {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                enabled: !AppearanceLibrary.busy
                iconName: "plus"
                text: qsTr("Add pictures from files")
                LookTip {}
                onClicked: root.imagesRequested()
            }
        }

        // The pictures: the ribbon or the library, in the same place. It is one stop of the Tab key, and
        // the arrow keys move through the pictures.
        FocusScope {
            id: body
            objectName: "wallpaperPictures"
            readonly property bool ring: activeFocus && _keyboard
            property bool _keyboard: true
            readonly property real cell: Math.floor((width + Design.Metrics.gapLoose - 2 * Design.Metrics.space4) / root.columns)
            readonly property real cellHeight: Math.round((cell - Design.Metrics.gapLoose) * 9 / 16) + Design.Metrics.gapLoose
            width: parent.width
            height: root.shown.length === 0 ? empty.implicitHeight : root.grid ? Math.round(cellHeight * 3.45) : strip.sliceHeight + 2 * Design.Metrics.space4
            activeFocusOnTab: root.shown.length > 0
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Pictures")
            onActiveFocusChanged: if (activeFocus)
                _keyboard = true
            Keys.onPressed: event => {
                const steps = {
                    [Qt.Key_Left]: -1,
                    [Qt.Key_Right]: 1,
                    [Qt.Key_Up]: root.grid ? -root.columns : 0,
                    [Qt.Key_Down]: root.grid ? root.columns : 0
                };
                if (steps[event.key] === undefined)
                    return;
                body._keyboard = true;
                // Down opens the library, and Up goes back from its first row.
                const at = root.shown.findIndex(wall => wall.path === root.current);
                if (event.key === Qt.Key_Down && !root.grid) {
                    root.view = "library";
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_Up && root.grid && at < root.columns) {
                    if (root.query.trim() === "")
                        root.view = "ribbon";
                    event.accepted = true;
                    return;
                }
                if (!steps[event.key])
                    return;
                root.move(steps[event.key]);
                event.accepted = true;
            }

            // The ring is on the current picture. When that is not in the list, it is on the list.
            Item {
                id: listFocus
                anchors.fill: parent
                readonly property bool visualFocus: body.ring && !root.shown.some(wall => wall.path === root.current)
                Design.FocusRing {
                    target: listFocus
                }
            }

            Flickable {
                id: strip
                readonly property real sliceHeight: root.width < 480 ? 132 : 168
                readonly property real slice: root.width < 480 ? 56 : 88
                readonly property real wide: Math.round(sliceHeight * 16 / 9)
                readonly property int at: root.ribbon.findIndex(wall => wall.path === root.current)
                // The width with no picture below the pointer: that picture is wider.
                readonly property real settled: Math.max(0, root.ribbon.length - 1) * (slice + Design.Metrics.gap) + wide + 2 * root.edge
                // The position that puts the current picture in the center.
                readonly property real wanted: Math.max(0, Math.min(Math.max(0, settled - width), Math.max(0, at) * (slice + Design.Metrics.gap) + root.edge + wide / 2 - width / 2))
                // The strip reaches out of the page by the ring, so that the clip does not cut it.
                x: -root.edge
                y: -Design.Metrics.focusOffset
                width: parent.width + 2 * root.edge
                height: sliceHeight + 2 * root.edge
                contentWidth: slices.width + 2 * root.edge
                visible: !root.grid
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                onWantedChanged: if (!dragging && !flicking)
                    contentX = wanted
                Behavior on contentX {
                    enabled: !strip.dragging && !strip.flicking
                    Design.FlowSpring {}
                }
                Row {
                    id: slices
                    x: root.edge
                    y: root.edge
                    spacing: Design.Metrics.gap
                    Repeater {
                        model: strip.visible ? root.ribbon : []
                        LookPicture {
                            required property var modelData
                            objectName: "picture-" + modelData.path
                            text: modelData.name
                            path: modelData.path
                            fallback: root.fallbackWallpaper
                            isCurrent: modelData.path === root.current
                            chosen: modelData.path === root.saved
                            ring: isCurrent && body.ring
                            width: isCurrent ? strip.wide : hovered ? strip.slice + Design.Metrics.space8 : strip.slice
                            height: strip.sliceHeight
                            onClicked: {
                                body.forceActiveFocus(Qt.MouseFocusReason);
                                body._keyboard = false;
                                root.choose(modelData.path, "");
                            }
                            Behavior on width {
                                Design.FlowSpring {}
                            }
                        }
                    }
                }
            }
            GridView {
                id: pictures
                x: -root.edge
                y: -Design.Metrics.focusOffset
                width: parent.width + Design.Metrics.gapLoose + root.edge
                height: parent.height + Design.Metrics.focusOffset
                topMargin: root.edge
                leftMargin: root.edge
                cellWidth: body.cell
                cellHeight: body.cellHeight
                visible: root.grid && count > 0
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                keyNavigationEnabled: false
                highlightFollowsCurrentItem: false
                model: root.grid ? root.filtered : []
                readonly property int at: root.filtered.findIndex(wall => wall.path === root.current)
                function reveal(): void {
                    if (visible && at >= 0)
                        positionViewAtIndex(at, GridView.Contain);
                }
                // The path of the current picture can change two times in one choice.
                onAtChanged: Qt.callLater(reveal)
                onVisibleChanged: Qt.callLater(reveal)
                Basic.ScrollBar.vertical: Style.ScrollBar {}
                delegate: Item {
                    id: cell
                    required property var modelData
                    width: pictures.cellWidth
                    height: pictures.cellHeight
                    LookPicture {
                        objectName: "picture-" + cell.modelData.path
                        width: parent.width - Design.Metrics.gapLoose
                        height: parent.height - Design.Metrics.gapLoose
                        text: cell.modelData.name
                        path: cell.modelData.path
                        fallback: root.fallbackWallpaper
                        isCurrent: path === root.current
                        chosen: path === root.saved
                        ring: isCurrent && body.ring
                        onClicked: {
                            body.forceActiveFocus(Qt.MouseFocusReason);
                            body._keyboard = false;
                            root.choose(path, "");
                        }
                    }
                }
            }
            Design.EmptyState {
                id: empty
                width: parent.width
                visible: root.shown.length === 0
                iconName: root.query.trim() !== "" ? "search" : "image"
                text: root.query.trim() !== "" ? qsTr("No match") : qsTr("No pictures")
                Design.PushButton {
                    text: qsTr("Show all pictures")
                    onClicked: {
                        search.clear();
                        root.filter = "All";
                    }
                }
            }
        }

        // The current picture: its name, its size and the colors that the shell takes from it.
        Item {
            width: parent.width
            height: Design.Metrics.fieldHeight
            LookText {
                id: nameLabel
                objectName: "wallpaperName"
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width - sizeLabel.width - swatches.width - 2 * Design.Metrics.gapLoose)
                text: root.wallpaper.name || ""
                size: Design.Metrics.textRow
                strong: true
                wrapMode: Text.NoWrap
                elide: Text.ElideRight
            }
            LookText {
                id: sizeLabel
                anchors.left: nameLabel.right
                anchors.leftMargin: Design.Metrics.gap
                anchors.baseline: nameLabel.baseline
                objectName: "wallpaperSize"
                text: AppearanceLibrary.imageSize(root.wallpaper.path || "")
                size: Design.Metrics.textLabel
                font.family: Design.Metrics.fontMono
                muted: true
                wrapMode: Text.NoWrap
            }
            Row {
                id: swatches
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: Design.Metrics.space4
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Colors from the picture")
                Design.Spinner {
                    size: Design.Metrics.iconSmall
                    visible: AppearanceLibrary.busy
                    color: Design.Theme.muted
                }
                Repeater {
                    objectName: "wallpaperColors"
                    model: AppearanceLibrary.busy ? [] : root.colors
                    Rectangle {
                        required property color modelData
                        width: Design.Metrics.iconSmall
                        height: width
                        radius: width / 2
                        color: modelData
                        border.width: Design.Metrics.lineWidth
                        border.color: Design.Theme.line
                    }
                }
            }
        }
    }

    Column {
        id: optionsColumn
        width: parent.width
        visible: root.options
        spacing: Design.Metrics.gapLoose
        Row {
            spacing: Design.Metrics.space4
            Design.IconButton {
                id: back
                objectName: "wallpaperBack"
                iconName: "chevronLeft"
                text: qsTr("Back to the pictures")
                onClicked: root.leaveOptions()
            }
            LookText {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Options")
                size: Design.Metrics.textHeading
                strong: true
                Accessible.role: Accessible.Heading
            }
        }
        Design.SettingGroup {
            width: parent.width
            LookChoice {
                objectName: "wallpaperPosition"
                text: qsTr("Position")
                enabled: !!root.assignment.path
                options: [["fill", qsTr("Fill")], ["fit", qsTr("Fit")], ["stretch", qsTr("Stretch")], ["center", qsTr("Center")]].map(entry => ({
                            value: entry[0],
                            text: entry[1]
                        }))
                value: root.assignment.fit || "fill"
                onPicked: fit => root.choose(root.assignment.path, fit)
            }
            LookToggle {
                objectName: "colorsFromPicture"
                text: qsTr("Colors from the picture")
                checked: Appearance.settings.palette === "wallpaper"
                onToggled: on => {
                    AppearanceStore.choosePaletteSource(on ? "wallpaper" : "previous");
                    if (on && root.assignment.path)
                        root.choose(root.assignment.path, "");
                }
            }
        }
    }
}
