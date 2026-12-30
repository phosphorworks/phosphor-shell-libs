// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Chip-anchored arrival notification inside the bar drawer.

//
// The card shows the actions of the notification and a line for the time that is
// left. The owner counts the time: it sets `timeoutProgress` and `paused`, and it
// stops the time while `hovered` is true.

import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets

Item {
    id: root

    property var notification: ({})
    property bool hidePreview: false
    // The message is from the shell itself. The text then has up to three lines, because no app has
    // the rest of it. The owner sets this only from what it knows itself: an app can give each name
    // and each hint of a notification.
    property bool fromSystem: false
    // The part of the time that is left, from 1 to 0. A value below 0 hides the line.
    property real timeoutProgress: -1
    property bool paused: false
    readonly property alias hovered: pointer.hovered

    signal openInboxRequested
    // The user wants the rest of a message of the shell. The owner opens the notification center with it.
    signal fullMessageRequested(int notificationId)
    signal dismissRequested(int notificationId)
    signal actionRequested(int notificationId, string key)

    readonly property int _id: Number(notification?.id ?? 0)
    readonly property string _summary: String((notification?.summary || notification?.appName) ?? "")
    // A card with buttons shows this many characters, so that a long text does
    // not push the buttons off the screen. The notification center has all of it.
    readonly property int _longest: 280
    readonly property string _body: {
        const text = hidePreview ? "" : String(notification?.body ?? "");
        if (_actions.length === 0)
            return text;
        // An emoji has two halves, and the end must not have only the first one.
        const start = text.slice(0, _longest).replace(/[\uD800-\uDBFF]$/, "").split("\n").slice(0, 6).join("\n");
        return start.length < text.length ? start.replace(/\s+$/, "") + "…" : text;
    }
    // The popup of an app has no button for the rest of the text, because the app has it.
    readonly property bool _hasMore: fromSystem && !hidePreview && (card.textCut || _body !== String(notification?.body ?? ""))
    readonly property bool _critical: Number(notification?.urgency ?? 1) >= 2
    readonly property string _appIcon: String(notification?.appIcon ?? "")
    readonly property color _tone: _critical ? Design.Theme.danger : Design.Theme.accent
    // A hidden preview also hides the names of the actions.
    readonly property var _actions: hidePreview ? [] : (notification?.actions ?? [])

    function _label(action: var): string {
        if (action.label)
            return action.label;
        return action.key === "default" ? qsTr("Open") : action.key === "inline-reply" ? qsTr("Reply") : action.key;
    }

    function _trigger(key: string): void {
        // The drawer takes no keys. The notification center has the field for the reply.
        if (key === "inline-reply")
            root.openInboxRequested();
        else
            root.actionRequested(root._id, key);
    }

    width: 344
    implicitWidth: 344
    implicitHeight: content.implicitHeight + Design.Metrics.space8 + Design.Metrics.space12

    HoverHandler {
        id: pointer
    }

    Column {
        id: content

        x: Design.Metrics.pad
        y: Design.Metrics.space8
        width: root.width - 2 * Design.Metrics.pad
        spacing: Design.Metrics.space8

        Item {
            width: parent.width
            height: implicitHeight
            implicitHeight: card.implicitHeight

            Design.NotificationCard {
                id: card

                width: parent.width
                height: implicitHeight
                flat: true
                // The buttons need a decision, so the text above them is complete.
                expanded: root._actions.length > 0
                showsActions: expanded || root._hasMore
                bodyLines: root.fromSystem ? 3 : 1
                tone: root._tone
                title: root._summary
                body: root._body
                picture: root.hidePreview ? "" : root.notification?.imageSource ?? ""
                time: qsTr("now")
                onPressed: root.openInboxRequested()
                onDismissed: root.dismissRequested(root._id)

                // A Flow, because long names of actions need a second line.
                Flow {
                    id: actions

                    objectName: "toastActions"
                    // The card has 2 px at each side of its content.
                    width: card.width - 4
                    spacing: Design.Metrics.space6
                    visible: card.showsActions

                    Design.PushButton {
                        objectName: "toastFullMessage"
                        visible: root._hasMore
                        width: Math.min(implicitWidth, actions.width)
                        text: qsTr("Read full message")
                        onClicked: root.fullMessageRequested(root._id)
                    }

                    KeyedRepeater {
                        id: buttons

                        entries: root._actions
                        keyOf: action => action.key
                        subjectOf: () => root.notification?.id

                        Design.PushButton {
                            required property string key
                            required property int index
                            readonly property var modelData: buttons.entryOf(key)

                            objectName: "toastAction-" + modelData.key
                            width: Math.min(implicitWidth, actions.width)
                            highlighted: index === 0 && root._critical
                            text: root._label(modelData).replace(/&/g, "&&")
                            Accessible.name: root._label(modelData)
                            onClicked: root._trigger(modelData.key)
                        }
                    }
                }
            }

            // The card has no icon of its own, and this one is in the middle of its empty plate.
            NotificationIcon {
                objectName: "toastAppIcon"
                x: 9
                y: 13
                source: root._appIcon
                fallback: root._critical ? "warning" : "bell"
                color: root._tone
            }
        }

        Item {
            objectName: "toastTime"
            visible: root.timeoutProgress >= 0
            width: parent.width
            height: Design.Metrics.space4
            Accessible.role: Accessible.ProgressBar
            Accessible.name: root.paused ? qsTr("Time that remains, paused") : qsTr("Time that remains")

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: Design.Metrics.markerWidth
                radius: height / 2
                color: Design.Theme.track

                Rectangle {
                    objectName: "toastTimeLeft"
                    width: parent.width * Math.max(0, Math.min(1, root.timeoutProgress))
                    height: parent.height
                    radius: parent.radius
                    color: root.paused ? Design.Theme.muted : root._tone
                }
            }
        }
    }
}
