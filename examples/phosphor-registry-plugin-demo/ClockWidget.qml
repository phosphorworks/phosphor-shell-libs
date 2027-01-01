// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
// Built-in bar widget: live clock. Plain QML — no C++ side beyond
// the factory that returns one of these.

import Phosphor.Theme
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    implicitWidth: label.implicitWidth + Tokens.spacing_l * 2
    implicitHeight: Tokens.spacing_xxl
    color: Theme.surface_container
    border.color: Theme.outline_variant
    border.width: 1
    radius: Tokens.radius_s

    Text {
        id: label

        property date currentTime: new Date()

        anchors.centerIn: parent
        text: currentTime.toLocaleString(Qt.locale(), "ddd MMM d  hh:mm:ss")
        color: Theme.on_surface
        font.pixelSize: Tokens.font_size_body_m
        font.family: Tokens.font_family
        font.weight: Tokens.font_weight_medium
    }

    Timer {
        interval: 1000
        repeat: true
        running: true
        onTriggered: label.currentTime = new Date()
    }
}
