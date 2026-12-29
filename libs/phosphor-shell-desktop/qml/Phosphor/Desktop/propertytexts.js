// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The rows of the properties from plain values: the name, the text, and true for a path, an address or a command.
.pragma library
.import "texts.js" as Texts

// Empty for a value that is not known, and for a file that the user can only write.
function _access(facts) {
    if (facts.canRead === false)
        return facts.canChange === true ? "" : qsTr("No access");
    if (facts.canRead !== true || typeof facts.canChange !== "boolean")
        return "";
    return facts.canChange ? qsTr("Read and change") : qsTr("Read only");
}

// A null is less than 1 and not less than 0, so a comparison alone takes it as a value.
function _isCount(value) {
    return typeof value === "number" && value >= 0;
}

function _size(facts) {
    return _isCount(facts.size) ? Texts.size(facts.size) : "";
}

function _dimensions(facts) {
    return facts.pictureWidth > 0 && facts.pictureHeight > 0 ? Texts.fill(qsTr("%1 × %2"), facts.pictureWidth, facts.pictureHeight) : "";
}

function _shown(rows) {
    return rows.filter(row => !!row[1]);
}

function oneRows(facts, kindText) {
    return _shown([
        [qsTr("Kind"), kindText],
        [qsTr("Content"), _isCount(facts.items) ? Texts.items(facts.items) : ""],
        [qsTr("Command"), facts.commandText, true],
        [qsTr("Address"), facts.url, true],
        [qsTr("Original"), facts.linkTarget, true],
        [qsTr("File"), facts.path, true],
        [qsTr("Folder"), facts.folder, true],
        [qsTr("Size"), _size(facts)],
        [qsTr("Dimensions"), _dimensions(facts)],
        [qsTr("Changed"), facts.modified > 0 ? Texts.time(facts.modified) : ""],
        [qsTr("Access"), _access(facts)]
    ]);
}

function severalRows(facts) {
    const folders = facts.folders ?? 0;
    const files = facts.files ?? 0;
    const parts = [];
    if (folders > 0)
        parts.push(folders === 1 ? qsTr("1 folder") : qsTr("%n folders", "", folders));
    if (files > 0)
        parts.push(files === 1 ? qsTr("1 file") : qsTr("%n files", "", files));
    return _shown([
        [qsTr("Content"), parts.join(", ")],
        [qsTr("Folder"), facts.folder, true],
        [qsTr("Size"), _size(facts)]
    ]);
}
