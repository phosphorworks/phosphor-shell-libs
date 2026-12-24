// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// One row of a page: Phosphor.Design's ListRow with what a screen reader and
// the arrow keys need. `description` is the text that the row does not draw,
// for example the reason why it is not enabled. `radio` is one choice of a
// group and `checkable` is a state that a click changes. A row that is not
// enabled is dim. Items in the row show below it.
FocusScope {
    id: root

    property alias icon: row.icon
    property alias iconOpacity: row.iconOpacity
    property alias text: row.text
    property alias value: row.value
    property alias secure: row.secure
    property alias selected: row.selected
    property alias busy: row.busy
    property string description: ""
    // What a screen reader says for `value`, when the row draws less of it.
    property string spokenValue: value
    property bool radio: false
    property bool checkable: false
    default property alias extra: row.extra
    signal clicked

    // The button of the row. ListRow is a column: the button, then the slot.
    readonly property Item control: row.children[0]
    readonly property bool visualFocus: control.visualFocus

    width: parent ? parent.width : implicitWidth
    implicitWidth: row.implicitWidth
    implicitHeight: row.implicitHeight
    opacity: enabled ? 1 : Design.Theme.disabled

    Design.ListRow {
        id: row

        width: root.width
        opacity: 1 // The panel row is dim as a whole, and an owner can keep it at full opacity.
        onClicked: root.clicked()
    }

    Component.onCompleted: {
        const button = root.control;
        button.focus = true;
        button.Accessible.role = Qt.binding(() => root.radio ? Accessible.RadioButton : root.checkable ? Accessible.CheckBox : Accessible.Button);
        button.Accessible.checkable = Qt.binding(() => root.radio || root.checkable);
        button.Accessible.checked = Qt.binding(() => root.selected);
        button.Accessible.description = Qt.binding(() => [root.spokenValue, root.description].filter(part => part !== "").join(", "));
    }
}
