// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import "ListRows.js" as ListRows

// Rows for a JavaScript list that a service makes again at each change. A plain Repeater then makes each row again, and
// the keyboard loses its place. Here each entry has a key, and the row of a key stays with its open parts and its focus
// when the entry changes, moves or gets a neighbor. A delegate has `required property string key`, and reads its entry
// with entryOf(key). When the row with the focus goes away, the row at its place gets the focus.
Repeater {
    id: root

    property var entries: []
    // Gives the text that names an entry for as long as the user sees it as the same one.
    property var keyOf: entry => entry.id
    // The item for the focus of a row that goes away, or null for the row at its place.
    property var successorOf: entry => null
    // The item for the focus when no row is left. Without one, the focus stays at the place of the list, so Tab goes on
    // from there.
    property Item fallback: null

    // A map and not an object: a key can come from foreign data, such as the name of a network.
    property var _entries: new Map()
    property bool _syncing: false
    property bool _changed: false
    // The row that had the focus and went away in this change.
    property var _lost: null
    // The keys of the rows before this change.
    property var _before: []

    function entryOf(key: string): var {
        return root._entries.get(key) ?? null;
    }

    function _sync(): void {
        root._changed = true;
        // A row that goes away can change the list.
        if (root._syncing)
            return;
        root._syncing = true;
        while (root._changed) {
            root._changed = false;
            const next = new Map();
            for (const entry of root.entries ?? []) {
                if (!entry)
                    continue;
                let key = String(root.keyOf(entry));
                while (next.has(key))
                    key += "+";
                next.set(key, entry);
            }
            const keys = Array.from(next.keys());
            // A row keeps its entry until it goes away.
            root._entries = new Map([...root._entries, ...next]);
            root._before = Array.from({
                length: rows.count
            }, (_, i) => rows.get(i).key);
            ListRows.sync(rows, "key", keys);
            root._entries = next;
        }
        root._syncing = false;
        root._passFocus();
    }

    // Takes the focus from a row whose open part closes with no word of the user, who can still write in a text field. A
    // row must not take a space or Return for a press, and this item takes no keys. Tab goes on after the list. With an
    // entry, only its row gives the focus.
    function holdFocus(entry: var): void {
        for (let i = 0; i < root.count; ++i) {
            const row = root.itemAt(i);
            if (row && (!entry || row.key === String(root.keyOf(entry))) && root._focusedIn(row))
                root._hold(row);
        }
    }

    // The place of the row, so that a page does not scroll away from it.
    function _hold(row: Item): void {
        root.y = row.y;
        root.forceActiveFocus(Qt.OtherFocusReason);
    }

    // Gives the focus of a row that went away to the next one, when all new rows are there.
    function _passFocus(): void {
        const lost = root._lost;
        root._lost = null;
        // A hidden row must take no keys.
        if (!lost || lost.typing || !root.activeFocus || !root.visible)
            return;
        // The first row after it that is still there, or else the one that has its place now.
        const items = Array.from({
            length: root.count
        }, (_, i) => root.itemAt(i));
        const after = lost.after.map(key => items.find(item => item.key === key)).find(item => item);
        const next = root.successorOf(lost.entry) ?? after ?? items[Math.min(lost.index, items.length - 1)] ?? root.fallback;
        // An item that is not enabled loses the focus. The button of a row, because a form that closed can leave the scope
        // of the row with no focus item.
        if (next?.enabled)
            (next.control ?? next).forceActiveFocus(Qt.OtherFocusReason);
    }

    function _focusedIn(row: Item): Item {
        const focused = row.Window.window?.activeFocusItem ?? null;
        for (let item = focused; item; item = item.parent) {
            if (item === row)
                return focused;
        }
        return null;
    }

    model: ListModel {
        id: rows
    }
    // Without this, Tab goes to the start of the window from here.
    activeFocusOnTab: activeFocus
    onEntriesChanged: root._sync()
    onItemRemoved: (_, item) => {
        const focused = root._focusedIn(item);
        if (!focused)
            return;
        const place = root._before.indexOf(item.key);
        root._lost = {
            index: place,
            after: root._before.slice(place + 1),
            entry: root.entryOf(item.key),
            typing: focused instanceof TextInput
        };
        root._hold(item);
    }
}
