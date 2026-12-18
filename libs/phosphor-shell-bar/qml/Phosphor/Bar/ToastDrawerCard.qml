// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Chip-anchored arrival notification inside the bar drawer.

import QtQuick
import Phosphor.Design as Design

Item {
    id: root

    property var notification: ({})
    property bool hidePreview: false

    signal openInboxRequested
    signal dismissRequested(int notificationId)

    readonly property int _id: Number(notification?.id ?? 0)
    readonly property string _summary: String((notification?.summary || notification?.appName) ?? "")
    readonly property string _body: hidePreview ? "" : String(notification?.body ?? "")
    readonly property int _urgency: Number(notification?.urgency ?? 1)
    readonly property string _iconName: {
        if (_urgency >= 2)
            return "warning";
        const app = String(notification?.appName ?? "").toLowerCase();
        if (app.indexOf("screen") >= 0 || app.indexOf("shot") >= 0)
            return "image";
        if (app.indexOf("mail") >= 0 || app.indexOf("chat") >= 0 || app.indexOf("msg") >= 0)
            return "chat";
        return "bell";
    }
    readonly property color _tone: _urgency >= 2 ? Design.Theme.danger : Design.Theme.accent

    width: 344
    implicitWidth: 344
    implicitHeight: card.implicitHeight + Design.Metrics.space8 + Design.Metrics.space12

    Design.NotificationCard {
        id: card

        x: Design.Metrics.pad
        y: Design.Metrics.space8
        width: root.width - 2 * Design.Metrics.pad
        flat: true
        icon: root._iconName
        tone: root._tone
        title: root._summary
        body: root._body
        time: qsTr("now")
        onPressed: root.openInboxRequested()
        onDismissed: root.dismissRequested(root._id)
    }
}
