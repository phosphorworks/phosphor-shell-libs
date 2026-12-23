// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick

// A form that opens in a row of a list. The list makes its rows again when the
// service reports a change, and the form keeps its text and its focus: it is
// not a child of the row, and the row only shows it. A row calls place() when
// it is the row of the form, and leave() when it is not or goes away. The
// `next` item of leave() gets the focus that the form had.
//
// This item is the hidden home of the form while no row shows it. The form
// moves between its home and a row, and its own `visible` does not change:
// Qt does not draw an item that becomes visible and gets a new parent in the
// same frame.
Item {
    id: root

    default property alias content: form.data

    // The item of the form that has the focus. It gets the focus back in the
    // next row. Qt gives the focus to a parent of the form when a row goes
    // away, and that does not count as a move of the focus.
    property Item _focused: null

    visible: false

    function _isIn(item: Item, ancestor: Item): bool {
        for (let node = item; node; node = node.parent) {
            if (node === ancestor)
                return true;
        }
        return false;
    }

    function place(slot: Item): void {
        if (form.parent === slot)
            return;
        form.parent = slot;
        // A new row is not in the window yet.
        if (root._focused)
            Qt.callLater(root._restore);
    }

    function leave(slot: Item, next: Item): void {
        if (form.parent === slot) {
            const focused = root._focused !== null;
            form.parent = root;
            if (focused && next)
                next.forceActiveFocus(Qt.TabFocusReason);
            // A list that makes its rows again shows the form in the next row
            // at once. If no row does, the form is closed.
            Qt.callLater(root._forget);
        }
    }

    function _restore(): void {
        if (form.visible && root._focused)
            root._focused.forceActiveFocus();
    }

    function _forget(): void {
        if (form.parent === root)
            root._focused = null;
    }

    FocusScope {
        id: form

        width: parent ? parent.width : 0
        implicitHeight: childrenRect.height
    }

    Connections {
        target: root.Window.window

        function onActiveFocusItemChanged(): void {
            const item = root.Window.window?.activeFocusItem ?? null;
            // Between two rows the focus moves with no user.
            if (!item || !form.visible)
                return;
            if (root._isIn(item, form))
                root._focused = item;
            else if (!root._isIn(form, item))
                root._focused = null;
        }
    }
}
