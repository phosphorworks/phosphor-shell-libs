// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme

// Dim the desktop behind Stage while keeping the bar cutout clear.
Canvas {
    id: root
    property rect bar
    property real radius: Appearance.radius
    property color tint: Qt.alpha(Appearance.recess, 0.76)
    onBarChanged: requestPaint()
    onRadiusChanged: requestPaint()
    onTintChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onPaint: {
        const ctx = getContext("2d");
        ctx.reset();
        ctx.fillStyle = tint;
        ctx.fillRect(0, 0, width, height);
        const x = bar.x, y = bar.y, w = bar.width, h = bar.height;
        const r = Math.min(radius, w / 2, h / 2);
        if (w <= 0 || h <= 0)
            return;
        ctx.globalCompositeOperation = "destination-out";
        ctx.fillStyle = "black";
        ctx.beginPath();
        ctx.moveTo(x + r, y);
        ctx.lineTo(x + w - r, y);
        ctx.quadraticCurveTo(x + w, y, x + w, y + r);
        ctx.lineTo(x + w, y + h - r);
        ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h);
        ctx.lineTo(x + r, y + h);
        ctx.quadraticCurveTo(x, y + h, x, y + h - r);
        ctx.lineTo(x, y + r);
        ctx.quadraticCurveTo(x, y, x + r, y);
        ctx.closePath();
        ctx.fill();
    }
}
