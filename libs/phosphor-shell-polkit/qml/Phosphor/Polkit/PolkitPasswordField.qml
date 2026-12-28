// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Templates as T
import Phosphor.Design as Design

Item {
    id: root
    property alias text: field.text
    property alias field: field
    property alias revealButton: reveal
    property Item nextFocusItem: null
    property Item previousFocusItem: null
    property string label: qsTr("Password")
    // The text of the empty field. It names the account.
    property string placeholder: label
    property bool capsLock: false
    property bool echo: false
    property bool invalid: false
    property bool revealed: false
    readonly property color edgeColor: invalid ? Design.Theme.danger : Design.Theme.focus
    signal accepted
    signal edited
    implicitHeight: Math.max(Design.Metrics.fieldHeight, field.implicitHeight + 6)
    opacity: Design.Theme.disabledOpacity(root)
    function clear(): void {
        // Undo would bring the password back after clear() of Qt. Only a new text ends the history. clear() must come
        // first, because Qt sends the text that a new one replaces to the accessibility bus, in plain text.
        field.clear();
        field.text = " ";
        field.text = "";
        revealed = false;
    }
    onEchoChanged: clear()
    onEnabledChanged: if (!enabled)
        clear()
    Rectangle {
        objectName: "polkitFieldGround"
        anchors.fill: parent
        radius: Design.Metrics.radiusControl + 2
        color: field.enabled && field.hovered ? Design.Theme.track : Design.Theme.field
        border.width: field.activeFocus || root.invalid ? Design.Metrics.focusWidth : 0
        border.color: root.edgeColor
        Behavior on color {
            Design.Tint {}
        }
    }
    TextField {
        id: field
        objectName: "polkitField"
        anchors.fill: parent
        anchors.margins: 3
        rightPadding: marks.implicitWidth + Design.Metrics.space10
        leftPadding: Design.Metrics.space12 - 3
        topPadding: 5
        bottomPadding: 5
        color: Design.Theme.text
        selectionColor: Design.Theme.tint(Design.Theme.accent, 0.45)
        selectedTextColor: Design.Theme.text
        font.family: Design.Metrics.fontUi
        font.pixelSize: Design.Metrics.textRow
        font.weight: Design.Metrics.weightBody
        echoMode: root.echo || root.revealed ? TextInput.Normal : TextInput.Password
        passwordCharacter: "•"
        passwordMaskDelay: 0
        inputMethodHints: root.echo ? Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText : Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        selectByMouse: true
        clip: true
        background: null
        Accessible.name: root.label
        // Revealing a password is visual only; assistive APIs still mark it as secret.
        Accessible.passwordEdit: !root.echo
        KeyNavigation.tab: reveal.visible ? reveal : root.nextFocusItem
        KeyNavigation.backtab: root.previousFocusItem
        onAccepted: root.accepted()
        onTextEdited: root.edited()
        // The menu of the design, not the one of the Basic style.
        T.ContextMenu.menu: null
        T.ContextMenu.onRequested: position => fieldMenu.open(position)
        Design.FieldMenu {
            id: fieldMenu
            editor: field
        }
        Text {
            objectName: "polkitFieldLabel"
            anchors.left: parent.left
            anchors.leftMargin: field.leftPadding
            anchors.right: parent.right
            anchors.rightMargin: field.rightPadding
            anchors.verticalCenter: parent.verticalCenter
            visible: field.text.length === 0
            text: root.placeholder
            textFormat: Text.PlainText
            color: Design.Theme.muted
            font: field.font
            elide: Text.ElideRight
            Accessible.ignored: true
        }
    }
    Row {
        id: marks
        anchors.right: parent.right
        anchors.rightMargin: Design.Metrics.space6
        anchors.verticalCenter: parent.verticalCenter
        spacing: Design.Metrics.space4
        // Caps Lock changes what the user types, so the field shows it.
        Design.Icon {
            objectName: "polkitCaps"
            anchors.verticalCenter: parent.verticalCenter
            visible: root.capsLock
            name: "capsLock"
            color: Design.Theme.warning
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Caps Lock is on")
        }
        Design.IconButton {
            id: reveal
            objectName: "polkitReveal"
            visible: !root.echo
            iconName: root.revealed ? "eyeOff" : "eye"
            text: root.revealed ? qsTr("Hide password") : qsTr("Show password")
            checkable: true
            checked: root.revealed
            KeyNavigation.tab: root.nextFocusItem
            KeyNavigation.backtab: field
            onClicked: root.revealed = !root.revealed
        }
    }
}
