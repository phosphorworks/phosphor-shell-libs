// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// What opens below a row: a column in line with the text of the row. It has
// no height while it is hidden. Put one in a row.
Column {
    property bool shown: true

    x: Design.Metrics.padRow
    width: parent ? Math.max(0, parent.width - 2 * Design.Metrics.padRow) : 0
    height: shown ? implicitHeight : 0
    bottomPadding: Design.Metrics.space8
    visible: shown
    spacing: Design.Metrics.space8
}
