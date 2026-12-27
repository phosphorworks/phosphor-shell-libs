// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// SessionHold above the shade, on the full screen. A click on the shade is the same as Cancel.
FocusScope {
    id: root

    readonly property bool fullScreen: true
    property alias action: card.action
    property alias holders: card.holders
    // The text size of the user. 1 is 100 percent.
    property alias textScale: card.textScale

    signal accepted
    signal rejected

    implicitWidth: Screen.width
    implicitHeight: Screen.height

    Rectangle {
        anchors.fill: parent
        color: Design.Theme.shade
        Accessible.ignored: true

        MouseArea {
            objectName: "shade"
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onClicked: root.rejected()
            onWheel: wheel => wheel.accepted = true
        }
    }

    SessionHold {
        id: card

        objectName: "sessionHold"
        anchors.centerIn: parent
        width: Math.min(380, root.width - 2 * Design.Metrics.space20)
        focus: true
        onAccepted: root.accepted()
        onRejected: root.rejected()
    }

    Component.onCompleted: Qt.callLater(() => card.forceActiveFocus())
}
