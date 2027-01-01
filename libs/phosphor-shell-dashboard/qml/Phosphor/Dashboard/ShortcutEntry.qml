// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

Column {
    id: root
    required property var entry
    property color accent: Design.Theme.accent
    property bool expanded: false
    property bool familyHeader: false
    signal expansionToggled
    width: 400
    spacing: 3
    objectName: "shortcutEntry:" + entry.id
    Basic.AbstractButton {
        id: summary
        Keys.forwardTo: Design.HeldKeys
        objectName: "shortcutSummary:" + root.entry.id
        width: root.width
        implicitHeight: Math.max(Design.Metrics.rowHeight, line.implicitHeight + Design.Metrics.space16)
        padding: 0
        // The hover fill and the focus ring are inside the lines, and a little wider than the text.
        topInset: Design.Metrics.space6
        bottomInset: Design.Metrics.space6
        leftInset: -Design.Metrics.space8
        rightInset: -Design.Metrics.space8
        Accessible.name: root.entry.label
        Accessible.description: (root.entry.bindings || []).map(parts => parts.join("+")).join(qsTr(" or ")) || (root.familyHeader ? qsTr("Expand to see bindings") : root.entry.external ? qsTr("Set in compositor") : qsTr("Unassigned"))
        Accessible.role: Accessible.Button
        checkable: true
        checked: root.expanded
        onClicked: root.expansionToggled()
        background: Rectangle {
            radius: Design.Metrics.radiusControl
            color: summary.hovered || root.expanded && !root.familyHeader ? Design.Theme.hover : "transparent"
            FocusRing {
                control: summary
                controlRadius: parent.radius
            }
        }
        contentItem: RowLayout {
            id: line
            spacing: Design.Metrics.space10
            ShortcutText {
                Layout.fillWidth: true
                text: root.entry.label
                size: Design.Metrics.textBody
                font.weight: Design.Metrics.weightBody
            }
            // The row is quiet until the pointer or the keyboard is on it.
            Design.Icon {
                objectName: "shortcutChevron"
                visible: root.familyHeader
                opacity: root.expanded || summary.hovered || summary.visualFocus ? 1 : 0
                name: root.expanded ? "chevronDown" : "chevronRight"
                size: Design.Metrics.iconSmall
                color: Design.Theme.muted
            }
            ShortcutKeys {
                id: keys
                objectName: "shortcutBindings:" + root.entry.id
                readonly property var parts: root.entry.keyParts || []
                bindings: parts.length ? [parts] : (root.entry.bindings || [])
                visible: bindings.length > 0
                Layout.preferredWidth: visible ? Math.min(naturalWidth, root.width * .62) : 0
                Layout.preferredHeight: implicitHeight
                keyColor: Design.Theme.text
            }
            ShortcutText {
                visible: !keys.visible
                Layout.maximumWidth: root.width * .4
                horizontalAlignment: Text.AlignRight
                muted: true
                size: Design.Metrics.textLabel
                text: root.familyHeader ? ((root.entry.children || []).some(row => row.assigned) ? qsTr("%n bindings", "", root.entry.children.length) : qsTr("Unassigned")) : root.entry.external ? qsTr("Set in compositor") : qsTr("Unassigned")
            }
        }
    }
    Loader {
        objectName: "shortcutDetails:" + root.entry.id
        width: root.width
        active: root.expanded && !root.familyHeader
        visible: active
        sourceComponent: Rectangle {
            implicitHeight: detail.implicitHeight + 20
            radius: Design.Metrics.radiusInner
            color: Design.Theme.hover
            Column {
                id: detail
                x: 11
                y: 10
                width: parent.width - 22
                spacing: 7
                ShortcutText {
                    width: parent.width
                    visible: text !== ""
                    text: root.entry.description || ""
                    muted: true
                    size: Design.Metrics.textLabel
                }
                ShortcutText {
                    width: parent.width
                    text: root.entry.id
                    font.family: Design.Metrics.fontMono
                    muted: true
                    size: Design.Metrics.textCaption
                }
                ShortcutText {
                    width: parent.width
                    visible: !root.entry.assigned
                    text: root.entry.external ? qsTr("Assign this action in your compositor’s shortcut configuration.") : qsTr("Assign a shortcut in Phosphor settings.")
                    muted: true
                    size: Design.Metrics.textLabel
                }
            }
        }
    }
}
