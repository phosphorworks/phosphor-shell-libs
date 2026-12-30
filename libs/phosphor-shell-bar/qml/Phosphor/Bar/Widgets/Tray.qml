// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls.Basic
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

BarWidget {
    id: root
    signal activated
    property real railT: 0.8
    property bool expanded: false
    property real maximumWidth: 10000
    // The button of the panel, with no icon beside it.
    readonly property real minimumWidth: available ? overflow.implicitWidth : 0
    property string requestedMenuKey: ""
    property Item requestAnchor: null
    // The focus reason for the panel that the last press opens. The panel
    // takes it, because the host can open the next one with no press.
    property int openReason: Qt.OtherFocusReason
    readonly property int capacity: Math.max(0, Math.min(Appearance.settings.trayLimit, Math.floor((maximumWidth - overflow.implicitWidth) / (29 + icons.spacing))))
    readonly property var shownItems: TrayModel.barItems.slice(0, capacity)
    // An app that needs attention and that only the panel shows. An app that the
    // user always hides stays private.
    readonly property bool hiddenAttention: TrayModel.items.some(entry => entry.attention && entry.visibility !== "hidden" && !root.shownItems.some(shown => shown.instanceKey === entry.instanceKey))
    // No app, no chip.
    available: TrayModel.items.length > 0
    contentWidth: icons.implicitWidth
    contentHeight: overflow.implicitHeight
    function menu(entry, anchor: Item): void {
        // First, because an open panel reads it when the key changes.
        openReason = watch.reason;
        requestedMenuKey = entry.instanceKey;
        requestAnchor = anchor;
        activated();
    }
    Row {
        id: icons
        anchors.verticalCenter: parent.verticalCenter
        spacing: Design.Metrics.space2
        KeyedRepeater {
            id: buttons
            entries: root.shownItems
            keyOf: entry => entry.instanceKey
            fallback: overflow
            delegate: AbstractButton {
                id: appButton
                Keys.forwardTo: Design.HeldKeys
                required property string key
                readonly property var modelData: buttons.entryOf(key)
                width: 29
                height: overflow.implicitHeight
                Accessible.name: TrayModel.title(modelData)
                Accessible.description: TrayModel.status(modelData)
                background: Rectangle {
                    radius: Design.Metrics.radiusControl
                    color: appButton.enabled && appButton.hovered ? Design.Theme.hover : "transparent"
                    FocusRing {
                        control: appButton
                        controlRadius: parent.radius
                    }
                }
                contentItem: Item {
                    TrayIcon {
                        anchors.centerIn: parent
                        width: 17
                        height: 17
                        entry: appButton.modelData
                    }
                }
                onClicked: {
                    if (modelData.itemIsMenu)
                        root.menu(modelData, appButton);
                    else
                        TrayModel.primary(modelData, mapToGlobal(width / 2, height / 2), appButton.Window.window);
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: root.menu(appButton.modelData, appButton)
                }
                TapHandler {
                    acceptedButtons: Qt.MiddleButton
                    onTapped: TrayModel.secondary(appButton.modelData, appButton.mapToGlobal(appButton.width / 2, appButton.height / 2), appButton.Window.window)
                }
                WheelHandler {
                    onWheel: event => {
                        if (!appButton.modelData.item)
                            return;
                        if (event.angleDelta.y)
                            appButton.modelData.item.scroll(event.angleDelta.y, "vertical");
                        if (event.angleDelta.x)
                            appButton.modelData.item.scroll(event.angleDelta.x, "horizontal");
                        event.accepted = true;
                    }
                }
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Menu || event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier) {
                        root.menu(modelData, appButton);
                        event.accepted = true;
                    }
                }
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()

                BarTip {
                    parent: appButton
                    shown: appButton.hovered
                    text: TrayModel.title(appButton.modelData) + "\n" + TrayModel.status(appButton.modelData)
                }
            }
        }
        Design.BarChip {
            id: overflow
            objectName: "trayOverflow"
            text: root.hiddenAttention ? qsTr("Background apps, an app needs attention") : qsTr("Background apps")
            icons: ["tray"]
            alert: root.hiddenAttention
            active: root.expanded
            onClicked: {
                root.openReason = watch.reason;
                root.requestedMenuKey = "";
                root.requestAnchor = overflow;
                root.activated();
            }
        }
    }
    BarTip {
        parent: overflow
        shown: overflow.hovered && !root.expanded
        text: overflow.text
    }
    PointerWatch {
        id: watch
    }
}
