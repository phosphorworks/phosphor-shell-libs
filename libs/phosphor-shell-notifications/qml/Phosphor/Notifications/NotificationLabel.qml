// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

Text {
    color: Design.Theme.muted
    font.family: Design.Metrics.fontUi
    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
    font.weight: Design.Metrics.weightBody
    textFormat: Text.PlainText
    elide: Text.ElideRight
}
