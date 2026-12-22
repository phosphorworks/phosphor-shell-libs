// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Window
import QtQuick.Effects
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

FocusScope {
    id: root
    property var notification: ({})
    property var backend: null
    property bool arrival: false
    property bool previews: Appearance.notificationPreviews
    property bool expanded: false
    property bool replying: false
    readonly property bool critical: Number(notification.urgency ?? 1) >= 2
    readonly property color appColor: critical ? Design.Theme.danger : Design.Theme.accent
    readonly property bool unread: !!notification.unread
    readonly property bool held: hover.hovered || activeFocus || expanded || replying
    readonly property var actions: {
        const source = notification.actions;
        if (!source)
            return [];
        if (source.count === undefined)
            return source;
        const result = [];
        for (let i = 0; i < source.count; ++i)
            result.push(source.get(i));
        return result;
    }
    // Not the visibility of the button: the button is in the row that this shows.
    readonly property bool expandable: previews && (message.truncated || expanded)
    // A finger gives no hover, so a tap on the card shows its buttons.
    property bool touched: false
    property double now: Date.now()
    readonly property string receivedTime: {
        if (!notification.timestamp)
            return qsTr("Now");
        const minutes = Math.max(0, Math.floor((now - new Date(notification.timestamp).getTime()) / 60000));
        return minutes < 1 ? qsTr("Now") : minutes < 60 ? qsTr("%1 min").arg(minutes) : Qt.formatTime(new Date(notification.timestamp), Qt.locale().timeFormat(Locale.ShortFormat));
    }
    Timer {
        interval: 60000
        repeat: true
        running: root.visible
        onTriggered: root.now = Date.now()
    }
    signal dismissRequested
    signal pauseRequested(bool paused)
    implicitHeight: content.implicitHeight + 2 * Design.Metrics.space10
    implicitWidth: 320
    onHeldChanged: pauseRequested(held)
    onPreviewsChanged: if (!previews) {
        replying = false;
        replyInput.clear();
    }
    Component.onDestruction: if (held)
        pauseRequested(false)
    Accessible.role: Accessible.Notification
    Accessible.name: previews ? [notification.appName || "", notification.summary || "", notification.body || ""].join(", ") : qsTr("%1 notification. Preview hidden.").arg(notification.appName || "")
    HoverHandler {
        id: hover
        // The press of a finger is no hover: the buttons would show under it.
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
    }
    TapHandler {
        acceptedDevices: PointerDevice.TouchScreen
        onTapped: root.touched = true
    }
    Rectangle {
        anchors.fill: parent
        visible: !root.arrival
        radius: Design.Metrics.radiusCard
        color: Design.Theme.card
    }
    ColumnLayout {
        id: content
        x: Design.Metrics.space12
        y: Design.Metrics.space10
        width: root.width - 2 * x
        spacing: Design.Metrics.space8
        RowLayout {
            Layout.fillWidth: true
            spacing: Design.Metrics.space12
            Rectangle {
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
                Layout.alignment: Qt.AlignTop
                radius: Design.Metrics.radiusControl
                color: Design.Theme.tint(root.appColor, 0.18)
                ShellIcon {
                    anchors.centerIn: parent
                    width: 20
                    height: 20
                    source: root.notification.appIcon || (root.critical ? "dialog-warning" : "notifications")
                    isMask: !root.notification.appIcon
                    fallback: "notifications"
                    color: root.appColor
                }
                // The mark of a notification that the user did not read.
                Rectangle {
                    objectName: "notificationUnreadMark"
                    visible: root.unread && !root.arrival
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: -2
                    width: 8
                    height: 8
                    radius: 4
                    color: root.appColor
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: 0
                NotificationLabel {
                    objectName: "notificationTitle"
                    Layout.fillWidth: true
                    text: root.previews && root.notification.summary ? root.notification.summary : root.notification.appName || qsTr("Notification")
                    color: Design.Theme.text
                    font.weight: Design.Metrics.weightStrong
                    wrapMode: Text.Wrap
                    maximumLineCount: root.expanded ? 10000 : 2
                }
                NotificationLabel {
                    id: message
                    objectName: "notificationMessage"
                    Layout.fillWidth: true
                    visible: root.previews && text.length > 0
                    text: root.previews ? root.notification.body || "" : ""
                    wrapMode: Text.Wrap
                    maximumLineCount: root.expanded ? 100000 : 3
                }
            }
            // The buttons take the place of the time while the pointer or the
            // keyboard is on the card.
            Item {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: Math.max(buttons.implicitWidth, stamp.implicitWidth)
                Layout.preferredHeight: buttons.implicitHeight
                readonly property bool shown: hover.hovered || root.touched || markRead.visualFocus || dismiss.visualFocus
                NotificationLabel {
                    id: stamp
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !parent.shown
                    text: root.receivedTime
                    font.pixelSize: Math.round(Design.Metrics.textCaption * Appearance.textScale)
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    opacity: parent.shown ? 1 : 0
                    Design.IconButton {
                        id: markRead
                        objectName: "notificationMarkRead"
                        visible: root.unread && !root.arrival
                        width: 24
                        height: 24
                        iconName: "check"
                        text: qsTr("Mark as read")
                        onClicked: if (root.backend)
                            root.backend.markRead(root.notification.id)
                    }
                    Design.IconButton {
                        id: dismiss
                        objectName: "dismissNotification"
                        width: 24
                        height: 24
                        iconName: "close"
                        text: qsTr("Dismiss notification")
                        onClicked: root.dismissRequested()
                    }
                }
                // Hidden buttons take no press.
                MouseArea {
                    anchors.fill: buttons
                    enabled: !parent.shown
                    visible: enabled
                    onClicked: root.touched = true
                }
            }
        }
        Item {
            visible: root.previews && String(root.notification.imageSource || "").length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(240, Math.max(1, attachment.sourceSize.height) / Math.max(1, attachment.sourceSize.width) * width)
            Rectangle {
                id: imageMask
                anchors.fill: parent
                radius: Design.Metrics.radiusControl
                color: "white"
                visible: false
                layer.enabled: true
            }
            Image {
                id: attachment
                objectName: "notificationAttachment"
                anchors.fill: parent
                source: root.previews ? root.notification.imageSource || "" : ""
                fillMode: Image.PreserveAspectFit
                asynchronous: false
                layer.enabled: true
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: imageMask
                }
                Accessible.role: Accessible.Graphic
                Accessible.name: root.previews ? qsTr("Notification image") : ""
                Accessible.ignored: !root.previews
            }
        }
        Flow {
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            visible: root.previews && (root.actions.length > 0 || root.expandable)
            spacing: Design.Metrics.space6
            Repeater {
                model: root.previews ? root.actions : []
                Design.PushButton {
                    required property var modelData
                    readonly property string label: modelData.label || (modelData.key === "default" ? qsTr("Open") : modelData.key === "inline-reply" ? qsTr("Reply") : modelData.key)
                    objectName: modelData.key === "inline-reply" ? "notificationReplyAction" : "notificationAction"
                    width: Math.min(implicitWidth, parent.width)
                    text: label.replace(/&/g, "&&")
                    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                    Accessible.name: label
                    onClicked: {
                        if (modelData.key === "inline-reply") {
                            root.replying = !root.replying;
                            if (root.replying)
                                replyInput.forceActiveFocus();
                        } else if (root.backend) {
                            root.backend.activate(root.notification.id, modelData.key, root.Window.window);
                        }
                    }
                }
            }
            Design.IconButton {
                id: expand
                objectName: "expandNotification"
                visible: root.expandable
                width: Design.Metrics.controlHeight
                height: Design.Metrics.controlHeight
                iconName: root.expanded ? "chevronUp" : "chevronDown"
                text: root.expanded ? qsTr("Show less") : qsTr("Read full message")
                onClicked: root.expanded = !root.expanded
            }
        }
        RowLayout {
            visible: root.replying && root.previews && !!root.notification.live
            Layout.fillWidth: true
            spacing: Design.Metrics.space6
            Design.InputField {
                id: replyInput
                objectName: "notificationReply"
                Layout.fillWidth: true
                font.pixelSize: Math.round(Design.Metrics.textRow * Appearance.textScale)
                placeholderText: root.notification.replyPlaceholder || qsTr("Reply")
                Accessible.name: qsTr("Reply to %1").arg(root.notification.appName || "")
                onAccepted: submit.clicked()
                Keys.onEscapePressed: {
                    root.replying = false;
                    root.forceActiveFocus();
                }
            }
            Design.PushButton {
                id: submit
                objectName: "sendNotificationReply"
                readonly property string label: root.notification.replyLabel || qsTr("Send")
                highlighted: true
                font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                text: label.replace(/&/g, "&&")
                Accessible.name: label
                enabled: replyInput.text.trim().length > 0
                onClicked: if (enabled && root.backend && root.backend.reply(root.notification.id, replyInput.text)) {
                    replyInput.clear();
                    root.replying = false;
                }
            }
        }
    }
}
