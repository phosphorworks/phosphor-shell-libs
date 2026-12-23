// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

Text {
    property real size: Design.Metrics.textBody
    property bool muted: false
    color: muted ? Design.Theme.muted : Design.Theme.text
    font.family: Design.Metrics.fontUi
    font.pixelSize: Math.round(size * Appearance.textScale)
    font.weight: Design.Metrics.weightBody
    wrapMode: Text.Wrap
    textFormat: Text.PlainText
}
