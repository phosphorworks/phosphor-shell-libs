// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// A button of the dialog. Return and Enter press it, as Space does.
Design.PushButton {
    id: root
    property bool primary: false
    highlighted: primary
    flat: !primary
    font.pixelSize: Design.Metrics.textBody
    Keys.onReturnPressed: {
        if (enabled)
            clicked();
    }
    Keys.onEnterPressed: {
        if (enabled)
            clicked();
    }
}
