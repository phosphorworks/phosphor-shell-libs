// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design as Design

// One row of the overflow menu of the bar. It tells a press of a pointer from a press of a key.
Item {
    id: root

    property alias icon: row.icon
    property alias text: row.text

    signal chosen(bool pointer)

    implicitWidth: row.implicitWidth
    implicitHeight: row.implicitHeight

    Design.ListRow {
        id: row

        width: root.width
        onClicked: root.chosen(watch.byPointer)
    }

    PointerWatch {
        id: watch
    }
}
