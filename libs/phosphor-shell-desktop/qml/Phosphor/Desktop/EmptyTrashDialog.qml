// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import "texts.js" as Texts

// The question before the trash gets empty. `list` has the `id` and the `count` of the list that the app got, so the
// app deletes what the dialog counted, and nothing that came later. It can have the `size` in bytes, which shows only
// when `isSizeKnown` is true. Do not give the size of only a part of the items.
DesktopDialog {
    id: root

    property var list: null
    signal emptyRequested(real listId)

    readonly property real _size: list?.isSizeKnown === true ? list.size : -1
    readonly property string _items: Texts.items(list?.count ?? 0)

    title: qsTr("Empty the trash?")
    text: _size < 0 ? Texts.fill(qsTr("This deletes %1. You cannot undo this."), _items) : Texts.fill(qsTr("This deletes %1 (%2). You cannot undo this."), _items, Texts.size(_size))
    acceptText: qsTr("Empty the trash")
    onAccepted: if (_isCalm && list)
        emptyRequested(list.id)
    onListChanged: _ask()
}
