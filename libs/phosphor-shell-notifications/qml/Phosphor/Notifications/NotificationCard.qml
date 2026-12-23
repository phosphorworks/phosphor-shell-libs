// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Window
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
    // Above 1, the card is the top of the stack of its app.
    property int stackCount: 1
    property bool stackOpen: false
    readonly property bool stacked: stackCount > 1 && !stackOpen
    // The color of the sender, by its name in Theme. Empty for the accent.
    property string tone: ""
    // A closed card has one line of text. An arrival shows more.
    readonly property bool _full: arrival || expanded || replying
    readonly property bool _hasImage: previews && String(notification.imageSource || "").length > 0
    readonly property bool critical: Number(notification.urgency ?? 1) >= 2
    readonly property color appColor: critical ? Design.Theme.danger : Design.Theme[tone] ?? Design.Theme.accent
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
    readonly property bool expandable: previews && (title.truncated || message.truncated || expanded || (!arrival && (_hasImage || actions.length > 0)))
    // A finger gives no hover, so a tap on the card shows its buttons.
    property bool touched: false
    property double now: Date.now()
    readonly property string receivedTime: {
        if (!notification.timestamp)
            return qsTr("Now");
        const minutes = Math.max(0, Math.floor((now - new Date(notification.timestamp).getTime()) / 60000));
        if (minutes < 1)
            return qsTr("Now");
        if (minutes < 60)
            return qsTr("%1m", "minutes, as short as possible").arg(minutes);
        if (minutes < 24 * 60)
            return qsTr("%1h", "hours, as short as possible").arg(Math.floor(minutes / 60));
        return qsTr("%1d", "days, as short as possible").arg(Math.floor(minutes / (24 * 60)));
    }
    // The date and the time, for the tooltip and a screen reader.
    readonly property string fullTime: arrival || !notification.timestamp ? "" : new Date(notification.timestamp).toLocaleString(Qt.locale(), Locale.ShortFormat)
    Timer {
        interval: 60000
        repeat: true
        running: root.visible
        triggeredOnStart: true
        onTriggered: root.now = Date.now()
    }
    signal dismissRequested
    signal stackToggled
    signal pauseRequested(bool paused)
    implicitHeight: plate.height + (stacked ? Design.Metrics.space8 : 0)
    implicitWidth: 320
    onHeldChanged: pauseRequested(held)
    // The card gets the focus, so that no key goes to the field that hides.
    function closeReply(): void {
        const active = replyInput.activeFocus;
        replyInput.focus = false;
        replying = false;
        if (active)
            forceActiveFocus();
    }
    // A press opens the stack or the card, and the next press closes it.
    function _press(): void {
        if (arrival)
            return;
        if (stackCount > 1 && !expanded)
            stackToggled();
        else if (expandable)
            expanded = !expanded;
    }
    onPreviewsChanged: if (!previews) {
        closeReply();
        replyInput.clear();
    }
    Component.onDestruction: if (held)
        pauseRequested(false)
    Accessible.role: Accessible.Notification
    Accessible.description: [fullTime, stacked ? qsTr("Earlier notifications: %1").arg(stackCount - 1) : ""].filter(part => part !== "").join(", ")
    Accessible.name: previews ? [notification.appName || "", notification.summary || "", notification.body || ""].join(", ") : qsTr("%1 notification. Preview hidden.").arg(notification.appName || "")
    HoverHandler {
        id: hover
        // The press of a finger is no hover: the buttons would show under it.
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
    }
    TapHandler {
        acceptedDevices: PointerDevice.TouchScreen
        onTapped: {
            root.touched = true;
            root._press();
        }
    }
    TapHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        onTapped: root._press()
    }
    // The cards below the top of a stack, as two thin bands.
    Repeater {
        model: root.stacked ? 2 : 0
        Rectangle {
            required property int index
            x: Design.Metrics.space8 * (index + 1)
            y: plate.height - height + Design.Metrics.space4 * (index + 1)
            z: -1 - index
            width: root.width - 2 * x
            height: 20
            radius: Design.Metrics.radiusCard
            color: Design.Theme.card
            opacity: index === 0 ? 0.7 : 0.4
        }
    }
    Rectangle {
        id: plate
        width: parent.width
        height: content.implicitHeight + 2 * Design.Metrics.space10
        color: root.arrival ? "transparent" : Design.Theme.card
        radius: Design.Metrics.radiusCard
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
                    objectName: "notificationIcon"
                    width: Design.Metrics.iconSize
                    height: width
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
                // The buttons take the place of the time under the pointer, so
                // the text has the tooltip.
                PlainToolTip {
                    objectName: "notificationTimeTip"
                    shown: textHover.hovered
                    text: root.fullTime
                }
                HoverHandler {
                    id: textHover
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                }
                NotificationLabel {
                    id: title
                    objectName: "notificationTitle"
                    Layout.fillWidth: true
                    text: root.previews && root.notification.summary ? root.notification.summary : root.notification.appName || qsTr("Notification")
                    color: Design.Theme.text
                    font.weight: Design.Metrics.weightStrong
                    wrapMode: Text.Wrap
                    maximumLineCount: root.expanded ? 10000 : root._full ? 2 : 1
                }
                NotificationLabel {
                    id: message
                    objectName: "notificationMessage"
                    Layout.fillWidth: true
                    visible: root.previews && text.length > 0
                    text: root.previews ? root.notification.body || "" : ""
                    wrapMode: Text.Wrap
                    maximumLineCount: root.expanded ? 100000 : root._full ? 3 : 1
                }
            }
            Design.Artwork {
                objectName: "notificationThumbnail"
                Layout.alignment: Qt.AlignTop
                visible: root._hasImage && !root._full
                size: 40
                // The picture goes into the edge below it, so the card is as high as one with no picture.
                Layout.bottomMargin: -Design.Metrics.space8
                radius: Design.Metrics.radiusInner + 2
                source: visible ? root.notification.imageSource : ""
                icon: "image"
                tone: root.appColor
            }
            // The buttons take the place of the time while the pointer or the
            // keyboard is on the card.
            Item {
                Layout.alignment: Qt.AlignTop
                // An open card keeps its width, so that its lines do not wrap again
                // under the pointer.
                Layout.preferredWidth: root._full ? Math.max(buttons.implicitWidth, stamp.implicitWidth) : shown ? buttons.implicitWidth : root.stacked ? tally.width : stamp.implicitWidth
                Layout.preferredHeight: buttons.implicitHeight
                Layout.topMargin: -Design.Metrics.space4
                readonly property bool shown: hover.hovered || root.touched || stack.visualFocus || open.visualFocus || markRead.visualFocus || dismiss.visualFocus
                NotificationLabel {
                    id: stamp
                    objectName: "notificationTime"
                    // The description of the card has the full time.
                    Accessible.ignored: true
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !parent.shown && !root.stacked
                    text: root.receivedTime
                    font.pixelSize: Math.round(Design.Metrics.textCaption * Appearance.textScale)
                }
                Rectangle {
                    id: tally
                    objectName: "notificationTally"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !parent.shown && root.stacked
                    width: Math.max(20, tallyText.implicitWidth + Design.Metrics.space12)
                    height: Math.max(18, tallyText.implicitHeight)
                    radius: height / 2
                    color: Design.Theme.track
                    NotificationLabel {
                        id: tallyText
                        anchors.centerIn: parent
                        text: root.stackCount
                        color: Design.Theme.text
                        font.pixelSize: Math.round(Design.Metrics.textCaption * Appearance.textScale)
                        font.weight: Design.Metrics.weightStrong
                    }
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    opacity: parent.shown ? 1 : 0
                    Design.IconButton {
                        id: stack
                        objectName: "notificationEarlier"
                        visible: root.stackCount > 1
                        width: 24
                        height: 24
                        iconName: root.stackOpen ? "chevronUp" : "chevronDown"
                        text: root.stackOpen ? qsTr("Show fewer notifications") : qsTr("Earlier notifications: %1").arg(root.stackCount - 1)
                        onClicked: root.stackToggled()
                    }
                    Design.IconButton {
                        id: open
                        objectName: "openNotification"
                        visible: root.expandable && !root.arrival && !root.stacked
                        width: 24
                        height: 24
                        iconName: root.expanded ? "chevronUp" : "chevronDown"
                        text: root.expanded ? qsTr("Show less") : qsTr("Read full message")
                        onClicked: root.expanded = !root.expanded
                    }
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
                        text: root.stacked ? qsTr("Clear notifications from %1").arg(root.notification.appName || "") : qsTr("Dismiss notification")
                        onClicked: root.dismissRequested()
                    }
                }
                // Hidden buttons take no press. A finger that stays shows the
                // buttons, and its press stays here until it ends.
                MouseArea {
                    anchors.fill: buttons
                    enabled: pressed || !parent.shown
                    visible: enabled
                    onClicked: {
                        root.touched = true;
                        root._press();
                    }
                }
            }
        }
        Item {
            visible: root._hasImage && root._full
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(240, Math.max(1, attachment.sourceSize.height) / Math.max(1, attachment.sourceSize.width) * width)
            RoundClip {
                // The height has a limit, so a tall picture is not as wide as
                // the card. The round corners are the corners of the picture.
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width, height * attachment.sourceSize.width / Math.max(1, attachment.sourceSize.height))
                height: parent.height
                radius: Design.Metrics.radiusControl
                Image {
                    id: attachment
                    objectName: "notificationAttachment"
                    anchors.fill: parent
                    source: root.previews ? root.notification.imageSource || "" : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: false
                    Accessible.role: Accessible.Graphic
                    Accessible.name: root.previews ? qsTr("Notification image") : ""
                    Accessible.ignored: !root.previews
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            visible: root.previews && root._full && (root.actions.length > 0 || expand.offered)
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
                readonly property bool offered: root.arrival && root.expandable
                visible: offered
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
                Keys.onEscapePressed: root.closeReply()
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
                    root.closeReply();
                }
            }
        }
    }
}
