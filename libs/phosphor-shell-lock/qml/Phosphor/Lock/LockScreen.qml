// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import Phosphor.Design as Design
import Phosphor.Theme

FocusScope {
    id: root
    property var controller: null
    property Component decoration: null
    property var battery: null
    property var keyboard: null
    property var session: null
    // See LockPowerMenu.ending.
    property var ending: null
    property var player: null
    property string userName: ""
    property int notificationCount: 0
    property date now: new Date()
    readonly property bool centered: Appearance.lockLayout === "centered" || width < 1100
    readonly property bool showMedia: Appearance.lockMedia && player !== null
    readonly property bool showNotifications: Appearance.lockNotifications && notificationCount > 0
    readonly property int edgeInset: width < 600 ? 20 : Design.Metrics.pageMargin
    readonly property string clockText: Qt.formatTime(now, "HH:mm")
    focus: true
    clip: true
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Locked")
    Timer {
        interval: 1000
        repeat: true
        running: root.visible
        onTriggered: root.now = new Date()
    }
    function focusPassword() {
        card.focusPassword();
    }
    function revealFocusedControl() {
        if (!Window.window)
            return;
        const item = Window.window.activeFocusItem;
        let ancestor = item;
        while (ancestor && ancestor !== viewport.contentItem)
            ancestor = ancestor.parent;
        if (!ancestor)
            return;
        const point = item.mapToItem(viewport.contentItem, 0, 0);
        if (point.y < viewport.contentY)
            viewport.contentY = Math.max(0, point.y - 8);
        else if (point.y + item.height > viewport.contentY + viewport.height)
            viewport.contentY = Math.min(viewport.contentHeight - viewport.height, point.y + item.height - viewport.height + 8);
    }
    Connections {
        target: root.Window.window
        function onActiveFocusItemChanged() {
            root.revealFocusedControl();
        }
    }
    Component.onCompleted: focusPassword()
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape && power.open) {
            power.close();
            event.accepted = true;
        } else if (root.controller && root.controller.handleKey(event)) {
            event.accepted = true;
            root.focusPassword();
        }
    }
    Connections {
        target: root.controller
        function onFailed() {
            root.focusPassword();
        }
    }
    LockBackdrop {
        anchors.fill: parent
    }
    Item {
        id: content
        anchors.fill: parent
        opacity: root.controller && root.controller.dismissing ? 0 : 1
        Behavior on opacity {
            NumberAnimation {
                duration: root.controller ? root.controller.dismissDuration : 0
                easing: Motion.dismiss
            }
        }
        // Short outputs scroll the clock and the field, and the row at the
        // bottom stays.
        Flickable {
            id: viewport
            width: parent.width
            height: Math.max(1, parent.height - status.height - 2 * root.edgeInset)
            clip: true
            contentWidth: width
            contentHeight: Math.max(height, account.y + account.height + 4)
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                policy: viewport.contentHeight > viewport.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            }
            LockClock {
                id: clock
                objectName: "lockClock"
                now: root.now
                centered: root.centered
                timeSize: root.height < 420 ? Math.round(56 * Design.Metrics.textScale) : Design.Metrics.textDisplay
                width: root.centered ? Math.min(600, root.width - 2 * root.edgeInset) : Math.min(600, root.width * 0.42)
                x: root.centered ? (root.width - width) / 2 : root.width * 0.12
                y: Math.max(Design.Metrics.space24, root.centered ? root.height / 2 - height - Design.Metrics.space16 : (root.height - height) / 2)
            }
            Column {
                id: account
                width: card.width
                x: root.centered ? (root.width - width) / 2 : root.width * 0.88 - width
                y: root.centered ? clock.y + clock.height + 2 * Design.Metrics.space16 : Math.max(Design.Metrics.space24, (root.height - card.height) / 2)
                spacing: Design.Metrics.gapLoose
                LockCard {
                    id: card
                    objectName: "lockCard"
                    controller: root.controller
                    decoration: root.decoration
                    keyboard: root.keyboard
                    userName: root.userName
                    width: Math.min(implicitWidth, root.width - root.edgeInset * 2)
                    height: implicitHeight
                }
                Loader {
                    active: root.showMedia
                    visible: active
                    width: parent.width
                    sourceComponent: LockMedia {
                        objectName: "lockMedia"
                        player: root.player
                    }
                }
            }
        }
        // The number only: the text of a notification does not show here.
        Row {
            objectName: "lockNotificationCount"
            anchors.left: parent.left
            anchors.leftMargin: root.edgeInset
            anchors.verticalCenter: status.verticalCenter
            visible: root.showNotifications
            spacing: Design.Metrics.space8
            Accessible.role: Accessible.StaticText
            Accessible.name: root.notificationCount === 1 ? qsTr("1 notification") : qsTr("%1 notifications").arg(root.notificationCount)
            Design.Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "bell"
                color: Design.Theme.muted
            }
            Design.Badge {
                anchors.verticalCenter: parent.verticalCenter
                count: root.notificationCount
            }
        }
        MouseArea {
            anchors.fill: parent
            visible: power.open
            onClicked: power.close()
        }
        Row {
            id: status
            anchors.right: parent.right
            anchors.rightMargin: root.edgeInset
            anchors.bottom: parent.bottom
            anchors.bottomMargin: root.edgeInset
            spacing: root.width < 600 ? Design.Metrics.space12 : Design.Metrics.gapSection
            // The active layout, read only: Wayland has no standard request
            // to switch it.
            Row {
                anchors.verticalCenter: parent.verticalCenter
                visible: !!root.keyboard && root.keyboard.layoutName !== ""
                spacing: Design.Metrics.space8
                Design.Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "keyboard"
                    color: Design.Theme.muted
                }
                LockValue {
                    objectName: "lockKeyboard"
                    text: root.keyboard ? root.keyboard.layoutCode || root.keyboard.layoutName : ""
                    Accessible.name: qsTr("Keyboard layout") + ": " + (root.keyboard?.layoutName ?? "")
                }
            }
            Row {
                id: charge
                objectName: "lockBattery"
                readonly property var device: root.battery ? root.battery.displayDevice : null
                readonly property int level: visible ? Math.round(device.percentage) : 0
                // A battery that is almost empty is an error state.
                readonly property bool low: visible && level < 15
                anchors.verticalCenter: parent.verticalCenter
                visible: !!device && device.isPresent && Number.isFinite(device.percentage)
                spacing: Design.Metrics.space8
                Design.Icon {
                    objectName: "lockBatteryIcon"
                    anchors.verticalCenter: parent.verticalCenter
                    name: "battery"
                    color: charge.low ? Design.Theme.danger : Design.Theme.muted
                }
                LockValue {
                    text: charge.level + "%"
                    Accessible.name: qsTr("Battery") + ": " + text
                }
            }
            LockPowerMenu {
                id: power
                objectName: "lockPower"
                anchors.verticalCenter: parent.verticalCenter
                session: root.session
                ending: root.ending
                enabled: !root.controller || (!root.controller.authenticating && !root.controller.dismissing)
                onClosed: root.focusPassword()
            }
        }
    }
    component LockValue: Text {
        anchors.verticalCenter: parent.verticalCenter
        color: Design.Theme.muted
        font.family: Design.Metrics.fontMono
        font.pixelSize: Design.Metrics.textLabel
        font.weight: Design.Metrics.weightBody
    }
}
