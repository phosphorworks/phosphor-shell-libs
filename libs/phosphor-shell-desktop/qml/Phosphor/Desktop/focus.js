// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

.pragma library
.import QtQuick as Quick

// The item in `top` that has the keyboard, or that gets it when the window becomes active. Null when there is none.
function holder(top) {
    if (top.focus)
        return top;
    // Its row has the focus of the list also when the list does not have the keyboard.
    if (top instanceof Quick.ListView)
        return null;
    return _first(top, holder);
}

function named(top, name) {
    return top.objectName === name ? top : _first(top, child => named(child, name));
}

function _first(top, find) {
    for (const child of top.children) {
        const found = find(child);
        if (found !== null)
            return found;
    }
    return null;
}
