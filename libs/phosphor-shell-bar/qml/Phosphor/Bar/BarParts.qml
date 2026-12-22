// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// Shares the length of the bar between its three regions. The center region is in the middle of the
// bar. When the left region needs that space, the center moves to the right, and the right region
// puts more of its widgets behind its chip. The regions always keep `gap` between them.
QtObject {
    id: root

    property real width: 0
    // The left region: the width that it needs with nothing cut or hidden, and the width that it has.
    property real leftNeed: 0
    property real leftWidth: 0
    property real centerWidth: 0
    // The width of the right region with only the widgets that always stay.
    property real rightKept: 0
    readonly property real margin: Design.Metrics.space8
    readonly property real gap: Design.Metrics.space12

    // A whole pixel, so the text of the clock stays sharp.
    readonly property real _middle: Math.round((width - centerWidth) / 2)
    readonly property real leftRoom: Math.max(0, _middle - gap - margin, Math.min(leftNeed, Math.floor(width - 2 * margin - 2 * gap - centerWidth - rightKept)))
    readonly property real centerX: Math.max(_middle, Math.ceil(margin + leftWidth + gap))
    readonly property real rightRoom: Math.max(0, width - margin - centerX - centerWidth - gap)
}
