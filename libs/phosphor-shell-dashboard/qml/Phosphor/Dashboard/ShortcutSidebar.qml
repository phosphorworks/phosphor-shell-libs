// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Style as Style
import Phosphor.Widgets

Item {
    id: root
    objectName: "shortcutSidebar"
    property string scope: "tiling"
    property string currentMode: "tiling"
    property bool horizontal: false
    property bool assignedOnly: false
    signal chosen(string scope)
    signal assignedOnlyToggled(bool only)
    implicitWidth: navigation.implicitWidth
    implicitHeight: horizontal ? Math.max(navigation.implicitHeight, assigned.implicitHeight) : navigation.implicitHeight + Design.Metrics.space12 + assigned.implicitHeight
    readonly property var defaultSections: [
        {
            id: "tiling",
            label: qsTr("Tiling"),
            icon: "tiling"
        },
        {
            id: "scrolling",
            label: qsTr("Scrolling"),
            icon: "scrolling"
        },
        {
            id: "snapping",
            label: qsTr("Snapping"),
            icon: "zones"
        },
        {
            id: "general",
            label: qsTr("General"),
            icon: "tune"
        },
        {
            id: "shell",
            label: qsTr("Shell"),
            icon: "bar"
        }
    ]
    property var sections: defaultSections
    readonly property var _sections: root.sections ?? []
    property string _focusedSectionId: ""
    property int _focusReason: Qt.OtherFocusReason

    function _restoreNavFocus(): void {
        if (!navScope.activeFocus)
            return;
        const findById = id => {
            if (!id)
                return null;
            for (let i = 0; i < items.count; ++i) {
                const item = items.itemAt(i);
                if (item && item.modelData?.id === id)
                    return item;
            }
            return null;
        };
        const target = findById(_focusedSectionId) ?? findById(root.scope) ?? (items.count > 0 ? items.itemAt(0) : null) ?? assigned;
        if (target)
            target.forceActiveFocus(_focusReason);
    }

    on_SectionsChanged: {
        if (navScope.activeFocus)
            Qt.callLater(_restoreNavFocus);
    }

    FocusScope {
        id: navScope
        activeFocusOnTab: false
        anchors.fill: parent
        Flickable {
            id: navViewport
            // The room around the modes shows the focus ring, which is outside its button.
            readonly property real edge: Design.Metrics.focusOffset
            objectName: "shortcutNavigation"
            x: -edge
            y: -edge
            width: 2 * edge + (root.horizontal ? Math.max(0, assigned.x - Design.Metrics.space8) : root.width)
            height: 2 * edge + (root.horizontal ? root.height : Math.max(0, assigned.y - Design.Metrics.space12))
            contentWidth: root.horizontal ? navigation.implicitWidth + 2 * edge : width
            contentHeight: navigation.implicitHeight + 2 * edge
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            GridLayout {
                id: navigation
                x: navViewport.edge
                y: navViewport.edge
                columns: root.horizontal ? Math.max(1, root._sections.length) : 1
                width: root.horizontal ? implicitWidth : navViewport.width - 2 * navViewport.edge
                rowSpacing: 0
                columnSpacing: Design.Metrics.space4
                Repeater {
                    id: items
                    model: root._sections
                    delegate: Basic.AbstractButton {
                        id: button
                        required property var modelData
                        required property int index
                        objectName: "shortcutScope:" + modelData.id
                        Layout.fillWidth: !root.horizontal
                        Layout.preferredWidth: root.horizontal ? contentItem.implicitWidth + leftPadding + rightPadding : -1
                        Layout.minimumHeight: Design.Metrics.navRowHeight
                        leftPadding: Design.Metrics.padRow
                        rightPadding: Design.Metrics.space8
                        topPadding: Design.Metrics.space4
                        bottomPadding: Design.Metrics.space4
                        // The ring is over the modes beside it.
                        z: activeFocus ? 1 : 0
                        checkable: true
                        autoExclusive: true
                        checked: root.scope === modelData.id
                        Accessible.name: modelData.label
                        Accessible.description: modelData.id !== "general" && modelData.id !== "shell" && modelData.id === root.currentMode ? qsTr("Current workspace mode") : ""
                        onClicked: root.chosen(modelData.id)
                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                event.accepted = true;
                                if (!event.isAutoRepeat)
                                    button.click();
                                return;
                            }
                            if (items.count === 0)
                                return;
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
                            const nextItem = items.itemAt(target);
                            if (nextItem)
                                nextItem.forceActiveFocus(Qt.TabFocusReason);
                        }
                        onActiveFocusChanged: if (activeFocus) {
                            root._focusedSectionId = String(modelData?.id ?? "");
                            root._focusReason = visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason;
                            const point = mapToItem(navigation, 0, 0);
                            if (root.horizontal)
                                navViewport.contentX = Math.max(0, Math.min(point.x, navViewport.contentWidth - navViewport.width));
                            else if (point.y < navViewport.contentY || point.y + height + 2 * navViewport.edge > navViewport.contentY + navViewport.height)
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
                            Design.Icon {
                                objectName: "icon"
                                name: {
                                    const iconName = String(button.modelData?.icon ?? "");
                                    return Design.Icons.has(iconName) ? iconName : "grid";
                                }
                                size: Design.Metrics.iconSmall
                                color: button.checked ? Design.Theme.accent : Design.Theme.muted
                            }
                            ShortcutText {
                                Layout.fillWidth: !root.horizontal
                                text: button.modelData.label
                                muted: !button.checked && !button.hovered
                                size: Design.Metrics.textBody
                                font.weight: Design.Metrics.weightStrong
                            }
                        }
                    }
                }
            }
        }
    }
    Style.CheckBox {
        id: assigned
        objectName: "shortcutAssignedOnly"
        x: root.horizontal ? root.width - width : 0
        y: root.horizontal ? (root.height - height) / 2 : root.height - height
        width: root.horizontal ? implicitWidth : Math.min(implicitWidth, root.width)
        text: qsTr("Assigned only")
        checked: root.assignedOnly
        onToggled: root.assignedOnlyToggled(checked)
        leftPadding: Design.Metrics.padRow
        rightPadding: Design.Metrics.space8
        // The room around the box makes the target as high as a mode. Below the modes, the box is at the lower
        // edge, as in the design.
        readonly property real room: Math.max(0, Design.Metrics.navRowHeight - implicitIndicatorHeight)
        topPadding: root.horizontal ? room / 2 : room
        bottomPadding: root.horizontal ? room / 2 : 0
        font.pixelSize: Design.Metrics.textBody
    }
}
