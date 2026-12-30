// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design

// One place of the window map: a window with its live picture, or an empty zone with its number.
//
// `selected` gives the window the edge of the focused window. `cursor` is the selection of the arrow
// keys, which has the color of the keyboard focus outside the window. `dropTarget` is the place that
// a drag goes to, and with `addsTab` the window becomes a tab there. `zoneShown` shows the frame and the
// number of the zone on its window, which is dim then. An `urgent` window has the red dot, and a window
// that is `away` from the screen is dim. A tile that is not `drawn` has no picture: some renderers draw
// an icon that is completely outside of the view that cuts it.
T.AbstractButton {
    id: root

    // The window, or null for an empty zone.
    property var windowInfo: null
    // The name. It is not `text`, because a button takes a "&" in its text as a key of the keyboard.
    property string label: ""
    property string number: ""
    property string iconSource: ""
    property string description: ""
    property bool urgent: false
    property bool away: false
    property bool selected: false
    property bool cursor: false
    property bool dragged: false
    property bool dropTarget: false
    property bool addsTab: false
    property bool zoneShown: false
    // The title shows when the pointer rests on the window. A drag has a card with a title of its own.
    property bool hasTip: true
    property bool livePreview: true
    property bool drawn: true
    // A click on the empty zone puts a window there.
    property bool takesWindow: false
    readonly property bool hasLiveFrame: picture.hasFrame

    // No keyboard: the navigator has it.
    focusPolicy: Qt.NoFocus
    hoverEnabled: true

    Accessible.name: label
    Accessible.description: description
    Accessible.selected: selected || cursor

    PlainToolTip {
        shown: root.hovered && root.windowInfo !== null && root.hasTip
        text: root.label
    }

    contentItem: Item {
        Rectangle {
            id: frame

            objectName: "window-map-tile-window"
            anchors.fill: parent
            visible: root.windowInfo !== null && root.drawn
            opacity: root.zoneShown ? 0.25 : root.dragged ? 0.55 : root.away ? 0.5 : 1
            scale: root.dragged ? 0.86 : 1
            radius: Design.Metrics.radiusInner
            color: Design.Theme.surface

            RoundClip {
                anchors.fill: parent
                radius: frame.radius
                active: root.hasLiveFrame

                WindowThumbnail {
                    id: picture

                    objectName: "window-map-tile-thumbnail"
                    anchors.fill: parent
                    windowId: root.windowInfo ? String(root.windowInfo.windowId ?? "") : ""
                    active: root.livePreview && root.visible && windowId !== "" && root.width >= 32 && root.height >= 24
                    visible: active
                    fillMode: WindowThumbnail.PreserveAspectCrop
                }
            }

            AppIcon {
                objectName: "window-map-tile-icon"
                anchors.centerIn: parent
                width: Math.min(Design.Metrics.iconLarge * 1.5, Math.min(parent.width, parent.height) * 0.4)
                height: width
                // The text "Add as tab" has this place.
                visible: !root.hasLiveFrame && !tab.visible && parent.width >= Design.Metrics.iconSmall && parent.height >= Design.Metrics.iconSmall
                source: root.iconSource
            }

            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                color: "transparent"
                border.width: Design.Metrics.lineWidth
                border.color: Design.Theme.line
            }
        }

        Design.ZoneFrame {
            objectName: "window-map-tile-zone"
            anchors.fill: parent
            visible: root.windowInfo === null || root.dropTarget || root.zoneShown
            radius: Design.Metrics.radiusInner
            label: root.number
            active: root.dropTarget
            Accessible.ignored: true
        }

        HoverCover {
            objectName: "window-map-tile-hover"
            // The picture of a window can have the color of the cover, so the cover has an edge. The edge
            // is inside the one of a selected window.
            anchors.margins: root.selected ? Design.Metrics.focusWidth : 0
            radius: Design.Metrics.radiusInner - anchors.margins
            border.width: shown ? Design.Metrics.focusWidth : 0
            border.color: Design.Theme.muted
            shown: root.enabled && root.hovered && !root.dragged && !root.dropTarget && (root.windowInfo !== null || root.takesWindow)
        }

        Design.Chip {
            id: tab

            objectName: "window-map-tile-tab"
            anchors.centerIn: parent
            visible: root.dropTarget && root.addsTab
            // A narrow column has a smaller chip.
            scale: Math.min(1, parent.width / implicitWidth)
            iconName: "tabs"
            text: qsTr("Add as tab")
            tone: "accent"
        }

        Rectangle {
            objectName: "window-map-tile-edge"
            anchors.fill: parent
            visible: root.selected
            radius: Design.Metrics.radiusInner
            color: "transparent"
            border.width: Design.Metrics.focusWidth
            border.color: Design.Theme.accent
        }

        Design.Badge {
            objectName: "window-map-tile-urgent"
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Design.Metrics.space4
            visible: root.urgent
        }
    }

    background: Rectangle {
        objectName: "window-map-tile-cursor"
        visible: root.cursor
        anchors.fill: parent
        anchors.margins: -border.width
        radius: Design.Metrics.radiusInner + border.width
        color: "transparent"
        border.width: Design.Metrics.focusWidth
        border.color: Design.Theme.focus
    }
}
