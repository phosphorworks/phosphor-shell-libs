// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

FocusScope {
    id: root
    property var notification: ({})
    property var backend: null
    property bool previews: Appearance.notificationPreviews
    property bool expanded: false
    property bool replying: false
    property alias replyText: replyInput.text
    // Above 1, the card is the top of the stack of its app.
    property int stackCount: 1
    property bool stackOpen: false
    readonly property bool stacked: stackCount > 1 && !stackOpen
    // The color of the sender, by its name in Theme. Empty for the accent.
    property string tone: ""
    // A closed card has one line of text.
    readonly property bool _full: expanded || replying
    readonly property bool _hasImage: previews && String(notification.imageSource || "").length > 0
    readonly property bool critical: Number(notification.urgency ?? 1) >= 2
    readonly property color appColor: critical ? Design.Theme.danger : Design.Theme[tone] ?? Design.Theme.accent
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
    // The two buttons that can get the keyboard when a different card goes away.
    readonly property alias openerButton: opener
    readonly property alias dismissButton: dismiss
    // Not the visibility of the button: the button is in the row that this shows.
    readonly property bool expandable: previews && (title.truncated || message.truncated || expanded || _hasImage || actions.length > 0)
    // A finger gives no hover, so a tap on the card shows its buttons.
    property bool touched: false
    property double now: Date.now()
    readonly property string receivedTime: {
        if (!notification.timestamp)
            return qsTr("now");
        const minutes = Math.max(0, Math.floor((now - new Date(notification.timestamp).getTime()) / 60000));
        if (minutes < 1)
            return qsTr("now");
        if (minutes < 60)
            return qsTr("%1m", "minutes, as short as possible").arg(minutes);
        if (minutes < 24 * 60)
            return qsTr("%1h", "hours, as short as possible").arg(Math.floor(minutes / 60));
        return qsTr("%1d", "days, as short as possible").arg(Math.floor(minutes / (24 * 60)));
    }
    // The date and the time, for a screen reader.
    readonly property string fullTime: !notification.timestamp ? "" : new Date(notification.timestamp).toLocaleString(Qt.locale(), Locale.ShortFormat)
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
    // Opens the card for its full text, with the keyboard on it.
    function open(): void {
        if (!previews)
            return;
        expanded = true;
        opener.forceActiveFocus(Qt.OtherFocusReason);
    }
    // The card gets the focus, so that no key goes to the field that hides.
    function closeReply(): void {
        const active = replyInput.activeFocus;
        replyInput.focus = false;
        replying = false;
        if (active)
            forceActiveFocus();
    }
    // A closed card has one line, so a line break of the sender is a space there.
    function _line(text: string): string {
        return _full ? text : text.replace(/\s*\n\s*/g, " ");
    }
    // A press opens the stack or the card, and the next press closes it.
    function _press(): void {
        if (stackCount > 1 && !expanded)
            stackToggled();
        else if (expandable)
            expanded = !expanded;
    }
    onPreviewsChanged: if (!previews) {
        expanded = false;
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
    // The keyboard opens the card as a press does.
    Control {
        id: opener
        objectName: "notificationOpener"
        readonly property string text: root.expanded ? qsTr("Show less") : root.stackCount > 1 ? (root.stackOpen ? qsTr("Show fewer notifications") : qsTr("Earlier notifications: %1").arg(root.stackCount - 1)) : qsTr("Read full message")
        anchors.fill: plate
        enabled: root.stackCount > 1 || root.expandable
        focusPolicy: Qt.TabFocus
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: root._press()
        Keys.onSpacePressed: event => _pressByKey(event)
        Keys.onReturnPressed: event => _pressByKey(event)
        Keys.onEnterPressed: event => _pressByKey(event)
        function _pressByKey(event: var): void {
            if (!event.isAutoRepeat)
                root._press();
        }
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
        color: Design.Theme.card
        radius: Design.Metrics.radiusCard
        HoverCover {
            objectName: "notificationHover"
            radius: parent.radius
            shown: opener.enabled && hover.hovered
        }
        Design.FocusRing {
            target: opener
            around: plate.radius
        }
    }
    ColumnLayout {
        id: content
        x: Design.Metrics.space12
        y: Design.Metrics.space10
        width: root.width - 2 * x
        spacing: Design.Metrics.space8
        RowLayout {
            Layout.fillWidth: true
            spacing: Design.Metrics.space10
            Rectangle {
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
                Layout.alignment: Qt.AlignTop
                radius: Design.Metrics.radiusControl
                color: Design.Theme.tint(root.appColor, 0.18)
                NotificationIcon {
                    anchors.centerIn: parent
                    objectName: "notificationIcon"
                    source: root.notification.appIcon ?? ""
                    fallback: root.critical ? "warning" : "bell"
                    color: root.appColor
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                // 12 px after the icon, and 10 px before the picture and the time.
                Layout.leftMargin: Design.Metrics.space2
                spacing: 0
                NotificationLabel {
                    id: title
                    objectName: "notificationTitle"
                    Layout.fillWidth: true
                    text: root.previews && root.notification.summary ? root._line(root.notification.summary) : root.notification.appName || qsTr("Notification")
                    color: Design.Theme.text
                    font.weight: Design.Metrics.weightStrong
                    // A line that wraps ends at a word, with no "…" when the next word starts a new line.
                    wrapMode: root._full ? Text.Wrap : Text.NoWrap
                    maximumLineCount: root.expanded ? 10000 : root._full ? 2 : 1
                }
                NotificationLabel {
                    id: message
                    objectName: "notificationMessage"
                    Layout.fillWidth: true
                    // A card with no text is as high as each other card.
                    Accessible.ignored: text === ""
                    text: root.previews ? root._line(root.notification.body || "") : ""
                    wrapMode: root._full ? Text.Wrap : Text.NoWrap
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
            // The dismiss button takes the place of the time while the pointer or
            // the keyboard is on the card.
            Item {
                Layout.alignment: Qt.AlignTop
                // An open card keeps its width, so that its lines do not wrap again under the pointer.
                Layout.preferredWidth: Math.max(root._full || shown ? buttons.implicitWidth : dismiss.width, root.stacked ? tally.width : stamp.implicitWidth)
                Layout.preferredHeight: buttons.implicitHeight
                readonly property bool shown: hover.hovered || root.touched || opener.visualFocus || open.visualFocus || dismiss.visualFocus
                NotificationLabel {
                    id: stamp
                    objectName: "notificationTime"
                    // The description of the card has the full time.
                    Accessible.ignored: true
                    anchors.right: parent.right
                    visible: !parent.shown && !root.stacked
                    text: root.receivedTime
                    font.pixelSize: Design.Metrics.textCaption
                }
                Rectangle {
                    id: tally
                    objectName: "notificationTally"
                    anchors.right: parent.right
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
                        font.pixelSize: Design.Metrics.textCaption
                        font.weight: Design.Metrics.weightStrong
                    }
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    opacity: parent.shown ? 1 : 0
                    Design.IconButton {
                        id: open
                        objectName: "openNotification"
                        // A press on the first card of an open stack closes the stack.
                        visible: root.expandable && root.stackCount > 1 && root.stackOpen
                        width: 22
                        height: 22
                        iconName: root.expanded ? "chevronUp" : "chevronDown"
                        text: root.expanded ? qsTr("Show less") : qsTr("Read full message")
                        onClicked: root.expanded = !root.expanded
                    }
                    Design.IconButton {
                        id: dismiss
                        objectName: "dismissNotification"
                        width: 22
                        height: 22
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
            visible: root.previews && root._full && root.actions.length > 0
            spacing: Design.Metrics.space6
            KeyedRepeater {
                id: actionButtons
                entries: root.previews ? root.actions : []
                keyOf: action => action.key
                subjectOf: () => root.notification?.id
                fallback: opener
                Design.PushButton {
                    required property string key
                    readonly property var modelData: actionButtons.entryOf(key)
                    readonly property string label: modelData.label || (modelData.key === "default" ? qsTr("Open") : modelData.key === "inline-reply" ? qsTr("Reply") : modelData.key)
                    objectName: modelData.key === "inline-reply" ? "notificationReplyAction" : "notificationAction"
                    width: Math.min(implicitWidth, parent.width)
                    text: label.replace(/&/g, "&&")
                    font.pixelSize: Design.Metrics.textBody
                    Accessible.name: label
                    // A button with the focus of the keyboard can get a press of the pointer.
                    // The button does not tell which key pressed it, so this looks at the pointer.
                    property bool byPointer: false
                    PointHandler {
                        id: pointer
                        onActiveChanged: {
                            if (active)
                                byPointer = true;
                            else
                                Qt.callLater(_forgetPointer);
                        }
                    }
                    // The click of the pointer comes after the handler sees the release.
                    function _forgetPointer(): void {
                        byPointer = pointer.active;
                    }
                    onClicked: {
                        if (modelData.key === "inline-reply") {
                            root.replying = !root.replying;
                            if (root.replying)
                                replyInput.forceActiveFocus(byPointer ? Qt.OtherFocusReason : Qt.TabFocusReason);
                        } else if (root.backend) {
                            root.backend.activate(root.notification.id, modelData.key, root.Window.window);
                        }
                    }
                }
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
                font.pixelSize: Design.Metrics.textRow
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
                font.pixelSize: Design.Metrics.textBody
                text: label.replace(/&/g, "&&")
                Accessible.name: label
                enabled: replyInput.text.trim().length > 0
                onClicked: {
                    if (!enabled || !root.backend)
                        return;
                    // The answer can close the message, and then the list can release this card before the call returns.
                    const text = replyInput.text;
                    replyInput.clear();
                    root.closeReply();
                    if (root.backend.reply(root.notification.id, text))
                        return;
                    replyInput.text = text;
                    root.replying = true;
                    replyInput.forceActiveFocus();
                }
            }
        }
    }
}
