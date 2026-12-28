// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
.pragma library

// The entries of the open text menu of the design below `overlay`, by their text. The menu of the Basic style has other
// entries, with no `iconSpace`.
function entries(overlay) {
    const found = {};
    const visit = item => {
        if (item.visible && item.iconSpace !== undefined && item.text !== undefined)
            found[item.text] = item;
        for (const child of item.children)
            visit(child);
    };
    visit(overlay);
    return found;
}

// How many popups show.
function popups(overlay) {
    return Array.from(overlay.children).filter(item => item.visible).length;
}
