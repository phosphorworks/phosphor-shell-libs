// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

Column {
    id: root
    required property var group
    property color accent: Design.Theme.accent
    property var expandedRows: ({})
    signal expansionToggled(string id)
    ShortcutText {
        x: Design.Metrics.padRow
        height: Math.max(Design.Metrics.lineLabel, implicitHeight) + Design.Metrics.space8
        width: root.width - 2 * x
        text: root.group.label
        muted: true
        size: Design.Metrics.textLabel
        font.weight: Design.Metrics.weightStrong
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    Rectangle {
        width: root.width
        height: rows.height
        radius: Design.Metrics.radiusCard
        color: Design.Theme.card
        Column {
            id: rows
            x: Design.Metrics.padCard
            width: root.width - 2 * x
            Repeater {
                model: root.group.rows
                delegate: Column {
                    id: row
                    required property var modelData
                    required property int index
                    width: rows.width
                    Item {
                        width: row.width
                        height: header.height
                        ShortcutEntry {
                            id: header
                            width: row.width
                            entry: row.modelData
                            familyHeader: !!row.modelData.family
                            accent: root.accent
                            expanded: !!root.expandedRows[row.modelData.id]
                            onExpansionToggled: root.expansionToggled(row.modelData.id)
                        }
                        // The line is over the top edge of the row and takes no room from it.
                        Rectangle {
                            width: parent.width
                            height: Design.Metrics.lineWidth
                            visible: row.index > 0
                            color: Design.Theme.line
                        }
                    }
                    Loader {
                        active: header.familyHeader && header.expanded
                        visible: active
                        width: row.width - 15
                        x: 15
                        sourceComponent: Item {
                            implicitHeight: members.implicitHeight
                            Rectangle {
                                x: -10
                                width: 1
                                height: parent.height
                                color: root.accent
                            }
                            Column {
                                id: members
                                width: parent.width
                                spacing: 2
                                Repeater {
                                    model: row.modelData.children
                                    delegate: ShortcutEntry {
                                        required property var modelData
                                        width: members.width
                                        entry: modelData
                                        accent: root.accent
                                        expanded: !!root.expandedRows[modelData.id]
                                        onExpansionToggled: root.expansionToggled(modelData.id)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
