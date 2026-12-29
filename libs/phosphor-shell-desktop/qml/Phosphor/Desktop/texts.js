// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The texts of the dialogs from plain values.
.pragma library

// Letters that go from right to left. A name that has them keeps its direction, and the sentence around it does not turn.
const _rightToLeft = /[\u0590-\u08FF\uFB1D-\uFDFF\uFE70-\uFEFC]|[\uD802\uD803\uD83A\uD83B][\uDC00-\uDFFF]/;

function _isolated(value) {
    return typeof value === "string" && !value.startsWith("\u2068") && _rightToLeft.test(value) ? `\u2068${value}\u2069` : value;
}

// Puts values into "%1" and "%2". Not arg(): a file can have the name "%2".
function fill(template, ...values) {
    return template.replace(/%([1-9])/g, (place, number) => _isolated(values[number - 1]) ?? place);
}

// The characters that look like one apostrophe, and those that look like a quote.
const _single = "(?:['`\\u00B4\\u02B9\\u02BB-\\u02BF\\u02C8\\u02CA\\u02CB\\u02F4\\u0374\\u0384\\u055A\\u055D\\u05F3\\u07F4\\u07F5\\u144A\\u16CC\\u1FBD\\u1FBF\\u1FEF\\u1FFD\\u1FFE\\u2018-\\u201B\\u2032\\u2035\\u2039\\u203A\\u275B\\u275C\\uA78B\\uA78C\\uFF07\\uFF40]|\\uD81B[\\uDF51\\uDF52])";
const _double = "(?:[\"\\u00A8\\u00AB\\u00BB\\u02BA\\u02DD\\u02EE\\u02F5\\u02F6\\u05F4\\u1426\\u1CD3\\u201C-\\u201F\\u2033\\u2034\\u2036\\u2037\\u2057\\u275D\\u275E\\u2760\\u2E42\\u3003\\u301D-\\u301F\\uFF02]|\\uD83D[\\uDE76-\\uDE78])";
const _marks = "[\\u0300-\\u036F\\u0483-\\u0489\\u0591-\\u05BD\\u0610-\\u061A\\u064B-\\u065F\\u0670\\u06D6-\\u06DC\\u06DF-\\u06E4\\u1AB0-\\u1ACE\\u1DC0-\\u1DFF\\u20D0-\\u20F0\\u302A-\\u302D\\u3099\\u309A\\uA66F-\\uA672\\uA674-\\uA67D\\uA69E\\uA69F\\uFE20-\\uFE2F]";
// Joiners, selectors, tags and other characters that do not show.
const _hidden = "(?:[\\u17B4\\u17B5\\u180B-\\u180D\\u180F\\u200B-\\u200D\\uFE00-\\uFE0F\\uFFF0-\\uFFFB]|\\uD834[\\uDD73-\\uDD7A]|\\uDB40[\\uDC00-\\uDFFF])";
const _run = new RegExp(`(?:${_single}|${_double})(?:${_single}|${_double}|${_marks}|${_hidden})*`, "g");
const _likeQuote = new RegExp(`${_double}|${_single}.*(?:${_single}|${_marks})`);
// A space, punctuation or a symbol.
const _low = "[\\s!-/:-@\\[-`{-~\\u00A1-\\u00A9\\u00AB-\\u00B4\\u00B6-\\u00B9\\u00BB-\\u00BF\\u2010-\\u2027\\u2030-\\u205E\\u3001-\\u3003\\u3008-\\u301F\\u30FB\\uFF01-\\uFF0F]";
const _marked = new RegExp(`(${_low}?)(${_hidden}*)(${_marks}+)`, "g");
// The box of a key. A mark after a box stands beside it.
const _keyBox = /^[#*]\uFE0F?\u20E3$/;
const _besideBox = new RegExp(`\u20E3(?:${_hidden}*${_marks})+`, "g");
// After one of these, a mark does not go above the letter before them.
const _apart = /[\u17B4\u17B5\u200B\u200D]/;
// More than these are never there for a script or an emoji, and a search in them takes long.
const _manyHidden = new RegExp(`(${_hidden}{8})${_hidden}+`, "g");
// The voiced marks of Japanese have two strokes. The first one after a kana belongs to it.
const _voiced = /(^|[^\u3041-\u3096\u30A1-\u30FA\uFF66-\uFF9D])[\u3099\u309B\uFF9E]+/g;
// With the blank of Braille and those of the hieroglyphs.
const _blank = "(?:[\\s\\u2800]|\\uD80D[\\uDC41\\uDC42])";
const _blanks = new RegExp(`${_blank}(?:${_blank}|${_hidden})*`, "g");

// A mark with no letter below it looks like a quote.
function _withoutLoneMarks(text) {
    return text.replace(_besideBox, "\u20E3'").replace(_marked, (all, low, hidden, marks, index) => !_keyBox.test(all) && (index === 0 || low !== "" || _apart.test(hidden)) ? low + "'" : all);
}

// A name from a file, in quotes, with not more than `most` characters. A character that looks like a quote, and two
// apostrophes, become one apostrophe, so the name does not seem to end before our quote. Many spaces become one,
// because they push our quote away. The list of such characters is never complete. The two outer characters keep the
// direction of the name inside.
function quoted(name, most = 5000) {
    const plain = _withoutLoneMarks(name.normalize("NFC").replace(_manyHidden, "$1").replace(_blanks, " ")).replace(_voiced, "$1'").replace(_run, run => _likeQuote.test(run) ? "'" : run);
    const letters = Array.from(plain);
    return `\u2068"${letters.length > most ? letters.slice(0, most).join("") + "\u2026" : plain}"\u2069`;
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
