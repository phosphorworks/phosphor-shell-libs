// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

Text {
    property real size: Design.Metrics.textRow
    property bool muted: false
    property bool kicker: false
    color: muted || kicker ? Design.Theme.muted : Design.Theme.text
    font.family: kicker ? Design.Metrics.fontMono : Design.Metrics.fontUi
    font.pixelSize: Math.round(size * Appearance.textScale)
    font.weight: Design.Metrics.weightBody
    font.letterSpacing: kicker ? 1.5 : 0
    textFormat: Text.PlainText
    wrapMode: Text.Wrap
}
