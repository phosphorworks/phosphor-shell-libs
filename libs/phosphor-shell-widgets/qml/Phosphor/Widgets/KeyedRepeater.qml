// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import "ListRows.js" as ListRows

// Rows for a JavaScript list that a service makes again at each change. A plain Repeater then makes each row again, and
// the keyboard loses its place. Here each entry has a key, and the row of a key stays with its open parts and its focus
// when the entry changes, moves or gets a neighbor. A delegate has `required property string key`, and reads its entry
// with entryOf(key). When the row with the focus goes away, the row at its place gets the focus. A row that takes no focus
// itself has a property `control`, the item in it for the focus. When its type uses that name for something else, the
// property is `focusItem`.
Repeater {
    id: root

    property var entries: []
    // Gives the text that names an entry for as long as the user sees it as the same one.
    property var keyOf: entry => entry.id
    // Gives what the list belongs to, such as the id of a message. The list of a different one has only new rows, and none
    // of them gets the focus: the next key of the user is for the old list. A function reads the newest value.
    property var subjectOf: () => null
    // The item for the focus of a row that goes away, or null for the row at its place.
    property var successorOf: entry => null
    // The item for the focus when no row is left. Without one, the focus stays at the place of the list, so Tab goes on
    // from there.
    property Item fallback: null

    // A map and not an object: a key can come from foreign data, such as the name of a network.
    property var _entries: new Map()
    // The entries of the rows. `_entries` also has the ones that went away, because their rows can still read them until
    // the event loop deletes them.
    property var _shown: new Map()
    // The change is in the map and not of the property, so no row reads its entry again.
    property Timer _forget: Timer {
        interval: 0
        onTriggered: {
            for (const key of Array.from(root._entries.keys())) {
                if (!root._shown.has(key))
                    root._entries.delete(key);
            }
        }
    }
    property var _subject: null
    property bool _syncing: false
    property bool _changed: false
    // The row that had the focus and went away in this change.
    property var _lost: null
    // The item that has the focus of the window. It is null while the window is not active.
    readonly property Item _active: root.Window.window?.activeFocusItem ?? null
    // The last item in a row that had it, then its parents up to the row that had it with the item. While each scope
    // and the item have `focus`, the item gets the keyboard again when the window is active or a dialog closes.
    property var _kept: []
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
            const subject = root.subjectOf();
            const isOther = subject !== root._subject;
            root._subject = subject;
            for (const entry of root.entries ?? []) {
                if (!entry)
                    continue;
                let key = String(root.keyOf(entry));
                while (next.has(key))
                    key += "+";
                next.set(key, entry);
            }
            const keys = Array.from(next.keys());
            root._entries = new Map([...root._entries, ...next]);
            root._before = Array.from({
                length: rows.count
            }, (_, i) => rows.get(i).key);
            if (isOther)
                rows.clear();
            if (isOther && root._lost)
                root._lost.stays = true;
            ListRows.sync(rows, "key", keys);
            root._shown = next;
        }
        root._syncing = false;
        root._forget.restart();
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
        if (!lost || lost.stays || (lost.isActive && !root.activeFocus))
            return;
        // The first row after it that is still there, or else the one that has its place now.
        const items = Array.from({
            length: root.count
        }, (_, i) => root.itemAt(i));
        const after = lost.after.map(key => items.find(item => item.key === key)).find(item => item);
        const next = (root.visible ? root.successorOf(lost.entry) ?? after ?? items[Math.min(lost.index, items.length - 1)] : null) ?? root.fallback;
        // An item that is not enabled loses the focus, and a hidden one must take no keys. The button of a row, because a
        // form that closed can leave the scope of the row with no focus item.
        if (!next?.enabled || !next.visible)
            return;
        const target = next.focusItem ?? next.control ?? next;
        if (lost.isActive) {
            target.forceActiveFocus(lost.reason);
        } else {
            // The keyboard is at a different place, and stays there.
            target.focus = true;
            if (next instanceof FocusScope)
                next.focus = true;
            root._kept = target === next ? [next] : [target, next];
        }
    }

    // The item of the row that gets the keyboard again, but does not have it now.
    function _keptIn(row: Item): Item {
        // A row that is no scope has no focus of its own. The control of a scope keeps `focus` when the user leaves the scope.
        const isKept = root._kept[root._kept.length - 1] === row && root._kept.every((item, place) => item.focus || (place > 0 && item === row && !(row instanceof FocusScope)));
        return isKept ? root._kept[0] : null;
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
    on_ActiveChanged: {
        const chain = [];
        for (let item = root._active; item; item = item.parent) {
            if (item.parent === root.parent) {
                if (Array.from({
                    length: root.count
                }, (_, i) => root.itemAt(i)).includes(item))
                    root._kept = chain.concat([item]);
                return;
            }
            if (item.activeFocus)
                chain.push(item);
        }
    }
    onItemRemoved: (_, item) => {
        const active = root._focusedIn(item);
        const focused = active ?? root._keptIn(item);
        if (!focused)
            return;
        const place = root._before.indexOf(item.key);
        root._lost = {
            index: place,
            after: root._before.slice(place + 1),
            entry: root.entryOf(item.key),
            // The user writes, and a row must take no key of the text.
            stays: focused instanceof TextInput,
            isActive: active !== null,
            // A user of the keyboard also sees where the focus is now.
            reason: focused.visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason
        };
        if (active) {
            root._hold(item);
        } else {
            root.y = item.y;
            root.focus = true;
        }
    }
}
