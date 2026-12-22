// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

// A button of the dialog. Return and Enter press it, as Space does.
Design.PushButton {
    id: root
    property bool primary: false
    highlighted: primary
    flat: !primary
    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
    Keys.onReturnPressed: event => {
        if (enabled && !event.isAutoRepeat)
            clicked();
    }
    Keys.onEnterPressed: event => {
        if (enabled && !event.isAutoRepeat)
            clicked();
    }
}
