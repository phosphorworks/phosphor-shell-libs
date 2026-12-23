// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
// phosphor-toast-demo, the demo.
//
// ToastDrawerCard, fed two ways: real notifications from the
// NotificationServer (so `notify-send` shows a popup when this process owns
// the bus name), and in-window buttons (which always work). The host owns the
// queue and the time, as a shell does for the drawer of its bar. A "Do Not
// Disturb" button and NotificationRulesModel show how a rule stops a popup.

import Phosphor.Bar
import Phosphor.Design
import Phosphor.Notifications
import Phosphor.Theme as Shell
import Phosphor.Widgets
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root
    // The shell binds Phosphor.Design to its appearance: the example does the same.
    ThemeSync {}

    // A small inline image (no external assets / icon theme needed) to
    // demonstrate the picture of a notification.
    readonly property url sampleImage: "data:image/svg+xml;utf8,<svg xmlns='http://www.w3.org/2000/svg' width='40' height='40'><rect width='40' height='40' rx='8' fill='%2322D3EE'/><circle cx='20' cy='20' r='9' fill='%230B1730'/></svg>"
    readonly property int defaultTimeout: 5000

    property bool doNotDisturb: false
    // The popup that shows, and the ones that wait.
    property var current: null
    property var waiting: []
    property int nextId: 1
    // The time that is left of the current popup, in milliseconds.
    property real left: 0

    function show(notification: var): void {
        const rule = rules.evaluate(notification);
        if (doNotDisturb || rule.suppress)
            return;
        const row = Object.assign({
            "id": nextId++,
            "timeout": defaultTimeout
        }, notification);
        if (rule.timeout >= 0)
            row.timeout = rule.timeout;
        if (current)
            waiting = waiting.concat([row]);
        else
            present(row);
    }
    function present(row: var): void {
        current = row;
        left = row ? row.timeout : 0;
    }
    function next(): void {
        const row = waiting.length > 0 ? waiting[0] : null;
        waiting = waiting.slice(1);
        present(row);
    }

    width: 720
    height: 560
    visible: true
    title: qsTr("Phosphor Toast Demo")
    color: Theme.desktop

    // A settings page adds rules to this model. The demo has one.
    NotificationRulesModel {
        id: rules

        Component.onCompleted: addRule("spam", "Spam", true, -1)
    }

    // Feed real notifications into the popup.
    Connections {
        function onNotificationAdded(notification) {
            const icon = notification.appIcon;
            const isPath = icon && (icon.indexOf("/") === 0 || icon.indexOf(":") > 0);
            // Prefer the decoded inline image (image-data hint), served by the
            // C++ NotificationImageProvider under image://notification/<id>;
            // fall back to an appIcon path when there's no rich image.
            const image = notification.hasImage ? ("image://notification/" + notification.id) : (isPath ? icon : "");
            root.show({
                "appName": notification.appName,
                "desktopEntry": notification.desktopEntry,
                "summary": notification.summary,
                "body": notification.body,
                "imageSource": image,
                "urgency": notification.urgency,
                // freedesktop: 0 = never expire (sticky), >0 = that many ms,
                // -1 = "server decides". 0 and explicit values pass through;
                // for -1 the server keeps Critical sticky and otherwise falls
                // back to the default, so mirror that here.
                "timeout": notification.expireTimeout >= 0 ? notification.expireTimeout : (notification.urgency === 2 ? 0 : root.defaultTimeout)
            });
        }

        target: notifier
    }

    // The time stops while the pointer is on the popup. A time of 0 does not end.
    Timer {
        interval: 50
        repeat: true
        running: root.current !== null && root.current.timeout > 0 && !toast.hovered
        onTriggered: {
            root.left -= interval;
            if (root.left <= 0)
                root.next();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Shell.Tokens.spacing_xl
        spacing: Shell.Tokens.spacing_l

        Label {
            text: qsTr("Notification popups")
            color: Theme.text
            font.pixelSize: Shell.Tokens.font_size_display_s
            font.weight: Shell.Tokens.font_weight_demibold
        }

        Label {
            Layout.fillWidth: true
            text: notifier.nameAcquired ? qsTr("Active notification server. Try notify-send 'Build finished' 'All tests passed', or use the buttons.") : qsTr("Another notification daemon owns the bus, so notify-send won't reach this demo. The buttons below still show popups.")
            color: Theme.muted
            font.pixelSize: Shell.Tokens.font_size_body_m
            wrapMode: Text.WordWrap
        }

        Flow {
            Layout.fillWidth: true
            spacing: Shell.Tokens.spacing_m

            PushButton {
                text: qsTr("Info")
                onClicked: root.show({
                    "appName": "Demo",
                    "summary": qsTr("Build finished"),
                    "body": qsTr("All 42 tests passed."),
                    "urgency": 1
                })
            }

            PushButton {
                text: qsTr("With image")
                onClicked: root.show({
                    "appName": "Photos",
                    "summary": qsTr("New photo added"),
                    "body": qsTr("The photo is in the gallery."),
                    "imageSource": root.sampleImage,
                    "urgency": 1
                })
            }

            PushButton {
                text: qsTr("Critical")
                highlighted: true
                onClicked: root.show({
                    "appName": "Power",
                    "summary": qsTr("Battery low"),
                    "body": qsTr("3% remaining. Plug in soon."),
                    "urgency": 2,
                    "timeout": 0
                })
            }

            PushButton {
                text: qsTr("Burst ×5")
                onClicked: {
                    for (let i = 1; i <= 5; ++i)
                        root.show({
                            "appName": "Chat",
                            "summary": qsTr("Message %1").arg(i),
                            "body": qsTr("The others wait."),
                            "urgency": 1
                        });
                }
            }

            PushButton {
                text: qsTr("From a silent app")
                onClicked: root.show({
                    "appName": "Spam",
                    "desktopEntry": "spam",
                    "summary": qsTr("You do not see this")
                })
            }

            PushButton {
                text: root.doNotDisturb ? qsTr("Do Not Disturb: on") : qsTr("Do Not Disturb: off")
                highlighted: root.doNotDisturb
                onClicked: root.doNotDisturb = !root.doNotDisturb
            }
        }

        Item {
            Layout.fillHeight: true
        }
    }

    // The place of the drawer of a bar.
    ShellSurface {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Shell.Tokens.spacing_xl
        width: toast.width
        height: toast.height
        visible: root.current !== null

        ToastDrawerCard {
            id: toast

            width: 344
            height: implicitHeight
            notification: root.current ?? ({})
            timeoutProgress: root.current && root.current.timeout > 0 ? root.left / root.current.timeout : -1
            paused: hovered
            onDismissRequested: root.next()
            onOpenInboxRequested: root.next()
        }
    }
}
