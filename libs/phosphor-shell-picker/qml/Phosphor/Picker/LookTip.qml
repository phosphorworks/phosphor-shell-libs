// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Style as Style

// The name of the button that holds it, below the pointer.
Style.ToolTip {
    delay: 700
    visible: parent?.hovered ?? false
    text: parent?.text ?? ""
}
