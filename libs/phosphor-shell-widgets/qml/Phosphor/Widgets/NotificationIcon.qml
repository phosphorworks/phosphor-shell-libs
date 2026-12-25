// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The icon of the sender in the tile of a notification. Every icon looks as large as the icons of
// Phosphor.Design there.
//
//   NotificationIcon { source: notification.appIcon; color: tone }
Item {
    id: root
    // An icon name of freedesktop, a file or a URL.
    property string source
    property color color: Design.Theme.accent
    // The icon of Phosphor.Design for a sender with no icon, or with one that the theme does not have.
    property string fallback: "bell"
    // The icon of Phosphor.Design that shows. It is empty while the icon of the sender shows.
    readonly property string glyph: _known || (source === "" || senderIcon.useFallbackVector ? fallback : "")
    readonly property string _known: IconNames.ofDesign(source)
    implicitWidth: Design.Metrics.iconSize
    implicitHeight: Design.Metrics.iconSize
    Design.Icon {
        anchors.centerIn: parent
        name: root.glyph
        color: root.color
    }
    ShellIcon {
        id: senderIcon
        objectName: "senderIcon"
        anchors.centerIn: parent
        // The picture of an app fills its box, and a drawing has a margin in it.
        width: drawing !== "" ? Design.Metrics.iconSize : Design.Metrics.iconSmall
        height: width
        source: root._known ? "" : root.source
        isMask: false
        color: root.color
        // Not `visible`: the icon theme can still find the icon later.
        opacity: root.glyph === "" ? 1 : 0
        fallback: "notifications"
    }
}
