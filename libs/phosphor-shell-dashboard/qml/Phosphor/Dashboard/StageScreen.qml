// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets

// The desktop of the current workspace, smaller: its windows in their places, and the empty zones.
//
// A strip is wider than the screen and moves in this item. The part in view is the one of the screen, moved
// only so far that the selected window shows, until the user selects a window or moves the strip.
//
// The owner has the selection and the drag. The screen tells it about each press and each step of a drag, and
// shows `target`, the place that the window goes to.
Item {
    id: root

    required property WindowPlaces layout
    property string selectedId: ""
    // The selection has the ring of the keyboard.
    property bool cursorShown: false
    // An empty zone takes the selected window.
    property bool canPlace: false
    // The strip does not move to the selection yet, because a second click can follow.
    property bool waitsForClick: false
    // A press can move a window or the strip. The owner turns it off below a menu, because a drag takes a press from
    // a button there, and the menu does not move with the strip.
    property bool draggable: true
    property bool livePreviews: true
    // A change moves the windows and the strip with a spring.
    property bool animated: false
    // The window of the drag, and its target as WindowPlaces.dropAt() gives it.
    property string draggedId: ""
    property var target: ({
            "kind": "",
            "id": ""
        })
    readonly property bool overflows: layout.extent.length > 1.001
    // The leading edge of the part in view and its size, as parts of the strip.
    readonly property real viewStart: layout.vertical ? strip.contentY / Math.max(1, strip.contentHeight) : strip.contentX / Math.max(1, strip.contentWidth)
    readonly property real viewSize: 1 / layout.extent.length
    // The windows of a strip that want attention. `from` and `to` are the edges of the part that has the dot, as
    // parts of the strip: the corner of the window, or the full window when the dot is on one of its tabs.
    readonly property var attention: overflows ? [].concat(...layout.places.map(place => _attentionOf(place))) : []
    // A button or a finger is down on a window.
    readonly property bool held: _held !== null && _held.down

    signal windowClicked(string windowId)
    signal zoneClicked(string cellId)
    signal tabPicked(string windowId)
    // `position` is a position in the scene.
    signal menuRequested(string windowId, point position)
    // `handler` is the source of the drag, and `position` is a position in the scene. `front` is the window that
    // the place shows. It is not `windowId` when the user moves a different tab of the place.
    signal dragStarted(QtObject handler, string windowId, string front, point position, bool shift)
    signal dragMoved(QtObject handler, point position, bool shift)
    signal dragFinished(QtObject handler)
    signal dragCanceled(QtObject handler)

    property Item _held: null
    // The leading edge of the part in view, from the start of the strip, in parts of the screen.
    property real _view: 0
    property bool _followsScreen: true

    function _apply() {
        const at = Math.max(0, Math.min(layout.extent.length - 1, _view));
        strip.contentX = layout.scrolling && !layout.vertical ? at * width : 0;
        strip.contentY = layout.vertical ? at * height : 0;
    }
    // The strip changed. The part in view stays.
    function _keepView() {
        if (_followsScreen)
            _view = _viewWith(waitsForClick ? "" : selectedId, -layout.extent.first);
        _apply();
    }
    function _attentionOf(place: var): var {
        const front = place.window, asking = place.asking;
        if (front?.urgent !== true && asking.length === 0)
            return [];
        const frame = _frameOf(place), vertical = layout.vertical;
        const size = Math.max(1, vertical ? strip.contentHeight : strip.contentWidth);
        const start = vertical ? frame.y : frame.x, end = vertical ? frame.y + frame.height : frame.x + frame.width;
        const corner = vertical ? start + Design.Metrics.space12 : end - Design.Metrics.space12 - Design.Metrics.space8;
        const marks = asking.map(tab => ({
                    "title": layout.titleOf(tab),
                    "from": start / size,
                    "to": end / size
                }));
        if (front.urgent === true)
            marks.push({
                "title": layout.titleOf(front),
                "from": corner / size,
                "to": (corner + Design.Metrics.space8) / size
            });
        return marks;
    }
    // Shows the part of the strip that the screen shows.
    function followScreen() {
        _followsScreen = true;
        _keepView();
    }
    // Shows a window of the strip.
    function reveal(windowId: string) {
        if (!layout.scrolling || !layout.places.some(entry => entry.window.windowId === windowId))
            return;
        _followsScreen = false;
        _view = _viewWith(windowId, _view);
        _apply();
    }
    // The part in view that is nearest to `view` and has the window.
    function _viewWith(windowId: string, view: real): real {
        const place = layout.scrolling ? layout.places.find(entry => entry.window.windowId === windowId) : null;
        if (!place)
            return view;
        const size = layout.vertical ? place.h : place.w;
        const at = (layout.vertical ? place.y : place.x) - layout.extent.first;
        if (at > view - 0.002 && at + size < view + 1.002)
            return view;
        // The window has the same space to the edge of the screen as a window at the end of the strip.
        const gap = Design.Metrics.space8 / 2 / Math.max(1, layout.vertical ? height : width);
        const space = Math.max(0, Math.min(gap, (1 - size) / 2));
        const start = at < 0.002 ? at : at - space;
        const end = at + size > layout.extent.length - 0.002 ? at + size : at + size + space;
        return Math.max(0, Math.min(start, Math.max(view, end - 1)));
    }
    // The item of a window that is in view, or null.
    function windowItem(windowId: string): Item {
        for (let i = 0; i < tiles.count; ++i) {
            const tile = tiles.itemAt(i);
            if (tile && tile.windowId === windowId && tile.isInView)
                return tile;
        }
        return null;
    }
    // The target of a window at a position of this item.
    function targetAt(windowId: string, position: point, asTab: bool): var {
        if (!root.contains(position))
            return layout.dropAt(windowId, NaN, NaN, asTab);
        const first = layout.extent.first;
        return layout.dropAt(windowId, (position.x + strip.contentX) / width + (layout.vertical ? 0 : first), (position.y + strip.contentY) / height + (layout.vertical ? first : 0), asTab);
    }
    // The space at an edge of the screen is two times the one between two windows.
    function _frameOf(place: var): rect {
        const x = place.x - (layout.vertical ? 0 : layout.extent.first), y = place.y - (layout.vertical ? layout.extent.first : 0);
        const endX = layout.vertical ? 1 : layout.extent.length, endY = layout.vertical ? layout.extent.length : 1;
        const gap = Design.Metrics.space8;
        const near = at => at < 0.002 ? gap : gap / 2;
        const far = (at, end) => at > end - 0.002 ? gap : gap / 2;
        const left = Math.round(x * width) + near(x), top = Math.round(y * height) + near(y);
        const right = Math.round((x + place.w) * width) - far(x + place.w, endX);
        const bottom = Math.round((y + place.h) * height) - far(y + place.h, endY);
        return Qt.rect(left, top, Math.max(1, right - left), Math.max(1, bottom - top));
    }

    onWidthChanged: _apply()
    onHeightChanged: _apply()

    Connections {
        target: root.layout

        function onExtentChanged() {
            root._keepView();
        }
    }

    Flickable {
        id: strip

        objectName: "stage-strip"
        anchors.fill: parent
        contentWidth: root.layout.vertical ? width : width * root.layout.extent.length
        contentHeight: root.layout.vertical ? height * root.layout.extent.length : height
        interactive: root.overflows && root.draggable
        // The mouse moves a window. The wheel and a finger move the strip.
        acceptedButtons: Qt.NoButton
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        onMovementStarted: root._followsScreen = false
        onContentXChanged: if (moving && !root.layout.vertical)
            root._view = contentX / width
        onContentYChanged: if (moving && root.layout.vertical)
            root._view = contentY / height

        Behavior on contentX {
            enabled: root.animated && !strip.moving

            Design.FlowSpring {}
        }
        Behavior on contentY {
            enabled: root.animated && !strip.moving

            Design.FlowSpring {}
        }

        WheelHandler {
            enabled: strip.interactive
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: event => {
                const by = (event.angleDelta.x || event.angleDelta.y) / 120;
                root._followsScreen = false;
                root._view = Math.max(0, Math.min(root.layout.extent.length - 1, root._view - by * 0.2));
                root._apply();
            }
        }

        Repeater {
            id: tiles

            model: root.layout.keys

            StageWindow {
                id: tile

                required property string key
                readonly property var place: root.layout.places.find(entry => entry.key === key) ?? ({
                        "x": 0,
                        "y": 0,
                        "w": 0,
                        "h": 0,
                        "window": null,
                        "cellId": "",
                        "number": "",
                        "asking": [],
                        "urgent": false
                    })
                readonly property string windowId: String(place.window?.windowId ?? "")
                readonly property rect frame: root._frameOf(place)
                readonly property bool isInView: x + width > strip.contentX && x < strip.contentX + strip.width && y + height > strip.contentY && y < strip.contentY + strip.height
                readonly property bool isTarget: root.target.kind === "cell" ? place.cellId === root.target.id : ["tab", "column"].includes(root.target.kind) && windowId === root.target.id

                objectName: "stage-window"
                x: frame.x
                y: frame.y
                width: frame.width
                height: frame.height
                z: selected ? 1 : 0
                windowInfo: place.window
                number: place.number
                label: place.window ? root.layout.titleOf(place.window) : place.number !== "" ? qsTr("Zone %1, empty").arg(place.number) : qsTr("Empty zone")
                description: place.window ? root.layout.describePlace(place) : root.canPlace ? qsTr("Puts the selected window here") : ""
                iconSource: root.layout.iconOf(place.window)
                tabs: root.layout.tabsOf(place.window)
                titleOf: window => root.layout.titleOf(window)
                urgent: place.urgent === true
                selected: windowId !== "" && windowId === root.selectedId
                cursor: selected && root.cursorShown
                dragged: windowId !== "" && windowId === root.draggedId
                dropTarget: isTarget
                addsTab: root.target.kind === "tab"
                zoneShown: root.draggedId !== "" && root.layout.map?.mode === 0
                takesWindow: root.canPlace
                livePreview: root.livePreviews && isInView
                drawn: isInView
                onDownChanged: if (down)
                    root._held = tile
                onPressed: hold.reset()
                onCanceled: hold.reset()
                onClicked: {
                    if (hold.takesClick())
                        return;
                    if (windowId !== "")
                        root.windowClicked(windowId);
                    else if (place.cellId !== "")
                        root.zoneClicked(place.cellId);
                }
                onTabPicked: id => root.tabPicked(id)
                onTabHeld: (id, position) => root.menuRequested(id, position)

                Behavior on x {
                    enabled: root.animated

                    Design.FlowSpring {}
                }
                Behavior on y {
                    enabled: root.animated

                    Design.FlowSpring {}
                }
                Behavior on width {
                    enabled: root.animated

                    Design.FlowSpring {}
                }
                Behavior on height {
                    enabled: root.animated

                    Design.FlowSpring {}
                }

                TapHandler {
                    enabled: tile.windowId !== ""
                    acceptedButtons: Qt.RightButton
                    // A finger has no buttons, so each tap would count.
                    acceptedDevices: PointerDevice.AllDevices & ~PointerDevice.TouchScreen
                    onTapped: point => root.menuRequested(tile.windowAt(point.scenePosition), point.scenePosition)
                }
                LongTouch {
                    id: hold

                    enabled: tile.windowId !== ""
                    onHeld: position => root.menuRequested(tile.windowId, position)
                }
                DragHandler {
                    id: drag

                    // The drag that the owner knows. Escape can end it before the button goes up.
                    property bool _started: false

                    target: null
                    enabled: tile.windowId !== "" && root.draggable
                    // A finger moves the strip.
                    acceptedDevices: root.overflows ? PointerDevice.AllDevices & ~PointerDevice.TouchScreen : PointerDevice.AllDevices
                    onCentroidChanged: if (active && _started)
                        root.dragMoved(drag, centroid.scenePosition, (centroid.modifiers & Qt.ShiftModifier) !== 0)
                    onActiveChanged: {
                        if (active) {
                            _started = true;
                            root.dragStarted(drag, tile.windowAt(centroid.scenePressPosition), tile.windowId, centroid.scenePosition, (centroid.modifiers & Qt.ShiftModifier) !== 0);
                        } else {
                            // The handler tells its end before it tells the reason.
                            ends.restart();
                        }
                    }
                    // Only the release of the button or of the finger moves the window. A drag also ends
                    // when another item takes the pointer, or when the window has no place any more.
                    onGrabChanged: (transition, point) => {
                        if (_started && enabled && transition === PointerDevice.UngrabExclusive && point.state === EventPoint.Released) {
                            _started = false;
                            root.dragFinished(drag);
                        }
                    }
                    Component.onDestruction: if (_started)
                        root?.dragCanceled(drag)
                }
                Timer {
                    id: ends

                    interval: 0
                    onTriggered: if (drag._started && !drag.active) {
                        drag._started = false;
                        root.dragCanceled(drag);
                    }
                }
            }
        }
    }

    Design.EmptyState {
        objectName: "stage-empty"
        anchors.centerIn: parent
        visible: root.layout.places.length === 0
        iconName: "window"
        text: root.layout.windows.length === 0 ? qsTr("No windows") : (root.layout.map?.mode ?? -1) < 0 ? qsTr("Placement off") : qsTr("No windows on the screen")
    }
}
