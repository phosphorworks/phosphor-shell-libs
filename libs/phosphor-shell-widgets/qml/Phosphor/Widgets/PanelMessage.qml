// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// A message about the whole page. No text shows nothing. A new text is
// announced to a screen reader.
Design.InlineMessage {
    width: parent ? parent.width : implicitWidth
    visible: text !== ""
    font.pixelSize: Design.Metrics.textBody
    onTextChanged: if (text)
        Accessible.announce(text, Accessible.Polite)
}
