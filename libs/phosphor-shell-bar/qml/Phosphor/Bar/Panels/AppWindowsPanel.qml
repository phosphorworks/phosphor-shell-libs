// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Widgets

// The panel of one app: its open windows and its actions (New window,
// Pin/Unpin, Quit). Opens from the app's icon in BarHost's drawer or DockHost.
Column {
    id: root

    property var app: null
    property bool inDrawer: false

    signal windowActivated(string windowId)
    signal windowClosed(string windowId)
    signal newWindowRequested(string appId)
    signal togglePinRequested(string appId)
    signal quitRequested(string appId)
    signal closeRequested

    readonly property string _appId: app ? String(app.id || app.appId || "") : ""
    readonly property string _appName: app ? String(app.name || _appId) : ""
    readonly property string _iconName: app ? String(app.iconName || "window") : "window"
    readonly property bool _pinned: app ? app.pinned === true : false
    readonly property bool _running: app ? app.running === true : false
    readonly property var _windows: {
        if (!app)
            return [];
        if (app.windowList && app.windowList.length > 0)
            return app.windowList;
        const titles = app.titles || [];
        return titles.map((t, i) => ({
                    "id": String(i),
                    "title": String(t),
                    "focused": i === 0
                }));
    }

    // The panel can go on with a different app.
    function _subject(): string {
        return String(root.app?.id || root.app?.appId || "");
    }

    padding: Design.Metrics.pad
    topPadding: Design.Metrics.space8
    spacing: Design.Metrics.gap

    Text {
        visible: root._appName !== ""
        text: root._appName
        textFormat: Text.PlainText
        color: Design.Theme.text
        font.family: Design.Metrics.fontUi
        font.pixelSize: Design.Metrics.textBody
        font.weight: Design.Metrics.weightStrong
    }

    Flow {
        id: windowsFlow

        visible: root._windows.length > 0
        width: Math.min(4 * 150 + 3 * Design.Metrics.gap, Math.max(150, root._windows.length * 150 + Math.max(0, root._windows.length - 1) * Design.Metrics.gap))
        spacing: Design.Metrics.gap

        KeyedRepeater {
            id: windows

            entries: root._windows
            subjectOf: root._subject
            // The first action, when no window is left.
            fallback: actions.count > 0 ? actions.itemAt(0) : null

            Item {
                id: card

                required property string key
                readonly property var modelData: windows.entryOf(key)
                readonly property Item control: thumb

                width: 150
                height: thumb.implicitHeight

                Design.WindowThumb {
                    id: thumb

                    anchors.fill: parent
                    implicitWidth: 150
                    text: String(card.modelData.title || root._appName)
                    iconName: root._iconName
                    down: card.modelData.focused === true
                    onClicked: {
                        root.windowActivated(String(card.modelData.id || ""));
                        root.closeRequested();
                    }
                }

                Design.IconButton {
                    id: closeWindowBtn

                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: Design.Metrics.space4
                    opacity: thumb.hovered || hovered || activeFocus || thumb.visualFocus ? 1 : 0
                    iconName: "close"
                    iconSize: Design.Metrics.iconSmall
                    text: qsTr("Close %1").arg(String(card.modelData.title || root._appName))
                    onClicked: root.windowClosed(String(card.modelData.id || ""))
                }
            }
        }
    }

    Row {
        id: actionsRow

        spacing: Design.Metrics.space4

        readonly property var _actions: {
            const list = [
                {
                    "id": "new",
                    "icon": "plus",
                    "label": root._running ? qsTr("New window") : qsTr("Open")
                },
                {
                    "id": "pin",
                    "icon": "pin",
                    "label": root._pinned ? qsTr("Unpin") : qsTr("Pin")
                }
            ];
            if (root._running) {
                list.push({
                    "id": "quit",
                    "icon": "close",
                    "label": qsTr("Quit")
                });
            }
            return list;
        }

        KeyedRepeater {
            id: actions

            entries: actionsRow._actions
            subjectOf: root._subject

            T.AbstractButton {
                id: act
                Keys.forwardTo: Design.HeldKeys

                required property string key
                readonly property var modelData: actions.entryOf(key)

                implicitHeight: Design.Metrics.controlHeight
                implicitWidth: label.implicitWidth + Design.Metrics.iconSmall + Design.Metrics.space8 + 2 * Design.Metrics.space10
                hoverEnabled: true

                Accessible.role: Accessible.Button
                Accessible.name: String(modelData.label)

                onClicked: {
                    if (act.modelData.id === "new") {
                        root.newWindowRequested(root._appId);
                        root.closeRequested();
                    } else if (act.modelData.id === "pin") {
                        root.togglePinRequested(root._appId);
                    } else if (act.modelData.id === "quit") {
                        root.quitRequested(root._appId);
                        root.closeRequested();
                    }
                }

                background: Rectangle {
                    radius: Design.Metrics.radiusControl
                    color: act.hovered ? Design.Theme.hover : "transparent"

                    Design.FocusRing {
                        target: act
                        around: parent.radius
                    }
                }

                contentItem: Item {
                    Design.Icon {
                        id: glyph

                        x: Design.Metrics.space10
                        anchors.verticalCenter: parent.verticalCenter
                        name: String(act.modelData.icon)
                        size: Design.Metrics.iconSmall
                        color: Design.Theme.muted
                    }

                    Text {
                        id: label

                        anchors.left: glyph.right
                        anchors.leftMargin: Design.Metrics.space8
                        anchors.verticalCenter: parent.verticalCenter
                        text: String(act.modelData.label)
                        textFormat: Text.PlainText
                        color: Design.Theme.text
                        font.family: Design.Metrics.fontUi
                        font.pixelSize: Design.Metrics.textBody
                        font.weight: Design.Metrics.weightStrong
                    }
                }
            }
        }
    }
}
