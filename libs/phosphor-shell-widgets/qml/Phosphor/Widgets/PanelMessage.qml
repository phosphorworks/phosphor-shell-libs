// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

// A message about the whole page. No text shows nothing. A new text is
// announced to a screen reader.
Design.InlineMessage {
    width: parent ? parent.width : implicitWidth
    visible: text !== ""
    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
    onTextChanged: if (text)
        Accessible.announce(text, Accessible.Polite)
}
