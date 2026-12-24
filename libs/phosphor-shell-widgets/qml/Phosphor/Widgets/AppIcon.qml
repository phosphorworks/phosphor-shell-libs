// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The icon of an app in its own colors. `source` is a name of the icon theme, a path or the id of the
// app. An app with no icon there has the line icon of a window.
Item {
    id: root

    property string source: ""

    implicitWidth: Design.Metrics.iconSize
    implicitHeight: Design.Metrics.iconSize

    ThemeIcon {
        id: image

        objectName: "app-icon-image"
        anchors.fill: parent
        visible: status === ThemeIcon.Ready
        source: root.source
        fallback: ""
        color: Design.Theme.text
        isMask: false
        smooth: true
    }

    Design.Icon {
        anchors.centerIn: parent
        visible: !image.visible
        name: "window"
        size: Math.min(root.width, root.height)
        color: Design.Theme.muted
    }
}
