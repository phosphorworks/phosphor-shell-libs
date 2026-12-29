// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The texts of the dialogs from plain values.
.pragma library

// Puts values into "%1" and "%2". Not arg(): a file can have the name "%2".
function fill(template, ...values) {
    return template.replace(/%([1-9])/g, (place, number) => values[number - 1] ?? place);
}

// The characters that look like one apostrophe, and those that look like a quote.
const _single = "['`\\u00B4\\u02B9\\u02BB-\\u02BF\\u02C8\\u02CA\\u02CB\\u0374\\u0384\\u055A\\u05F3\\u07F4\\u07F5\\u1FBD\\u1FBF\\u1FEF\\u1FFD\\u1FFE\\u2018-\\u201B\\u2032\\u2035\\u2039\\u203A\\u275B\\u275C\\uA78B\\uA78C\\uFF07\\uFF40]";
const _double = "(?:[\"\\u00A8\\u00AB\\u00BB\\u02BA\\u02DD\\u02EE\\u02F5\\u02F6\\u05F4\\u1CD3\\u201C-\\u201F\\u2033\\u2034\\u2036\\u2037\\u2057\\u275D\\u275E\\u2760\\u2E42\\u3003\\u301D-\\u301F\\uFF02]|\\uD83D[\\uDE76-\\uDE78])";
const _marks = "[\\u0300-\\u036F]";
// Joiners, selectors, tags and other characters that do not show.
const _hidden = "(?:[\\u17B4\\u17B5\\u180B-\\u180D\\u180F\\u200C\\u200D\\uFE00-\\uFE0F\\uFFF9-\\uFFFB]|\\uD834[\\uDD73-\\uDD7A]|\\uDB40[\\uDC00-\\uDDEF])";
const _run = new RegExp(`(?:${_single}|${_double})(?:${_single}|${_double}|${_marks}|${_hidden})*`, "g");
const _likeQuote = new RegExp(`${_double}|${_single}.*(?:${_single}|${_marks})`);
// A mark with no letter below it.
const _loneMark = new RegExp(`(^|\\s)${_hidden}*${_marks}+`, "g");

// A name from a file, in quotes. A character that looks like a quote, and two apostrophes, become one apostrophe, so
// the name does not seem to end before our quote. The two outer characters keep the direction of the name inside.
function quoted(name) {
    const plain = name.normalize("NFC").replace(_loneMark, "$1'");
    return `\u2068"${plain.replace(_run, run => _likeQuote.test(run) ? "'" : run)}"\u2069`;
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
