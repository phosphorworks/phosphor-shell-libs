// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design

// Text of an Appearance page: a name, a value or a message. The smallest size is the caption.
Text {
    property int size: Design.Metrics.textBody
    property bool muted: false
    property bool strong: false
    color: muted ? Design.Theme.muted : Design.Theme.text
    font.family: Tokens.font_family_ui
    font.pixelSize: Math.max(Design.Metrics.textCaption, Math.round(size * Appearance.textScale))
    font.weight: strong ? Design.Metrics.weightStrong : Design.Metrics.weightBody
    textFormat: Text.PlainText
    wrapMode: Text.WordWrap
}
