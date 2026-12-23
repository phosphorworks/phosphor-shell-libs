// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Widgets

Rectangle {
    id: root
    property string path: ""
    property string fit: "fill"
    // The picture to draw when there is no path.
    property Component fallback: null
    property int decodeWidth: 1440
    radius: Math.max(6, Appearance.radius * 0.7)
    color: Appearance.recess
    clip: true
    RoundClip {
        anchors.fill: parent
        radius: root.radius
        Image {
            anchors.fill: parent
            source: root.path ? "file://" + encodeURI(root.path).replace(/#/g, "%23").replace(/\?/g, "%3F") : ""
            asynchronous: true
            sourceSize.width: root.fit === "center" ? 0 : root.decodeWidth
            fillMode: root.fit === "fit" ? Image.PreserveAspectFit : root.fit === "stretch" ? Image.Stretch : root.fit === "center" ? Image.Pad : Image.PreserveAspectCrop
        }
        Loader {
            anchors.fill: parent
            active: root.path === "" && root.fallback !== null
            visible: active
            sourceComponent: root.fallback
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: "transparent"
        border.color: Appearance.outline
    }
}
