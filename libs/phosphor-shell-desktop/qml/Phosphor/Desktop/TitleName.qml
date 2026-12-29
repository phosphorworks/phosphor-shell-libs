// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design

// A name from a file for the title of a dialog. `elidedText` is as wide as about two lines, because a longer name must
// not push away what is below it.
TextMetrics {
    font.family: Metrics.fontUi
    font.pixelSize: Metrics.textHeading
    font.weight: Metrics.weightStrong
    elide: Qt.ElideRight
    elideWidth: 600
}
