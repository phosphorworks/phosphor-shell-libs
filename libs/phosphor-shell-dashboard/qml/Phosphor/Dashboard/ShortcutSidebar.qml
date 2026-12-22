// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

Item {
    id: root
    property string scope: "tiling"
    property string currentMode: "tiling"
    property bool horizontal: false
    signal chosen(string scope)
    readonly property var sections: [
        {
            id: "tiling",
            label: qsTr("Tiling"),
            icon: "view-split-left-right"
        },
        {
            id: "scrolling",
            label: qsTr("Scrolling"),
            icon: "view-split-left-right"
        },
        {
            id: "snapping",
            label: qsTr("Snapping"),
            icon: "view-grid"
        },
        {
            id: "general",
            label: qsTr("General"),
            icon: "configure"
        },
        {
            id: "shell",
            label: qsTr("Shell"),
            icon: "input-keyboard"
        },
        {
            id: "all",
            label: qsTr("All shortcuts"),
            icon: "edit-find"
        }
    ]
    Flickable {
        id: navViewport
        x: root.horizontal ? 12 : 15
        y: root.horizontal ? 8 : 15
        width: root.width - x * 2
        height: root.horizontal ? root.height - 16 : Math.max(0, root.height - 2 * y)
        contentWidth: root.horizontal ? navigation.implicitWidth : width
        contentHeight: navigation.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        GridLayout {
            id: navigation
            columns: root.horizontal ? root.sections.length : 1
            width: root.horizontal ? implicitWidth : navViewport.width
            rowSpacing: 5
            columnSpacing: 5
            Repeater {
                id: items
                model: root.sections
                delegate: Basic.AbstractButton {
                    id: button
                    required property var modelData
                    required property int index
                    objectName: "shortcutScope:" + modelData.id
                    Layout.fillWidth: !root.horizontal
                    Layout.preferredWidth: root.horizontal ? contentItem.implicitWidth + 24 : -1
                    Layout.minimumHeight: Design.Metrics.navRowHeight
                    Layout.topMargin: !root.horizontal && index === 3 ? Design.Metrics.gapSection : 0
                    leftPadding: 12
                    rightPadding: 12
                    topPadding: Design.Metrics.space4
                    bottomPadding: Design.Metrics.space4
                    checkable: true
                    autoExclusive: true
                    checked: root.scope === modelData.id
                    Accessible.name: modelData.label
                    Accessible.description: modelData.id === root.currentMode ? qsTr("Current workspace mode") : ""
                    onClicked: root.chosen(modelData.id)
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            event.accepted = true;
                            if (!event.isAutoRepeat)
                                button.click();
                            return;
                        }
                        let target = index;
                        if (event.key === Qt.Key_Down || event.key === Qt.Key_Right)
                            target = (index + 1) % items.count;
                        else if (event.key === Qt.Key_Up || event.key === Qt.Key_Left)
                            target = (index + items.count - 1) % items.count;
                        else if (event.key === Qt.Key_Home)
                            target = 0;
                        else if (event.key === Qt.Key_End)
                            target = items.count - 1;
                        else
                            return;
                        event.accepted = true;
                        items.itemAt(target).forceActiveFocus(Qt.TabFocusReason);
                    }
                    onActiveFocusChanged: if (activeFocus) {
                        const point = mapToItem(navigation, 0, 0);
                        if (root.horizontal)
                            navViewport.contentX = Math.max(0, Math.min(point.x, navViewport.contentWidth - navViewport.width));
                        else if (point.y < navViewport.contentY || point.y + height > navViewport.contentY + navViewport.height)
                            navViewport.contentY = Math.max(0, Math.min(point.y, navViewport.contentHeight - navViewport.height));
                    }
                    background: Rectangle {
                        radius: Design.Metrics.radiusControl
                        color: button.checked ? Design.Theme.selected : button.hovered ? Design.Theme.hover : "transparent"
                        border.width: 0
                        FocusRing {
                            control: button
                            controlRadius: parent.radius
                        }
                    }
                    contentItem: RowLayout {
                        spacing: 11
                        ShellIcon {
                            Layout.preferredWidth: 17
                            Layout.preferredHeight: 17
                            source: button.modelData.icon
                            color: button.checked ? Design.Theme.accent : Design.Theme.muted
                        }
                        ShortcutText {
                            Layout.fillWidth: !root.horizontal
                            text: button.modelData.label
                            muted: !button.checked
                            size: Design.Metrics.textRow
                            font.weight: Design.Metrics.weightStrong
                        }
                        Rectangle {
                            visible: button.modelData.id === root.currentMode
                            implicitWidth: 5
                            implicitHeight: 5
                            radius: 3
                            color: Design.Theme.accent
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }
    }
}
