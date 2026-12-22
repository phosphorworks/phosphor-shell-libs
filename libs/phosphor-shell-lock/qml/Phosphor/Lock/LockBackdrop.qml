// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// Two lights in the accent on the ground of the desktop. The picture shows
// nothing of the session.
Rectangle {
    id: root
    color: Design.Theme.desktop
    Accessible.ignored: true
    Canvas {
        id: lights
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Connections {
            target: Design.Theme
            function onAccentChanged() {
                lights.requestPaint();
            }
        }
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            for (const light of [[0.3, 0.35, 0.75], [0.8, 0.75, 0.8]]) {
                const x = width * light[0];
                const y = height * light[1];
                const glow = ctx.createRadialGradient(x, y, 0, x, y, height * light[2]);
                glow.addColorStop(0, Qt.alpha(Design.Theme.accent, 0.2));
                glow.addColorStop(1, Qt.alpha(Design.Theme.accent, 0));
                ctx.fillStyle = glow;
                ctx.fillRect(0, 0, width, height);
            }
        }
    }
}
