// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Widgets

// Overflow panel listing apps hidden behind AppStrip's "more" button with the
// same icons and running/focused/attention states.
Item {
    id: root

    property var hiddenApps: []
    property bool inDrawer: false

    signal appActivated(string appId, string windowId)
    signal appMenuRequested(string appId)
    signal closeRequested

    width: 240
    implicitWidth: 240
    implicitHeight: listCol.implicitHeight

    Column {
        id: listCol

        width: parent.width
        padding: Design.Metrics.space10
        spacing: Design.Metrics.space4

        KeyedRepeater {
            id: apps

            entries: root.hiddenApps
            // An app can have an entry for each of its windows, or one entry for all of them. The focus stays at the app
            // when this changes.
            successorOf: app => Array.from({
                    length: apps.count
                }, (_, i) => apps.itemAt(i)).find(row => row.appId === String(app.id || app.appId || "")) ?? null
            keyOf: app => JSON.stringify([app.id || app.appId, app.windowId])

            T.AbstractButton {
                id: rowBtn
                Keys.forwardTo: Design.HeldKeys

                required property string key
                readonly property var modelData: apps.entryOf(key)

                readonly property string appId: String(modelData.id || modelData.appId || "")
                readonly property bool running: modelData.running === true
                readonly property bool focused: modelData.focused === true
                readonly property bool attention: modelData.attention === true
                readonly property int badgeCount: modelData.count ?? 0

                width: listCol.width - 2 * listCol.padding
                implicitHeight: Design.Metrics.controlHeight + Design.Metrics.space4
                hoverEnabled: true

                Accessible.role: Accessible.Button
                Accessible.name: String(modelData.name || appId)

                onClicked: root.appActivated(rowBtn.appId, String(rowBtn.modelData.windowId || ""))

                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: root.appMenuRequested(rowBtn.appId)
                }

                background: Rectangle {
                    radius: Design.Metrics.radiusControl
                    color: rowBtn.focused ? Design.Theme.selected : rowBtn.hovered ? Design.Theme.hover : "transparent"

                    Design.FocusRing {
                        target: rowBtn
                        around: parent.radius
                    }
                }

                contentItem: Item {
                    Item {
                        id: iconWrap

                        readonly property var app: rowBtn.modelData

                        x: Design.Metrics.space8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 20
                        height: 20

                        AppStripIcon {
                            anchors.fill: parent
                        }
                    }

                    Text {
                        anchors.left: iconWrap.right
                        anchors.leftMargin: Design.Metrics.space10
                        anchors.right: stateTrail.left
                        anchors.rightMargin: Design.Metrics.space8
                        anchors.verticalCenter: parent.verticalCenter
                        text: String(rowBtn.modelData.name || rowBtn.appId)
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Design.Theme.text
                        font.family: Design.Metrics.fontUi
                        font.pixelSize: Design.Metrics.textBody
                        font.weight: Design.Metrics.weightStrong
                    }

                    Row {
                        id: stateTrail

                        anchors.right: parent.right
                        anchors.rightMargin: Design.Metrics.space8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Design.Metrics.space6

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: rowBtn.running
                            width: 6
                            height: 6
                            radius: 3
                            color: rowBtn.focused ? Design.Theme.accent : Design.Theme.muted
                        }

                        Design.Badge {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: rowBtn.attention || rowBtn.badgeCount > 0
                            count: rowBtn.badgeCount
                        }
                    }
                }
            }
        }
    }
}
