// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Compact bar chip reflecting live compositor layout mode, tags and group counts.
// Stays hidden (zero width) when no live compositor IPC controller is connected.

import QtQuick
import Phosphor.Design as Design

Item {
    id: root

    // Injected by the shell host (or context property). Duck-typed so this
    // library remains independent of any specific compositor or app.
    property QtObject liveController: typeof CompositorLive !== "undefined" ? CompositorLive : null
    property bool narrow: false

    signal activated

    readonly property bool _active: liveController !== null && liveController.connected === true
    readonly property string _mode: _active ? String(liveController.activeLayoutMode || "") : ""
    readonly property var _tags: _active && liveController.activeTags ? liveController.activeTags : []
    readonly property int _tabGroups: _active ? Number(liveController.tabGroupCount || 0) : 0
    readonly property int _portals: _active ? Number(liveController.portalCount || 0) : 0
    readonly property string _modeIcon: {
        const m = _mode.toLowerCase();
        if (m.indexOf("scroll") >= 0)
            return "scrolling";
        if (m.indexOf("zone") >= 0)
            return "zones";
        if (m.indexOf("float") >= 0)
            return "float";
        return "tiling";
    }
    readonly property string _label: {
        if (narrow)
            return "";
        const parts = [];
        if (_mode !== "")
            parts.push(_mode);
        if (_tags.length > 0)
            parts.push("#" + _tags.join(","));
        if (_tabGroups > 0)
            parts.push("T" + _tabGroups);
        if (_portals > 0)
            parts.push("P" + _portals);
        return parts.join(" · ");
    }

    visible: _active
    implicitWidth: _active ? chip.implicitWidth : 0
    implicitHeight: _active ? chip.implicitHeight : 0

    Design.BarChip {
        id: chip

        anchors.centerIn: parent
        visible: root._active
        text: qsTr("Compositor layout")
        icons: [root._modeIcon]
        label: root._label
        onClicked: root.activated()
    }
}
