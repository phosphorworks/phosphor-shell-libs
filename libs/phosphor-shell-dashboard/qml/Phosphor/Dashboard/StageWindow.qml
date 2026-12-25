// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Widgets

// One place of the stage: a window with its title bar and its live picture, or an empty zone.
//
// A window with no live picture shows the icon of its app. `selected` gives the window the accent edge, and
// `cursor` adds the ring of the keyboard. During a drag, `zoneShown` shows the zone of the place with its
// number, `dropTarget` is the place that the window goes to, and with `addsTab` it becomes a tab there.
T.AbstractButton {
    id: root

    // The window, or null for an empty zone.
    property var windowInfo: null
    // The name. It is not `text`, because a button takes a "&" in its text as a key of the keyboard.
    property string label: ""
    property string description: ""
    property string iconSource: ""
    // The number of the zone, or an empty text.
    property string number: ""
    // The windows of a tab group, this one too, and the function that gives the name of a window.
    property var tabs: []
    property var titleOf: window => window.title
    property bool urgent: false
    property bool selected: false
    property bool cursor: false
    property bool dragged: false
    property bool dropTarget: false
    property bool addsTab: false
    property bool zoneShown: false
    // A click on the empty zone puts a window there.
    property bool takesWindow: false
    property bool livePreview: true
    // False while the window is outside of the view. Some renderers draw an icon there.
    property bool drawn: true
    readonly property bool hasLiveFrame: picture.hasFrame

    signal tabPicked(string windowId)
    // A long press of a finger on a tab. `position` is a position in the scene.
    signal tabHeld(string windowId, point position)

    // The window of the tab at a position of the scene, or the one that shows.
    function windowAt(position: point): string {
        for (let i = 0; i < tabItems.count; ++i) {
            const tab = tabItems.itemAt(i);
            if (tabBar.visible && tab && tab.contains(tab.mapFromItem(null, position)))
                return tab.windowId;
        }
        return String(windowInfo?.windowId ?? "");
    }

    focusPolicy: Qt.NoFocus
    hoverEnabled: true

    Accessible.name: label
    Accessible.description: description
    Accessible.selected: selected

    contentItem: Item {
        Design.WindowFrame {
            id: frame

            objectName: "stage-window-frame"
            anchors.fill: parent
            visible: root.windowInfo !== null && root.drawn
            opacity: root.dragged ? 0.55 : 1
            scale: root.dragged ? 0.86 : 1
            focused: root.selected
            title: root.label
            // The stage has no request for these buttons.
            buttons: false
            art: AppIcon {
                objectName: "stage-window-title-icon"
                source: root.iconSource
            }

            Behavior on opacity {
                Design.Fade {}
            }
            Behavior on scale {
                Design.SnapSpring {
                    epsilon: 0.002
                }
            }

            Rectangle {
                id: tabBar

                objectName: "stage-window-tabs"
                visible: root.tabs.length > 0
                width: parent.width
                height: 26
                color: Design.Theme.sidebar
                clip: true

                Row {
                    x: Design.Metrics.space8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Design.Metrics.space6

                    Repeater {
                        id: tabItems

                        // A new array makes all tabs again, and a press on one then ends.
                        model: root.tabs.length

                        Design.Chip {
                            id: tab

                            required property int index
                            readonly property var window: root.tabs[index] ?? null
                            readonly property string windowId: String(window?.windowId ?? "")

                            objectName: "stage-window-tab"
                            // Each tab has its part of the bar, so a long title does not hide the other tabs.
                            width: Math.min(implicitWidth, (tabBar.width - 2 * Design.Metrics.space8 - (root.tabs.length - 1) * Design.Metrics.space6) / root.tabs.length)
                            text: window ? root.titleOf(window) : ""
                            tone: windowId === root.windowInfo?.windowId ? "accent" : "neutral"
                            hovered: tabHover.hovered && tone === "neutral"

                            Accessible.description: tabUrgent.visible ? qsTr("Needs attention") : ""

                            // At the corner, as on an app in the dock. The window in front has the dot itself.
                            Design.Badge {
                                id: tabUrgent

                                objectName: "stage-window-tab-urgent"
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: -Design.Metrics.space2
                                visible: tab.window?.urgent === true && tab.windowId !== root.windowInfo?.windowId
                            }

                            HoverHandler {
                                id: tabHover
                            }
                            TapHandler {
                                gesturePolicy: TapHandler.ReleaseWithinBounds
                                onTapped: root.tabPicked(tab.windowId)
                                onLongPressed: if (point.device.type === PointerDevice.TouchScreen)
                                    root.tabHeld(tab.windowId, point.scenePosition)
                            }
                        }
                    }
                }
            }

            WindowThumbnail {
                id: picture

                objectName: "stage-window-thumbnail"
                anchors.fill: parent
                anchors.topMargin: tabBar.visible ? tabBar.height : 0
                windowId: String(root.windowInfo?.windowId ?? "")
                active: root.livePreview && root.visible && windowId !== "" && width >= 32 && height >= 24
                visible: active
                fillMode: WindowThumbnail.PreserveAspectCrop
            }

            AppIcon {
                objectName: "stage-window-icon"
                anchors.centerIn: picture
                width: Math.min(Design.Metrics.space48, Math.min(picture.width, picture.height) * 0.4)
                height: width
                // The number of the zone and the chip of a tab target are in the same place.
                visible: root.drawn && !root.hasLiveFrame && !(root.zoneShown || root.dropTarget && (root.addsTab || root.number !== "")) && width >= Design.Metrics.iconSmall
                source: root.iconSource
            }
        }

        // The mark is on the frame below its title bar, so the two edges are one.
        Rectangle {
            objectName: "stage-tab-target"
            anchors.fill: parent
            anchors.topMargin: frame.border.width + frame.titleHeight
            visible: root.dropTarget && root.addsTab
            bottomLeftRadius: frame.radius
            bottomRightRadius: frame.radius
            color: Design.Theme.tint(Design.Theme.accent, 0.16)
            border.width: Design.Metrics.focusWidth
            border.color: Design.Theme.accent

            Design.Chip {
                anchors.centerIn: parent
                // A narrow column has a smaller chip.
                scale: Math.min(1, parent.width / implicitWidth)
                iconName: "tabs"
                text: qsTr("Add as tab")
                tone: "accent"
            }
        }

        Design.ZoneFrame {
            objectName: "stage-zone"
            anchors.fill: parent
            visible: root.windowInfo === null || root.zoneShown || root.dropTarget && !root.addsTab
            // A zone that covers a window has the corners of the window.
            radius: root.windowInfo !== null ? frame.radius : Design.Metrics.radiusControl
            label: root.number
            active: root.dropTarget
            Accessible.ignored: true
        }

        HoverCover {
            objectName: "stage-zone-hover"
            radius: Design.Metrics.radiusControl
            shown: root.enabled && root.hovered && root.windowInfo === null && root.takesWindow && !root.zoneShown
        }

        Design.Badge {
            objectName: "stage-window-urgent"
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Design.Metrics.space12
            visible: root.urgent
        }

        Design.FocusRing {
            objectName: "stage-window-cursor"
            around: frame.radius
            visible: root.cursor
        }
    }
}
