// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Style as Style

// One item of a list that the user puts in order: a handle to drag, its icon,
// its name, the choice where it shows, and two buttons for the keyboard.
// `group` is the list, so that an item stays in its own list. `prefix` and
// `label` give the controls their object names.
Item {
    id: root

    required property string key
    required property string group
    property string prefix: ""
    property string label: key
    property string title: ""
    property string description: ""
    property bool first: false
    property bool last: false
    // True for a list with a line below its last row.
    property bool closed: false
    property alias choices: policy.model
    property alias choice: policy.currentIndex
    // The choices of all rows of the list, so that their boxes have one width.
    property var listChoices: choices
    default property alias icon: iconSlot.data
    // The item for the focus when the row of the user goes away.
    readonly property Item control: policy
    // `reason` is the focus reason for the control that gets the focus after the change.
    signal chosen(int index, int reason)
    signal stepped(int direction, int reason)
    signal dropped(string key)

    // The reason too: a control that has the focus already keeps its old one, and then shows no ring after a key.
    function _give(control: Item, reason: int): void {
        control.forceActiveFocus(reason);
        control.focusReason = reason;
    }
    function focusChoice(reason: int): void {
        root._give(policy, reason);
    }
    // The button for one more step, or the other one at the end of the list.
    function focusStep(direction: int, reason: int): void {
        const next = direction < 0 ? earlier : later;
        const other = next === earlier ? later : earlier;
        root._give(next.enabled ? next : other.enabled ? other : policy, reason);
    }
    // A change of the list can also put the row at the end. Its button then loses the focus, and no other item has it.
    function _leaveStep(button: Item): void {
        if (button.focus && !button.enabled)
            focusStep(button === earlier ? -1 : 1, Qt.OtherFocusReason);
    }

    width: parent ? parent.width : 0
    implicitHeight: Math.max(Design.Metrics.rowHeight, names.implicitHeight + Design.Metrics.space12)

    Rectangle {
        objectName: root.prefix + "Line-" + root.label
        anchors.bottom: parent.bottom
        width: parent.width
        height: Design.Metrics.lineWidth
        color: Design.Theme.line
        visible: root.closed || !root.last
    }

    DropArea {
        id: drop

        anchors.fill: parent
        keys: [root.group]
        onDropped: event => {
            if (!event.source)
                return;
            const source = event.source.key;
            // The list moves its rows, so the drag must end first.
            Qt.callLater(root.dropped, source);
            event.acceptProposedAction();
        }

        Rectangle {
            anchors.fill: parent
            visible: drop.containsDrag
            radius: Design.Metrics.radiusControl
            color: Design.Theme.selected
        }
    }

    Item {
        id: handle

        width: Design.Metrics.space24
        height: parent.height

        Design.Icon {
            x: Design.Metrics.space4
            anchors.verticalCenter: parent.verticalCenter
            name: "grip"
            size: Design.Metrics.iconSmall
            color: Design.Theme.muted
        }
        MouseArea {
            id: grip

            anchors.fill: parent
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            drag.target: token
            onReleased: {
                token.Drag.drop();
                token.x = 0;
                token.y = 0;
            }
            onCanceled: {
                token.Drag.cancel();
                token.x = 0;
                token.y = 0;
            }
        }
        Item {
            id: token

            property string key: root.key

            width: handle.width
            height: handle.height
            Drag.active: grip.drag.active
            Drag.source: token
            Drag.hotSpot.x: width / 2
            Drag.hotSpot.y: height / 2
            Drag.keys: [root.group]
        }
    }

    Item {
        id: iconSlot

        anchors.left: handle.right
        anchors.leftMargin: Design.Metrics.space4
        anchors.verticalCenter: parent.verticalCenter
        width: Design.Metrics.iconSize
        height: width
    }

    Column {
        id: names

        anchors.left: iconSlot.right
        anchors.leftMargin: Design.Metrics.space10
        anchors.right: policy.left
        anchors.rightMargin: Design.Metrics.space8
        anchors.verticalCenter: parent.verticalCenter
        spacing: Design.Metrics.space2

        DetailText {
            width: parent.width
            text: root.title
            font.weight: Design.Metrics.weightStrong
            maximumLineCount: 1
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
        }
        DetailText {
            width: parent.width
            visible: text !== ""
            text: root.description
            muted: true
            size: Design.Metrics.textCaption
            maximumLineCount: 1
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
        }
    }

    Style.ComboBox {
        id: policy

        // True while a key event runs. The focus can come from a click before
        // a key makes the choice, so its reason does not tell.
        property bool byKey: false

        function mark(event): void {
            byKey = true;
            Qt.callLater(unmark);
            event.accepted = false;
        }
        function unmark(): void {
            byKey = false;
        }

        objectName: root.prefix + "Visibility-" + root.label
        anchors.right: order.left
        anchors.rightMargin: Design.Metrics.space6
        anchors.verticalCenter: parent.verticalCenter
        // The widest choice of the list shows whole.
        width: Math.max(159, Math.ceil(allChoices.implicitWidth) + leftPadding + rightPadding)
        font.pixelSize: Design.Metrics.textBody
        Accessible.name: qsTr("%1 visibility").arg(root.title)
        Keys.onPressed: event => mark(event)
        // Qt makes the choice on the release of the key.
        Keys.onReleased: event => mark(event)
        onActivated: index => root.chosen(index, byKey ? Qt.TabFocusReason : Qt.OtherFocusReason)

        Text {
            id: allChoices

            visible: false
            text: Array.from(root.listChoices ?? []).join("\n")
            textFormat: Text.PlainText
            font.family: Design.Metrics.fontUi
            font.pixelSize: Design.Metrics.textBody
            font.weight: Design.Metrics.weightStrong
        }
    }

    Row {
        id: order

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: Design.Metrics.space2

        Design.IconButton {
            id: earlier

            objectName: root.prefix + "Earlier-" + root.label
            iconName: "chevronUp"
            text: qsTr("Move %1 earlier").arg(root.title)
            enabled: !root.first
            onActiveFocusChanged: if (!activeFocus && root.first)
                Qt.callLater(root._leaveStep, earlier)
            onClicked: root.stepped(-1, watch.reason)
        }
        Design.IconButton {
            id: later

            objectName: root.prefix + "Later-" + root.label
            iconName: "chevronDown"
            text: qsTr("Move %1 later").arg(root.title)
            enabled: !root.last
            onActiveFocusChanged: if (!activeFocus && root.last)
                Qt.callLater(root._leaveStep, later)
            onClicked: root.stepped(1, watch.reason)
        }
    }

    PointerWatch {
        id: watch
    }
}
