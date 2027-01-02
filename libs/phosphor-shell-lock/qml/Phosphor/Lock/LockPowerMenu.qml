// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Layouts
import Phosphor.Design as Design

Item {
    id: root
    property var session: null
    // The part of the host that ends the session. It asks the apps first, so that they can save. Each monitor has a
    // menu, and all of them share the host, so each call names its menu:
    //   request(id, menu)  with "reboot", "poweroff", "suspend" or "hibernate"
    //   goOn(menu)         past the apps
    //   cancel(menu)       also while the apps save
    // `asker` is the menu whose action something holds, or null. `onlyApps` tells that no program blocks it, and
    // `count` is the number of the apps. failed(menu, id, reason) tells that the action did not start. ended(menu)
    // tells that a restart or a shutdown waits no more: the last holder let go, or another menu asked.
    // Without a host, the menu asks `session` itself.
    property var ending: null
    property bool open: false
    property string pending: ""
    // The ID that this menu asked the host for.
    property string asked: ""
    property string failure: ""
    readonly property bool holding: !!ending && ending.asker === root
    // The message takes the place of the menu. It has no names, because anybody can read the lock screen.
    readonly property bool hasMessage: holding || failure !== ""
    readonly property var actions: [
        {
            id: "suspend",
            label: qsTr("Sleep"),
            icon: "sleep",
            capability: "canSuspend"
        },
        {
            id: "hibernate",
            label: qsTr("Hibernate"),
            icon: "hibernate",
            capability: "canHibernate"
        },
        {
            id: "reboot",
            label: qsTr("Restart"),
            icon: "restart",
            capability: "canReboot"
        },
        {
            id: "powerOff",
            label: qsTr("Shut down"),
            icon: "power",
            capability: "canPowerOff"
        }
    ]
    // Only Yes (1) is usable here. Challenge (4) needs a polkit surface outside
    // ext-session-lock, which cannot be displayed above the locked session.
    // Blocked (5) shows when the host can tell it. systemd 256 and 257 answer
    // Challenge for a block.
    function available(action) {
        if (!session)
            return false;
        const answer = session[action.capability];
        if (answer === 1 || !ending)
            return answer === 1;
        const isSleep = action.id === "suspend" || action.id === "hibernate";
        return answer === 5 || (answer === 4 && (isSleep ? session.sleepBlocked : session.shutdownBlocked) === true);
    }
    function close() {
        const wasAsked = asked !== "";
        reset();
        if (wasAsked && ending)
            ending.cancel(root);
    }
    function reset() {
        asked = "";
        failure = "";
        open = false;
        pending = "";
        closed();
    }
    function goOn() {
        if (!holding || !ending.onlyApps)
            return;
        // The message goes, and the menu waits again. The host can answer inside goOn().
        cancel.forceActiveFocus();
        ending.goOn(root);
    }
    onHoldingChanged: if (holding)
        message.forceActiveFocus()
    Connections {
        target: root.ending
        ignoreUnknownSignals: true
        function onEnded(menu) {
            if (menu === root)
                root.reset();
        }
        function onFailed(menu, id, reason) {
            if (menu !== root || id !== root.asked)
                return;
            root.failure = reason;
            root.open = true;
            message.forceActiveFocus();
        }
    }
    function invoke(action, confirmed) {
        if (!available(action))
            return;
        // Sleep and hibernate keep the work of the user. The other two stop it.
        if ((action.id === "reboot" || action.id === "powerOff") && !confirmed) {
            pending = action.id;
            cancel.forceActiveFocus();
            return;
        }
        if (!ending) {
            session[action.id]();
            close();
            return;
        }
        asked = action.id.toLowerCase();
        failure = "";
        // A sleep needs no answer. When it does not start, the menu opens again with the reason.
        if (pending === "") {
            open = false;
            closed();
        } else {
            // The button that had the keyboard is off now.
            cancel.forceActiveFocus();
        }
        ending.request(asked, root);
    }
    signal closed
    implicitWidth: trigger.implicitWidth
    implicitHeight: trigger.implicitHeight
    onEnabledChanged: if (!enabled)
        close()
    // Return takes the button that has the keyboard, as in the message. Without this, it goes to the password.
    function take(event) {
        const item = Window.activeFocusItem;
        event.accepted = typeof item?.click === "function";
        if (event.accepted)
            item.click();
    }
    Keys.onReturnPressed: event => take(event)
    Keys.onEnterPressed: event => take(event)
    Design.IconButton {
        id: trigger
        objectName: "lockPowerButton"
        iconName: "power"
        iconSize: Design.Metrics.iconSize
        text: qsTr("Power")
        onClicked: {
            if (root.open) {
                root.close();
            } else {
                if (root.session)
                    root.session.refreshCapabilities();
                // The menu does not learn that a sleep is over.
                root.asked = "";
                root.failure = "";
                root.open = true;
            }
        }
    }
    component Line: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Design.Theme.muted
        font.family: Design.Metrics.fontUi
        font.pixelSize: Design.Metrics.textBody
        font.weight: Design.Metrics.weightBody
    }
    Design.Surface {
        anchors.right: parent.right
        anchors.bottom: parent.top
        anchors.bottomMargin: Design.Metrics.space8
        visible: root.open && !root.hasMessage
        width: root.pending ? 254 : 210
        height: body.implicitHeight + 2 * Design.Metrics.pad
        ColumnLayout {
            id: body
            width: parent.width
            spacing: root.pending ? Design.Metrics.gap : 0
            Line {
                visible: root.pending !== ""
                text: root.pending === "reboot" ? qsTr("Restart your computer?") : qsTr("Shut down your computer?")
                color: Design.Theme.text
                font.weight: Design.Metrics.weightStrong
            }
            Repeater {
                id: rows
                model: root.actions
                // A hidden row keeps the keyboard. The next action takes it, or the button when none is left.
                function passFocus(from: int): void {
                    const reason = rows.itemAt(from).children[0].visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason;
                    const items = root.actions.map((_, i) => rows.itemAt(i));
                    const next = items.slice(from + 1).concat(items.slice(0, from).reverse()).find(item => item.visible);
                    (next?.children[0] ?? trigger).forceActiveFocus(reason);
                }
                Design.ListRow {
                    required property var modelData
                    required property int index
                    objectName: "lockAction-" + modelData.id
                    Layout.fillWidth: true
                    visible: !root.pending && root.available(modelData)
                    text: modelData.label
                    icon: modelData.icon
                    onVisibleChanged: if (!visible && children[0].activeFocus && root.open && !root.pending && !root.hasMessage)
                        rows.passFocus(index)
                    onClicked: root.invoke(modelData, false)
                }
            }
            Line {
                visible: !root.pending && !root.actions.some(a => root.available(a))
                text: qsTr("No power actions are available while locked.")
            }
            Line {
                visible: root.pending !== ""
                text: qsTr("Unsaved work may be lost.")
            }
            RowLayout {
                visible: root.pending !== ""
                Layout.fillWidth: true
                spacing: Design.Metrics.space6
                Item {
                    Layout.fillWidth: true
                }
                Design.PushButton {
                    id: cancel
                    objectName: "lockPowerCancel"
                    flat: true
                    text: qsTr("Cancel")
                    font.pixelSize: Design.Metrics.textBody
                    onClicked: root.close()
                }
                Design.PushButton {
                    objectName: "lockPowerConfirm"
                    // The apps have their time to save now.
                    enabled: root.asked === ""
                    highlighted: true
                    font.pixelSize: Design.Metrics.textBody
                    text: root.pending === "reboot" ? qsTr("Restart") : qsTr("Shut down")
                    onClicked: {
                        const action = root.actions.find(a => a.id === root.pending);
                        if (action)
                            root.invoke(action, true);
                    }
                }
            }
        }
    }
    // The same message as in the menu of the unlocked session. Return and Escape cancel.
    Design.DialogCard {
        id: message
        objectName: "lockPowerMessage"
        anchors.right: parent.right
        anchors.bottom: parent.top
        anchors.bottomMargin: Design.Metrics.space8
        visible: root.open && root.hasMessage
        width: 300
        color: Design.Theme.shellSurface
        defaultAnswer: "reject"
        title: {
            if (root.failure !== "") {
                switch (root.asked) {
                case "reboot":
                    return qsTr("Could not restart");
                case "poweroff":
                    return qsTr("Could not shut down");
                case "suspend":
                    return qsTr("Could not sleep");
                }
                return qsTr("Could not hibernate");
            }
            if (root.ending?.onlyApps)
                return root.ending.count > 1 ? qsTr("%n apps have unsaved work", "", root.ending.count) : qsTr("An app has unsaved work");
            return root.asked === "reboot" ? qsTr("A program is blocking the restart") : qsTr("A program is blocking the shutdown");
        }
        text: root.failure
        // Past a program, the system needs a password, and its question cannot show here.
        acceptText: root.failure !== "" || !root.ending?.onlyApps ? "" : root.asked === "reboot" ? qsTr("Restart anyway") : qsTr("Shut down anyway")
        rejectText: root.failure !== "" ? qsTr("Close") : qsTr("Cancel")
        // The button with the keyboard can go when a program starts to block. The card then shows the ring of the button.
        onAcceptTextChanged: if (visible && acceptText === "")
            forceActiveFocus(Window.activeFocusItem?.visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason)
        // The other keys would go to the password below the message.
        Keys.onPressed: event => event.accepted = event.key !== Qt.Key_Tab && event.key !== Qt.Key_Backtab
        onAccepted: root.goOn()
        onRejected: root.close()
        Accessible.description: (text ? text.replace(/[.!?…]?$/, end => end || ".") + " " : "") + (root.failure !== "" ? qsTr("Press Return to close.") : qsTr("Press Return to cancel."))
    }
}
