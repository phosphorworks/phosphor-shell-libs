// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The active tags, the tab groups and the portals of the live compositor. The
// layout mode is in the tooltip only, because the layout chip shows it as a
// picture. Hidden (zero width) with nothing to show.

import QtQuick
import Phosphor.Design as Design

Item {
    id: root

    // Injected by the shell host (or context property). Duck-typed so this
    // library remains independent of any specific compositor or app.
    property QtObject liveController: typeof CompositorLive !== "undefined" ? CompositorLive : null
    property string screenName: ""
    property bool narrow: false

    signal activated

    readonly property bool _active: liveController !== null && liveController.connected === true
    readonly property string modeName: facts.rows[facts.current]?.mode || facts.modeName(_active ? String(liveController.activeLayoutMode || "") : "")
    readonly property var _tags: _active && liveController.activeTags ? Array.from(liveController.activeTags) : []
    readonly property int _tabGroups: _active ? Number(liveController.tabGroupCount || 0) : 0
    readonly property int _portals: _active ? Number(liveController.portalCount || 0) : 0
    readonly property bool _shown: _tags.length > 0 || _tabGroups > 0 || _portals > 0
    // The parts for the tooltip and a screen reader.
    readonly property string details: {
        const parts = [modeName, _tags.join(", ")];
        if (_tabGroups > 0)
            parts.push(qsTr("%n tab group(s)", "", _tabGroups));
        if (_portals > 0)
            parts.push(qsTr("%n portal(s)", "", _portals));
        return parts.filter(part => part !== "").join(", ");
    }

    visible: _shown
    implicitWidth: _shown ? chip.implicitWidth : 0
    implicitHeight: _shown ? chip.implicitHeight : 0

    WorkspaceFacts {
        id: facts

        live: root.liveController
        screenName: root.screenName
    }

    Design.BarChip {
        id: chip

        objectName: "compositorChip"
        anchors.centerIn: parent
        // The tags have an edge of their own, so the chip adds no space around them.
        implicitWidth: indicators.implicitWidth
        text: qsTr("Compositor layout")
        // Not in `text`: a tag with an ampersand would become a shortcut.
        Accessible.name: root.details === "" ? qsTr("Compositor layout") : qsTr("Compositor layout, %1").arg(root.details)
        onClicked: root.activated()

        Row {
            id: indicators

            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            spacing: Design.Metrics.space4

            // With little room, one chip has the number of the tags.
            Repeater {
                model: root.narrow && root._tags.length > 1 ? [String(root._tags.length)] : root._tags.map(tag => tag.startsWith("#") ? tag : "#" + tag)

                Design.Chip {
                    required property string modelData

                    objectName: "compositorTag"
                    iconName: "tag"
                    text: modelData
                    tone: "accent"
                    Accessible.ignored: true
                }
            }
            Design.Chip {
                objectName: "compositorTabGroups"
                visible: root._tabGroups > 0
                iconName: "tabs"
                text: String(root._tabGroups)
                Accessible.ignored: true
            }
            Design.Chip {
                objectName: "compositorPortals"
                visible: root._portals > 0
                iconName: "pin"
                text: String(root._portals)
                tone: "accent"
                Accessible.ignored: true
            }
        }

        BarTip {
            parent: chip
            shown: chip.hovered
            text: root.details
        }
    }
}
