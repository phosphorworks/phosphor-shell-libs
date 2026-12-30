// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
.pragma library

// Makes the rows of a ListModel show `wanted`, a list of objects, in its order. `role` has the object of a row. An
// object that comes, goes or gets another place leaves the other rows as they are, with their open parts and the focus.
function sync(rows, role, wanted) {
    for (let i = rows.count - 1; i >= 0; --i) {
        if (!wanted.includes(rows.get(i)[role]))
            rows.remove(i);
    }
    wanted.forEach((entry, index) => {
        let from = index;
        while (from < rows.count && rows.get(from)[role] !== entry)
            ++from;
        if (from === rows.count)
            rows.insert(index, { [role]: entry });
        else if (from !== index)
            rows.move(from, index, 1);
    });
}
