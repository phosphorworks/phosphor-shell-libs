// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

Item {
    id: root

    property bool expanded: false
    readonly property QtObject _notifications: typeof NotificationRegistry !== "undefined" ? NotificationRegistry : null
    readonly property int unreadCount: _notifications ? Number(_notifications.unreadCount || 0) : 0
    readonly property bool quiet: _notifications ? _notifications.doNotDisturb === true : false

    signal activated

    implicitWidth: chip.implicitWidth
    implicitHeight: chip.implicitHeight

    Design.BarChip {
        id: chip

        anchors.centerIn: parent
        text: root.quiet ? qsTr("Notifications, Do Not Disturb") : (root.unreadCount > 0 ? qsTr("Notifications, %1 unread").arg(root.unreadCount) : qsTr("Notifications"))
        icons: [root.quiet ? "bellOff" : "bell"]
        alert: root.unreadCount > 0 && !root.quiet
        active: root.expanded
        onClicked: root.activated()
    }
}
