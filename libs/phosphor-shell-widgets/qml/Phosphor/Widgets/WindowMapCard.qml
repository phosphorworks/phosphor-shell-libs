// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import Phosphor.Design as Design
import Phosphor.Theme

AbstractButton {
    id: root
    property var windowInfo: ({})
    property string iconName: ""
    property bool livePreview: !row
    property bool row: false
    // A selection that stays when the cursor moves: a 2 px edge and a top
    // bar in the text role, or in a row a 2 px edge in the accent color.
    property bool selected: false
    // The cursor of the arrow keys: keyboard focus, so the focus ring
    // outside the card, as for the visual focus of the card itself.
    property bool cursor: false
    property bool draggable: false
    property int dragAcceptedModifiers: Qt.KeyboardModifierMask
    property bool tabDropTarget: false
    // Shift is down in the drag of this card.
    readonly property bool dragShift: drag._shiftHeld
    property int colorIndex: 0
    readonly property string windowId: windowInfo && windowInfo.windowId ? String(windowInfo.windowId) : ""
    readonly property bool hasLiveFrame: thumbnail.hasFrame
    // Room around the card for its focus ring, inside the cell that a list
    // gives it: a list that clips then shows the whole ring.
    property real ringRoom: 0
    // The card without the room of its ring decides the layout.
    readonly property bool horizontal: row || height - 2 * ringRoom < 92
    readonly property bool compactOverlay: !row && hasLiveFrame
    readonly property color hue: Appearance.windowColor(colorIndex)
    readonly property string appName: {
        if (windowInfo.occupied === false && !windowInfo.windowId)
            return qsTr("Empty zone %1").arg(windowInfo.zoneNumber || "");
        const id = String(windowInfo.appId || windowInfo.label || "").replace(/\.desktop$/, "").split(".").pop();
        return id ? id.charAt(0).toUpperCase() + id.slice(1).replace(/[-_]/g, " ") : qsTr("Window");
    }
    readonly property string appIcon: {
        if (root.iconName !== "")
            return root.iconName;
        if (windowInfo && windowInfo.iconName)
            return String(windowInfo.iconName);
        if (windowInfo && windowInfo.appId)
            return String(windowInfo.appId);
        return "";
    }
    signal dragStarted(real localX, real localY)
    signal dragMoved(real localX, real localY)
    signal dragFinished(real localX, real localY)
    signal dragCanceled
    implicitHeight: 56 + 2 * ringRoom
    implicitWidth: 200 + 2 * ringRoom
    // Hover, clicks and drags count on the card, not in the room of its
    // ring.
    containmentMask: background
    padding: 10 + ringRoom
    topInset: ringRoom
    bottomInset: ringRoom
    leftInset: ringRoom
    rightInset: ringRoom
    Accessible.name: appName + ", " + (windowInfo.title || "")
    PlainToolTip {
        objectName: "window-map-card-tooltip"
        shown: root.hovered
        text: root.windowInfo.title || ""
    }
    background: Rectangle {
        id: bg
        radius: root.row ? Design.Metrics.radiusControl : Appearance.radius * 0.45
        color: root.tabDropTarget ? Qt.tint(root.row ? Appearance.card : Appearance.recess, Qt.alpha(Appearance.accent, StateLayer.dragged)) : root.row ? (root.selected || root.cursor ? Design.Theme.card : Design.Theme.surface) : Qt.tint(Appearance.recess, Qt.alpha(root.hue, root.selected || root.cursor ? 0.22 : 0.12))
        // A selection that is not the cursor is a state of the window: a 2 px
        // edge and a top bar in the text role, and in a row an edge of the
        // accent alone. The cursor and the visual focus are keyboard focus:
        // the ring outside the card.
        readonly property bool showsSelection: root.selected && !root.cursor && !root.tabDropTarget
        border.width: root.tabDropTarget || showsSelection ? 2 : 1
        border.color: root.tabDropTarget ? Appearance.accent : root.row ? (showsSelection ? Design.Theme.accent : Design.Theme.line) : showsSelection ? Appearance.text : Qt.alpha(root.hue, 0.44)
        RoundClip {
            anchors.fill: parent
            anchors.margins: bg.border.width
            // The preview clips here, not on the card: the focus ring of the
            // card stands outside it.
            radius: Math.max(0, bg.radius - bg.border.width)
            active: root.hasLiveFrame
            WindowThumbnail {
                id: thumbnail
                objectName: "window-map-card-thumbnail"
                anchors.fill: parent
                windowId: root.windowId
                active: root.livePreview && root.visible && root.windowId !== "" && (!root.windowInfo || root.windowInfo.occupied !== false) && root.width >= 32 && root.height >= 24
                visible: active
                fillMode: WindowThumbnail.PreserveAspectCrop
            }
            Rectangle {
                visible: root.compactOverlay
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: Math.min(Math.max(0, bg.height - bg.border.width * 2), 64)
                gradient: Gradient {
                    GradientStop {
                        position: 0.0
                        color: "transparent"
                    }
                    GradientStop {
                        position: 0.45
                        color: Qt.alpha(Appearance.recess, 0.72)
                    }
                    GradientStop {
                        position: 1.0
                        color: Qt.alpha(Appearance.recess, 0.92)
                    }
                }
            }
        }
        HoverCover {
            objectName: "card-hover"
            radius: parent.radius
            shown: root.enabled && root.hovered && !root.tabDropTarget
        }
        Rectangle {
            objectName: "card-selection-bar"
            visible: !root.row && parent.showsSelection
            x: parent.radius
            width: parent.width - x * 2
            height: 2
            color: Appearance.text
        }
        FocusRing {
            objectName: "card-focus-ring"
            controlRadius: parent.radius
            visible: root.visualFocus || root.cursor
        }
        Row {
            objectName: "card-tab-drop-indicator"
            visible: root.tabDropTarget
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 3
            height: 3
            spacing: 2
            Rectangle {
                width: Math.max(4, (parent.width - parent.spacing) / 2)
                height: parent.height
                radius: 1
                color: Spectrum.target
            }
            Rectangle {
                width: Math.max(4, (parent.width - parent.spacing) / 2)
                height: parent.height
                radius: 1
                color: Appearance.accent
            }
        }
    }
    contentItem: Item {
        clip: true
        Item {
            id: iconSlot
            x: 0
            y: root.compactOverlay ? Math.max(0, labels.y + (labels.height - height) / 2) : (root.horizontal ? (parent.height - height) / 2 : Math.max(0, (parent.height - labels.height - height - 9) / 2))
            width: root.compactOverlay || root.horizontal ? 19 : 24
            height: width
            ThemeIcon {
                id: icon
                objectName: "window-map-card-icon"
                anchors.fill: parent
                source: root.appIcon
                fallback: "application-x-executable"
                color: root.hue
                visible: valid
            }
            ShellIcon {
                anchors.fill: parent
                visible: !icon.valid
                source: "application-x-executable"
                color: root.hue
            }
        }
        Column {
            id: labels
            x: root.compactOverlay || root.horizontal ? iconSlot.width + 8 : 0
            y: root.compactOverlay ? Math.max(0, parent.height - height) : (root.horizontal ? (parent.height - height) / 2 : iconSlot.y + iconSlot.height + 9)
            width: Math.max(0, parent.width - x)
            spacing: root.compactOverlay || root.horizontal ? 1 : 7
            Text {
                width: parent.width
                text: root.appName
                textFormat: Text.PlainText
                font.family: Tokens.font_family_ui
                font.pixelSize: 11
                font.weight: Design.Metrics.weightBody
                color: Appearance.text
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                text: root.windowInfo.title || (root.windowInfo.occupied === false ? qsTr("Place selected window") : root.windowInfo.minimized ? qsTr("Minimized") : qsTr("Untitled window"))
                textFormat: Text.PlainText
                font.family: Tokens.font_family_ui
                font.pixelSize: 9
                font.weight: Design.Metrics.weightBody
                color: Appearance.muted
                elide: Text.ElideRight
                maximumLineCount: root.row || root.compactOverlay ? 1 : 2
                wrapMode: root.row || root.compactOverlay ? Text.NoWrap : Text.WrapAnywhere
            }
        }
        Text {
            // No weight: a symbol has none.
            visible: root.row && !!(root.windowInfo.urgent || root.windowInfo.offscreen)
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: root.windowInfo.urgent ? "●" : "↗"
            color: root.hue
            font.pixelSize: 10
        }
    }
    function cancelDrag() {
        if (drag._dragging) {
            drag._dragging = false;
            root.dragCanceled();
        }
    }
    DragHandler {
        id: drag
        enabled: root.draggable && root.visible
        acceptedModifiers: _dragging ? Qt.KeyboardModifierMask : root.dragAcceptedModifiers
        target: null
        property point lastPosition: Qt.point(0, 0)
        property bool _dragging: false
        property bool _shiftHeld: false
        readonly property bool _requiresShift: root.dragAcceptedModifiers !== Qt.KeyboardModifierMask && (root.dragAcceptedModifiers & Qt.ShiftModifier) !== 0
        onCentroidChanged: {
            if (!active)
                return;
            lastPosition = centroid.position;
            _shiftHeld = Boolean(centroid.modifiers & Qt.ShiftModifier);
            if (_dragging && _requiresShift && !_shiftHeld) {
                _dragging = false;
                root.dragCanceled();
                return;
            }
            if (_dragging)
                root.dragMoved(lastPosition.x, lastPosition.y);
        }
        onActiveChanged: {
            if (active) {
                _dragging = true;
                lastPosition = centroid.position;
                _shiftHeld = Boolean(centroid.modifiers & Qt.ShiftModifier);
                root.dragStarted(lastPosition.x, lastPosition.y);
            } else if (_dragging) {
                _dragging = false;
                const shiftOk = !_requiresShift || _shiftHeld;
                if (enabled && root.enabled && root.visible && shiftOk)
                    root.dragFinished(lastPosition.x, lastPosition.y);
                else
                    root.dragCanceled();
            }
        }
        onCanceled: {
            if (_dragging) {
                _dragging = false;
                root.dragCanceled();
            }
        }
    }
    Component.onDestruction: {
        if (drag._dragging) {
            drag._dragging = false;
            root.dragCanceled();
        }
    }
}
