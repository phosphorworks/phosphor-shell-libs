// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

Rectangle {
    property bool active: true
    visible: active
    objectName: "polkitShade"
    color: Design.Theme.shade
    Accessible.ignored: true
}
