// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design
import "focus.js" as Focus

// "New", "Link to a location". Make a new dialog for each link.
//
// addRequested() gives the two texts. The dialog then waits, so a second press makes no second link. The app closes it
// when the link is there, or calls showProblem(). After folderRequested(), it sets `address` to the folder that the
// user selected, but not after an addRequested().
DesktopDialog {
    id: root

    property alias name: nameField.text
    property alias address: addressField.text

    signal addRequested(string name, string address)
    signal folderRequested

    property bool _waits: false

    // Why there is no link: "address" when the address is refused, "name" when the disk refuses the name, and "" for
    // each other cause, which FileTasks tells.
    function showProblem(problem: string): void {
        _waits = false;
        if (problem === "name")
            _refuse(nameField, qsTr("The disk does not accept the name"));
        else if (problem === "address")
            _refuse(addressField, qsTr("Type a web address or a folder"));
    }

    function _refuse(field: InputField, why: string): void {
        field.errorText = why;
        // Only when this dialog has the keyboard.
        if (Focus.holder(root) !== null)
            field.focus = true;
    }

    function _add(): void {
        if (_waits)
            return;
        nameField.errorText = "";
        addressField.errorText = "";
        const where = address.trim();
        if (where === "")
            showProblem("address");
        const text = name.trim();
        if (text === "")
            _refuse(nameField, qsTr("Type a name"));
        else if (text.includes("/"))
            _refuse(nameField, qsTr("A name cannot contain /"));
        else if (where !== "") {
            _waits = true;
            addRequested(text, where);
        }
    }

    component Entry: InputField {
        width: parent.width
        // An answer of the app is about the text that it got.
        readOnly: root._waits
        Accessible.name: placeholderText
        onTextChanged: errorText = ""
    }

    // The cause of an error shows below its field, and must not cover what comes next.
    component Room: Item {
        required property InputField field

        width: parent.width
        height: Metrics.controlHeight - Metrics.space8
        visible: field.errorText !== ""
    }

    width: 460
    title: qsTr("Link to a location")
    defaultAnswer: "accept"
    acceptText: qsTr("Add")
    acceptEnabled: !_waits
    extraText: qsTr("Select a folder")
    // The first field takes the focus of the card, so with the card as a Tab stop, Shift+Tab could not leave the field.
    activeFocusOnTab: false
    onActiveFocusChanged: if (activeFocus)
        nameField.forceActiveFocus()
    onAccepted: _add()
    onExtraClicked: if (!_waits && _isNewPress())
        folderRequested()

    Entry {
        id: nameField

        objectName: "name"
        placeholderText: qsTr("Name")
    }

    Room {
        field: nameField
    }

    Entry {
        id: addressField

        objectName: "address"
        placeholderText: qsTr("Web address or folder")
    }

    Room {
        field: addressField
    }
}
