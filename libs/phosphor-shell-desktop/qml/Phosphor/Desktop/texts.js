// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The texts of the dialogs from plain values.
.pragma library

// Puts values into "%1" and "%2". Not arg(): a file can have the name "%2".
function fill(template, ...values) {
    return template.replace(/%([1-9])/g, (place, number) => values[number - 1] ?? place);
}

function items(count) {
    return count === 1 ? qsTr("1 item") : qsTr("%n items", "", count);
}

// "640 B", "2.4 MB", "48 MB". A unit has 1000 of the one before.
function size(bytes) {
    const units = [qsTr("B"), qsTr("kB"), qsTr("MB"), qsTr("GB"), qsTr("TB")];
    let value = Number(bytes);
    let unit = 0;
    while (Math.round(value) >= 1000 && unit < units.length - 1) {
        value /= 1000;
        ++unit;
    }
    const tenths = Math.round(value * 10) / 10;
    const isWhole = tenths >= 10 || Number.isInteger(tenths);
    return fill(qsTr("%1 %2"), isWhole ? String(Math.round(value)) : tenths.toLocaleString(Qt.locale(), "f", 1), units[unit]);
}

// The time of a file, which counts nanoseconds since 1970.
function time(nanoseconds) {
    return Qt.formatDateTime(new Date(Number(nanoseconds) / 1e6), "yyyy-MM-dd hh:mm");
}
