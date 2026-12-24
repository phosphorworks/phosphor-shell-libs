// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Style as Style
import Phosphor.Theme
import Phosphor.Widgets

FocusScope {
    id: root
    property var map: null
    property var workspaces: null
    property var mapFor: null
    property bool menuFocused: false
    signal closeRequested(bool restoreFocus)
    signal overviewRequested
    implicitWidth: 700
    implicitHeight: layout.implicitHeight + (Appearance.padding + 1) * 2
    focus: true
    Component.onCompleted: {
        if (map)
            map.refreshMenu();
        navigator.forceActiveFocus();
    }
    Keys.onEscapePressed: root.closeRequested(true)
    function verbLabel(id) {
        switch (id) {
        case "editLayout":
            return qsTr("Edit layout");
        case "snapAll":
            return qsTr("Snap all windows");
        case "retile":
            return qsTr("Retile");
        case "promoteToMaster":
            return qsTr("Promote to master");
        case "toggleMaximizeColumn":
            return qsTr("Maximize column");
        default:
            return id;
        }
    }

    function modeLabel(mode) {
        switch (mode) {
        case 0:
            return qsTr("Snapping");
        case 1:
            return qsTr("Tiling");
        case 2:
            return qsTr("Scrolling");
        default:
            return qsTr("Placement off");
        }
    }

    Flickable {
        id: view
        objectName: "map-pane-view"
        anchors.fill: parent
        anchors.margins: Appearance.padding + 1
        // The clip reaches out by the room of a focus ring on each side, and
        // the content keeps its place: a ring at a side edge shows whole.
        anchors.leftMargin: Appearance.padding + 1 - Design.Metrics.focusOffset
        anchors.rightMargin: Appearance.padding + 1 - Design.Metrics.focusOffset
        anchors.bottomMargin: Appearance.padding - 2
        contentWidth: width
        contentHeight: layout.implicitHeight + 3
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        // Outside the Flickable, which would put the bar at the edge of the
        // clip. The bar stays at the edge of the content.
        ScrollBar.vertical: ScrollBar {
            objectName: "map-pane-scroll-bar"
            parent: view.parent
            anchors.top: view.top
            anchors.bottom: view.bottom
            anchors.right: view.right
            anchors.rightMargin: Design.Metrics.focusOffset
            policy: ScrollBar.AsNeeded
        }
        ColumnLayout {
            id: layout
            x: Design.Metrics.focusOffset
            width: parent.width - 2 * Design.Metrics.focusOffset
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 53
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: qsTr("WORKSPACE %1 / %2").arg(String(root.map ? root.map.currentDesktop + 1 : 1).padStart(2, "0")).arg(root.workspaces ? root.workspaces.activeName.toUpperCase() : "")
                        color: Appearance.muted
                        font.family: Tokens.font_family_ui
                        font.pixelSize: 9
                        font.weight: Design.Metrics.weightBody
                        font.letterSpacing: 1.3
                    }
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: qsTr("Your windows, within reach.")
                        color: Appearance.text
                        font.family: Tokens.font_family_ui
                        font.pixelSize: 18
                        font.weight: Font.Medium
                    }
                }
                Text {
                    visible: root.width > 620
                    text: qsTr("Placement")
                    color: Appearance.muted
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 10
                    font.weight: Design.Metrics.weightBody
                }
                Style.ComboBox {
                    id: placementBox

                    objectName: "placementBox"
                    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                    implicitWidth: Math.max(91, Math.ceil(allNames.implicitWidth) + leftPadding + rightPadding)
                    model: [qsTr("Snapping"), qsTr("Tiling"), qsTr("Scrolling")]
                    currentIndex: root.map ? root.map.mode : -1
                    displayText: currentIndex < 0 ? qsTr("Off") : currentText
                    Accessible.name: qsTr("Placement")
                    onActivated: root.map.setPlacementMode(currentIndex)

                    // The list is as wide as the box, so the box has room for the widest name. Each name is on a
                    // line of its own here.
                    Text {
                        id: allNames

                        visible: false
                        text: placementBox.model.join("\n")
                        textFormat: Text.PlainText
                        font.family: Design.Metrics.fontUi
                        font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                        font.weight: Design.Metrics.weightStrong
                    }
                }
                Design.PushButton {
                    text: qsTr("Full overview")
                    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                    icon.name: "grid"
                    Accessible.name: qsTr("Open full workspace overview")
                    onClicked: root.overviewRequested()
                }
                Item {
                    Layout.fillWidth: true
                }
                Design.IconButton {
                    iconName: root.menuFocused ? "back" : "close"
                    text: root.menuFocused ? qsTr("Back to windows") : qsTr("Close navigator")
                    onClicked: if (root.menuFocused)
                        root.menuFocused = false
                    else
                        root.closeRequested(true)
                }
            }
            WorkspaceNavigator {
                id: navigator
                objectName: "map-pane-navigator"
                Layout.fillWidth: true
                Layout.topMargin: 19
                Layout.preferredHeight: implicitHeight
                map: root.map
                visible: !root.menuFocused
                onActivated: root.closeRequested(false)
            }
            ListView {
                id: menuList
                objectName: "map-pane-menu"
                // The list reaches one ring room past its rows on each side,
                // so the clip leaves the focus ring of a row whole. The rows
                // keep their places.
                readonly property real room: Design.Metrics.focusOffset
                visible: root.menuFocused
                Layout.fillWidth: true
                Layout.leftMargin: -room
                Layout.rightMargin: -room
                Layout.topMargin: 19 - room
                Layout.preferredHeight: 222 + 2 * room
                topMargin: room
                bottomMargin: room
                clip: true
                spacing: 5
                model: root.map ? root.map.menuModel : []
                // In the content of the pane, beside the list: the list
                // would put the bar at the edge of its clip. The bar stays at
                // the edge of the rows.
                ScrollBar.vertical: ScrollBar {
                    objectName: "map-pane-menu-scroll-bar"
                    parent: layout.parent
                    x: layout.x + menuList.x + (mirrored ? menuList.room : menuList.width - width - menuList.room)
                    y: layout.y + menuList.y + menuList.room
                    height: menuList.height - 2 * menuList.room
                    visible: menuList.visible && policy !== ScrollBar.AlwaysOff
                }
                // A list places its rows at x 0: each row is a cell with the
                // room at its sides.
                delegate: Item {
                    id: menuCell
                    required property var modelData
                    width: menuList.width
                    height: menuChoice.height
                    Design.ListRow {
                        id: menuChoice
                        objectName: "map-pane-menu-choice"
                        x: menuList.room
                        width: parent.width - 2 * menuList.room
                        text: menuCell.modelData.kind === "verb" ? root.verbLabel(menuCell.modelData.id) : menuCell.modelData.name || menuCell.modelData.id
                        selected: !!menuCell.modelData.current
                        font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                        onClicked: {
                            root.map.applyMenuChoice(menuCell.modelData.kind, menuCell.modelData.id);
                            root.menuFocused = false;
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.topMargin: root.menuFocused ? 20 - menuList.room : 20
                height: 1
                color: Appearance.outline
            }
            ListView {
                id: desktopList
                objectName: "map-pane-desktops"
                // The room of a focus ring around the choices, as in the
                // menu list. The choices keep their places.
                readonly property real room: Design.Metrics.focusOffset
                Layout.fillWidth: true
                Layout.leftMargin: -room
                Layout.rightMargin: -room
                Layout.topMargin: 15 - room
                Layout.preferredHeight: 34 + 2 * room
                // The margins give the room at the ends. A horizontal list
                // places its rows at y 0, so each row is a cell with the
                // room above and below its choice.
                leftMargin: room
                rightMargin: room
                orientation: ListView.Horizontal
                clip: true
                spacing: 8
                model: root.workspaces ? root.workspaces.model : null
                delegate: Item {
                    id: desktopCell
                    required property int index
                    required property string name
                    required property string workspaceId
                    required property bool isActive
                    width: Math.max(110, (desktopList.width - 2 * desktopList.room - 8 * Math.max(0, desktopList.count - 1)) / Math.max(1, desktopList.count))
                    height: desktopList.height
                    AbstractButton {
                        id: desktopChoice
                        objectName: "desktop-choice"
                        readonly property int index: desktopCell.index
                        readonly property string name: desktopCell.name
                        readonly property bool isActive: desktopCell.isActive
                        readonly property var map: root.mapFor ? root.mapFor(index) : null
                        y: desktopList.room
                        width: parent.width
                        height: 34
                        padding: 11
                        Accessible.name: name
                        onClicked: root.workspaces.switchTo(desktopCell.workspaceId)
                        background: Rectangle {
                            radius: 8
                            color: desktopChoice.isActive ? Appearance.card : "transparent"
                            border.width: 1
                            border.color: desktopChoice.isActive ? Appearance.accent : Appearance.outline
                            FocusRing {
                                objectName: "desktop-choice-focus-ring"
                                control: desktopChoice
                                controlRadius: parent.radius
                            }
                        }
                        contentItem: RowLayout {
                            spacing: 8
                            Text {
                                text: String(desktopChoice.index + 1).padStart(2, "0")
                                font.family: Tokens.font_family_mono
                                font.pixelSize: 10
                                font.weight: Design.Metrics.weightBody
                                color: Appearance.muted
                            }
                            Text {
                                Layout.fillWidth: true
                                text: desktopChoice.name
                                font.family: Tokens.font_family_ui
                                font.pixelSize: 10
                                font.weight: Design.Metrics.weightBody
                                color: desktopChoice.isActive ? Appearance.text : Appearance.muted
                                elide: Text.ElideRight
                            }
                            Text {
                                text: desktopChoice.map ? desktopChoice.map.windows.length : ""
                                font.family: Tokens.font_family_ui
                                font.pixelSize: 10
                                font.weight: Design.Metrics.weightBody
                                color: Appearance.muted
                            }
                        }
                    }
                }
            }
            Item {
                Layout.fillWidth: true
                Layout.topMargin: 16 - desktopList.room
                Layout.preferredHeight: 14
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Keycap {
                        text: "←"
                    }
                    Keycap {
                        text: "→"
                    }
                    Text {
                        text: qsTr("Select")
                        color: Appearance.muted
                        font.family: Tokens.font_family_ui
                        font.pixelSize: 10
                        font.weight: Design.Metrics.weightBody
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Keycap {
                        text: "Enter"
                    }
                    Text {
                        text: qsTr("Focus")
                        color: Appearance.muted
                        font.family: Tokens.font_family_ui
                        font.pixelSize: 10
                        font.weight: Design.Metrics.weightBody
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Keycap {
                        text: "Esc"
                    }
                    Text {
                        text: qsTr("Close")
                        color: Appearance.muted
                        font.family: Tokens.font_family_ui
                        font.pixelSize: 10
                        font.weight: Design.Metrics.weightBody
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Text {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.width >= 620
                    text: qsTr("Click a window to focus it")
                    color: Appearance.muted
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 10
                    font.weight: Design.Metrics.weightBody
                }
            }
        }
    }
}
