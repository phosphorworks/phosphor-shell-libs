// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// One region of the bar: a Slot and a More chip. Widgets that do not fit in `maximumWidth` go
// behind the chip, one whole widget at a time, so the bar never cuts a widget.
Item {
    id: root

    property alias groups: slot.groups
    property alias registry: slot.registry
    property alias screenWidth: slot.screenWidth
    property alias screenName: slot.screenName
    property alias narrow: slot.narrow
    property alias raised: slot.raised
    readonly property int mountedCount: slot.mountedCount
    readonly property Item hoveredCell: slot.hoveredCell
    property real maximumWidth: 10000
    // The end that gives up its widgets first. The region at the right keeps
    // its last widgets (status and power), the others keep their first ones.
    property bool collapseFromStart: false
    // The widgets that go behind the chip after all the others, in this order.
    property var keepIds: []
    // The widgets that go away first when the region has no room for all of the others. They only
    // tell what the screen shows too, so the menu does not have them, and they need no chip.
    property var dropIds: []
    // The width with each widget and nothing cut, and the width with only the widgets of `keepIds`
    // and the chip. They do not depend on `maximumWidth`.
    readonly property real neededWidth: root._measureSlotWidth({}, true)
    readonly property real keptWidth: {
        const all = root._measureSlotWidth({}, false);
        const others = {};
        for (const id of root._allIds())
            others[id] = !root.keepIds.includes(id);
        return Math.min(all, root._measureSlotWidth(others, false) + root._chipRoom);
    }
    property bool overflowOpen: false
    readonly property Item moreChip: overflowChip
    readonly property var hiddenIds: root._computeHiddenIds()
    // The hidden widgets that the menu of the chip shows. A spacer has nothing to show.
    readonly property var menuIds: root.hiddenIds.filter(id => id !== "spacer" && !root.dropIds.includes(id))
    readonly property bool overflowing: root.menuIds.length > 0
    readonly property real _chipRoom: Math.max(36, overflowChip.implicitWidth) + slot.itemSpacing

    // The width of the widgets that show, with nothing cut.
    readonly property real _shownNeed: {
        const hiddenSet = {};
        for (const id of root.hiddenIds)
            hiddenSet[id] = true;
        return root._measureSlotWidth(hiddenSet, true);
    }

    signal overflowRequested

    function cellFor(id): Item {
        return slot.cellFor(id);
    }

    function _measureSlotWidth(hiddenSet, needed: bool): real {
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
                const w = needed ? slot.neededWidth(id) : slot.narrowestWidth(id);
                if (w > 0) {
                    if (visibleInGroup > 0)
                        groupWidth += slot.itemSpacing;
                    groupWidth += w;
                    ++visibleInGroup;
                }
            }
            if (visibleInGroup > 0) {
                if (populatedGroups > 0)
                    total += slot.groupSpacing;
                if (g > 0)
                    total += 1 + slot.groupSpacing;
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
        void slot.mountedCount;
        const ids = root._allIds();
        if (ids.length === 0)
            return [];
        const hiddenSet = {};
        if (root._measureSlotWidth(hiddenSet, true) > root.maximumWidth) {
            for (const id of root.dropIds)
                hiddenSet[id] = true;
        }
        if (root._measureSlotWidth(hiddenSet, false) <= root.maximumWidth)
            return ids.filter(id => hiddenSet[id]);
        const budget = Math.max(0, root.maximumWidth - root._chipRoom);
        const ends = root.collapseFromStart ? ids : ids.slice().reverse();
        const order = ends.filter(id => !root.keepIds.includes(id)).concat(root.keepIds.filter(id => ids.includes(id)));
        for (let i = 0; i < order.length && root._measureSlotWidth(hiddenSet, false) > budget; ++i) {
            if (!hiddenSet[order[i]] && slot.narrowestWidth(order[i]) > 0)
                hiddenSet[order[i]] = true;
        }
        // In the order of the bar.
        return ids.filter(id => hiddenSet[id]);
    }

    implicitWidth: Math.max(0, Math.min(slot.implicitWidth + (root.overflowing ? slot.itemSpacing + overflowChip.implicitWidth : 0), root.maximumWidth))
    implicitHeight: Math.max(slot.implicitHeight, Design.Metrics.barHeight - Design.Metrics.space12)

    Slot {
        id: slot

        anchors.verticalCenter: parent.verticalCenter
        maximumWidth: Math.max(0, root.maximumWidth - (root.overflowing ? root._chipRoom : 0))
        hiddenIds: root.hiddenIds
        needsFit: root._shownNeed <= maximumWidth
    }

    Design.BarChip {
        id: overflowChip

        objectName: "barOverflowChip"
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        visible: root.overflowing
        text: qsTr("More widgets")
        icons: ["more"]
        active: root.overflowOpen
        onClicked: root.overflowRequested()
    }
}
