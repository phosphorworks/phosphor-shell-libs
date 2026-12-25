// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The context menu of a window of the stage: open it, move it to a workspace, and place it in a zone.
Design.ContextMenu {
    id: root

    // The window of the menu. It is empty while no window has the menu.
    property string windowId: ""
    // The workspaces and the zones of the entries, as the owner names them. An entry has only a position in them.
    property string madeFor: ""

    signal openRequested(string windowId)
    signal moveRequested(string windowId, int index)
    signal placeRequested(string windowId, string zoneId)

    // `workspaces` holds the names of the workspaces, and `zones` the zones that can take the window.
    function openFor(window: var, title: string, at: point, workspaces: var, current: int, zones: var) {
        const entries = [
            {
                "section": true,
                "label": title
            },
            {
                "id": "open",
                "label": qsTr("Open"),
                "icon": "window",
                "shortcut": "Enter"
            }
        ];
        if (workspaces.length > 1)
            entries.push({
                "id": "workspaces",
                "label": qsTr("Move to workspace"),
                "submenu": workspaces.map((name, index) => ({
                            "id": "workspace:" + index,
                            "label": name,
                            "enabled": index !== current
                        }))
            });
        if (zones.length > 0)
            entries.push({
                "id": "zones",
                "label": qsTr("Place in zone"),
                "submenu": zones.map(zone => ({
                            "id": "zone:" + zone.id,
                            "label": qsTr("Zone %1").arg(zone.zoneNumber),
                            "enabled": zone.windowId !== window.windowId
                        }))
            });
        windowId = String(window.windowId);
        accessibleName = title;
        open(at.x, at.y, entries);
    }

    onTriggered: id => {
        if (id === "open")
            openRequested(windowId);
        else if (id.startsWith("workspace:"))
            moveRequested(windowId, Number(id.slice(10)));
        else if (id.startsWith("zone:"))
            placeRequested(windowId, id.slice(5));
    }
    onActiveFocusChanged: if (!activeFocus)
        shown = false
}
