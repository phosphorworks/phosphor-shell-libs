// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

Item {
    id: root

    property alias groups: slot.groups
    property alias registry: slot.registry
    property alias screenWidth: slot.screenWidth
    property alias screenName: slot.screenName
    property alias narrow: slot.narrow
    readonly property int mountedCount: slot.mountedCount
    readonly property Item hoveredCell: slot.hoveredCell
    property real maximumWidth: 10000
    // When enabled, widgets that exceed maximumWidth collapse behind a single
    // overflow BarChip instead of horizontal scroll arrows.
    property bool overflowChipEnabled: false
    property bool overflowOpen: false
    readonly property Item moreChip: overflowChip
    readonly property var hiddenIds: root._computeHiddenIds()
    readonly property bool overflowing: root.overflowChipEnabled ? root.hiddenIds.length > 0 : slot.implicitWidth > root.maximumWidth
    readonly property real scrollOffset: root.overflowChipEnabled ? 0 : viewport.contentX

    signal overflowRequested

    function cellFor(id): Item {
        return slot.cellFor(id);
    }

    function _measureSlotWidth(hiddenSet): real {
        const list = root.groups || [];
        let total = 0;
        let populatedGroups = 0;
        for (let g = 0; g < list.length; ++g) {
            const entry = list[g];
            const ids = typeof entry === "string" ? [entry] : (entry && entry.length !== undefined ? entry : []);
            let groupWidth = 0;
            let visibleInGroup = 0;
            for (let i = 0; i < ids.length; ++i) {
                const id = String(ids[i]);
                if (hiddenSet[id])
                    continue;
                const w = slot.widgetImplicitWidth(id);
                if (w > 0) {
                    if (visibleInGroup > 0)
                        groupWidth += Tokens.spacing_s;
                    groupWidth += w;
                    ++visibleInGroup;
                }
            }
            if (visibleInGroup > 0) {
                if (populatedGroups > 0)
                    total += Tokens.spacing_m;
                if (g > 0)
                    total += 1 + Tokens.spacing_m;
                total += groupWidth;
                ++populatedGroups;
            }
        }
        return total;
    }

    function _allIds(): var {
        const ids = [];
        const list = root.groups || [];
        for (let g = 0; g < list.length; ++g) {
            const entry = list[g];
            if (typeof entry === "string")
                ids.push(entry);
            else if (entry && entry.length !== undefined) {
                for (let i = 0; i < entry.length; ++i)
                    ids.push(String(entry[i]));
            }
        }
        return ids;
    }

    function _computeHiddenIds(): var {
        if (!root.overflowChipEnabled)
            return [];
        void slot.mountedCount;
        const ids = root._allIds();
        if (ids.length === 0)
            return [];
        const hiddenSet = {};
        if (root._measureSlotWidth(hiddenSet) <= root.maximumWidth)
            return [];
        const chipReserve = Math.max(36, overflowChip.implicitWidth) + Tokens.spacing_s;
        const budget = Math.max(0, root.maximumWidth - chipReserve);
        // Keep trailing status/power widgets visible while collapsing leading
        // widgets (such as media, tray, stats) into the overflow chip first.
        const hidden = [];
        for (let i = 0; i < ids.length && root._measureSlotWidth(hiddenSet) > budget; ++i) {
            if (slot.widgetImplicitWidth(ids[i]) <= 0)
                continue;
            hiddenSet[ids[i]] = true;
            hidden.push(ids[i]);
        }
        return hidden;
    }

    implicitWidth: root.overflowChipEnabled ? Math.max(0, Math.min(slot.implicitWidth + (root.hiddenIds.length > 0 ? Tokens.spacing_s + overflowChip.implicitWidth : 0), root.maximumWidth)) : Math.max(0, Math.min(slot.implicitWidth, root.maximumWidth))
    implicitHeight: Math.max(slot.implicitHeight, Design.Metrics.barHeight - Design.Metrics.space12)

    Flickable {
        id: viewport

        x: !root.overflowChipEnabled && root.overflowing ? 20 : 0
        width: Math.max(0, root.width - (root.overflowChipEnabled && root.hiddenIds.length > 0 ? overflowChip.implicitWidth + Tokens.spacing_s : x * 2))
        height: root.height
        contentWidth: slot.implicitWidth
        contentHeight: height
        clip: !root.overflowChipEnabled && root.overflowing
        interactive: !root.overflowChipEnabled
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        onContentWidthChanged: contentX = Math.max(0, Math.min(contentX, Math.max(0, contentWidth - width)))
        onWidthChanged: contentX = Math.max(0, Math.min(contentX, Math.max(0, contentWidth - width)))

        Slot {
            id: slot

            maximumWidth: root.maximumWidth
            hiddenIds: root.overflowChipEnabled ? root.hiddenIds : []
            y: (viewport.height - height) / 2
        }
    }

    Design.BarChip {
        id: overflowChip

        objectName: "barOverflowChip"
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        visible: root.overflowChipEnabled && root.hiddenIds.length > 0
        text: qsTr("More widgets")
        icons: ["more"]
        active: root.overflowOpen
        onClicked: root.overflowRequested()
    }

    Repeater {
        model: !root.overflowChipEnabled && root.overflowing ? 2 : 0

        ShellButton {
            required property int index

            x: index === 0 ? 0 : root.width - width
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 28
            leftPadding: 0
            rightPadding: 0
            text: index === 0 ? "‹" : "›"
            flat: true
            enabled: index === 0 ? viewport.contentX > 0 : viewport.contentX < viewport.contentWidth - viewport.width
            Accessible.name: index === 0 ? qsTr("Previous bar widgets") : qsTr("Next bar widgets")
            onClicked: viewport.contentX = Math.max(0, Math.min(viewport.contentWidth - viewport.width, viewport.contentX + (index === 0 ? -1 : 1) * Math.max(100, viewport.width * 0.7)))
        }
    }
}
