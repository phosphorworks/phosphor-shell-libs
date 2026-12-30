// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
// phosphor-osd-demo, the demo.
//
// OsdDrawerPanel, driven two ways: in-window buttons, and
// `<app>ctl call osd.show` over IPC. The host owns the time: a shell puts the
// panel in the drawer of its bar, and this demo puts it in a frame.

import Phosphor.Bar
import Phosphor.Design
import Phosphor.Ipc
import Phosphor.Theme as Shell
import Phosphor.Widgets
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root
    // The shell binds Phosphor.Design to its appearance: the example does the same.
    ThemeSync {}

    // Local state so the buttons produce changing values and states.
    property int volume: 40
    property int brightness: 60
    property bool micOn: true
    property bool capsOn: false

    readonly property list<string> kinds: ["volume", "brightness", "keyboard", "mic", "micLevel", "caps"]

    // Shows one display. The same kind again refreshes it and starts the time again.
    function show(kind: string, value: int, active: bool): bool {
        if (!kinds.includes(kind))
            return false;
        osd.kind = kind;
        osd.value = value;
        osd.active = active;
        frame.visible = true;
        hold.restart();
        return true;
    }

    width: 720
    height: 560
    visible: true
    title: qsTr("Phosphor OSD Demo")
    color: Theme.desktop

    // IPC: `<app>ctl call osd.show --arg kind=volume --arg value=62`.
    // For mic and caps, 0 is off and each other value is on.
    IpcTarget {
        target: "osd"

        function show(kind: string, value: int): bool {
            return root.show(kind, value, value !== 0);
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Shell.Tokens.spacing_xl
        spacing: Shell.Tokens.spacing_l

        Label {
            text: qsTr("On-Screen Displays")
            color: Theme.text
            font.pixelSize: Shell.Tokens.font_size_display_s
            font.weight: Shell.Tokens.font_weight_demibold
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Trigger a display with a button or from a terminal. The same display again refreshes it and starts the time again.")
            color: Theme.muted
            font.pixelSize: Shell.Tokens.font_size_body_m
            wrapMode: Text.WordWrap
        }

        Flow {
            Layout.fillWidth: true
            spacing: Shell.Tokens.spacing_m

            PushButton {
                text: qsTr("Volume −")
                autoRepeat: true
                onClicked: {
                    root.volume = Math.max(0, root.volume - 15);
                    root.show("volume", root.volume, true);
                }
            }

            PushButton {
                text: qsTr("Volume +")
                autoRepeat: true
                onClicked: {
                    root.volume = Math.min(100, root.volume + 15);
                    root.show("volume", root.volume, true);
                }
            }

            PushButton {
                text: qsTr("Brightness +")
                onClicked: {
                    root.brightness = root.brightness >= 100 ? 20 : Math.min(100, root.brightness + 20);
                    root.show("brightness", root.brightness, true);
                }
            }

            PushButton {
                text: qsTr("Microphone")
                onClicked: {
                    root.micOn = !root.micOn;
                    root.show("mic", 0, root.micOn);
                }
            }

            PushButton {
                text: qsTr("Caps Lock")
                onClicked: {
                    root.capsOn = !root.capsOn;
                    root.show("caps", 0, root.capsOn);
                }
            }
        }

        Item {
            Layout.fillHeight: true
        }

        // <app>ctl cheat sheet.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Shell.Tokens.spacing_xxxl * 2
            radius: Metrics.radiusCard
            color: Theme.card
            border.width: 1
            border.color: Theme.line

            Text {
                anchors.fill: parent
                anchors.margins: Shell.Tokens.spacing_m
                color: Theme.text
                font.family: Metrics.fontMono
                font.pixelSize: Shell.Tokens.font_size_body_s
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                text: ipcSocketPath.length > 0 ? qsTr("export PHOSPHOR_OSD_DEMO_SOCKET=%1\n<app>ctl --socket \"$PHOSPHOR_OSD_DEMO_SOCKET\" call osd.show --arg kind=volume --arg value=62\n<app>ctl --socket \"$PHOSPHOR_OSD_DEMO_SOCKET\" call osd.show --arg kind=mic --arg value=1\n<app>ctl --socket \"$PHOSPHOR_OSD_DEMO_SOCKET\" schema osd | jq").arg(ipcSocketPath) : qsTr("# IPC router not running. Use the buttons above.")
            }
        }
    }

    Timer {
        id: hold

        interval: 1600
        onTriggered: frame.visible = false
    }

    // The place of the drawer of a bar.
    ShellSurface {
        id: frame

        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        width: osd.width
        height: osd.height
        visible: false

        OsdDrawerPanel {
            id: osd
        }
    }
}
