// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design

// The pages in the sidebar of Appearance. The current page has a line at its left. The up and down
// keys move between the pages.
FocusScope {
    id: root
    // Each page is { id, text, icon }.
    property var model: []
    property string current: ""
    property bool compact: false
    signal picked(string id)
    implicitHeight: column.implicitHeight

    function step(from: int, by: int): void {
        const row = rows.itemAt(from + by);
        if (row)
            row.forceActiveFocus(Qt.TabFocusReason);
    }

    Column {
        id: column
        width: parent.width
        spacing: Design.Metrics.space6
        Repeater {
            id: rows
            model: root.model
            T.AbstractButton {
                id: row
                Keys.forwardTo: Design.HeldKeys
                required property var modelData
                required property int index
                readonly property bool isCurrent: modelData.id === root.current
                objectName: "nav-" + modelData.id
                width: column.width
                height: Design.Metrics.navRowHeight + Design.Metrics.space6
                // The scope gives its focus to the current page.
                focus: isCurrent
                hoverEnabled: true
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.text
                Accessible.selected: isCurrent
                Keys.onUpPressed: root.step(index, -1)
                Keys.onDownPressed: root.step(index, 1)
                onClicked: root.picked(modelData.id)
                LookTip {
                    visible: root.compact && (parent?.hovered ?? false)
                    text: modelData.text
                }
                background: Rectangle {
                    radius: Design.Metrics.radiusControl
                    color: row.isCurrent ? Design.Theme.selected : row.enabled && row.hovered ? Design.Theme.hover : "transparent"
                    Behavior on color {
                        Design.Tint {}
                    }
                    Rectangle {
                        visible: row.isCurrent
                        anchors.verticalCenter: parent.verticalCenter
                        width: Design.Metrics.markerWidth
                        height: parent.height - 2 * Design.Metrics.space6
                        radius: width / 2
                        color: Design.Theme.accent
                    }
                    Design.FocusRing {
                        target: row
                        around: parent.radius
                    }
                }
                contentItem: Item {
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        x: root.compact ? (parent.width - width) / 2 : Design.Metrics.space12
                        spacing: Design.Metrics.space10
                        Design.Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: row.modelData.icon
                            size: Design.Metrics.iconSize
                            color: row.isCurrent ? Design.Theme.accent : Design.Theme.muted
                        }
                        LookText {
                            visible: !root.compact
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.modelData.text
                            strong: row.isCurrent
                            muted: !row.isCurrent
                            wrapMode: Text.NoWrap
                        }
                    }
                }
            }
        }
    }
}
