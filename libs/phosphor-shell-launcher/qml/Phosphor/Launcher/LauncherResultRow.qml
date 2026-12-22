// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Phosphor.Theme
import Phosphor.Widgets

Item {
    id: root
    required property int index
    required property string title
    required property string subtitle
    required property string iconName
    required property string primaryActionLabel
    required property string alternateActionLabel
    required property bool hasAlternateAction
    property string resultId: ""
    property string providerId: ""
    property string providerName: ""
    property var catalog: null
    property bool current: false
    property bool compact: false
    readonly property bool isEmoji: providerId === "emoji"
    readonly property bool isAppIcon: !isEmoji && (providerId === "apps" || providerId === "windows")
    signal clicked
    implicitHeight: compact ? 53 : 59
    Accessible.role: Accessible.ListItem
    Accessible.name: root.subtitle.length ? qsTr("%1, %2").arg(root.title).arg(root.subtitle) : root.title
    Accessible.selected: current
    Accessible.onPressAction: root.clicked()

    Rectangle {
        anchors.fill: parent
        radius: Math.min(9, Appearance.radius)
        color: root.current ? Qt.tint(Appearance.recess, Qt.alpha(Appearance.accent, 0.18)) : hover.hovered ? Appearance.card : "transparent"
    }
    Rectangle {
        visible: root.current
        width: 2
        height: parent.height - 8
        y: 4
        radius: 1
        color: Appearance.text
    }
    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        onTapped: root.clicked()
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        enabled: root.catalog !== null && root.providerId === "apps"
        onTapped: pinMenu.popup()
    }
    Menu {
        id: pinMenu
        MenuItem {
            text: root.catalog && root.catalog.isPinned(root.resultId) ? qsTr("Unpin from launcher") : qsTr("Pin to launcher")
            onTriggered: root.catalog.togglePinned(root.resultId)
        }
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: root.compact ? 10 : 14
        anchors.rightMargin: root.compact ? 10 : 14
        spacing: 14
        Item {
            visible: !root.isEmoji
            Layout.preferredWidth: 20
            Layout.preferredHeight: 20

            LauncherAppIcon {
                anchors.fill: parent
                visible: root.isAppIcon
                iconName: root.isAppIcon ? root.iconName : ""
                isWindow: root.providerId === "windows"
                fallbackSize: 18
            }

            ShellIcon {
                objectName: "launcherActionIcon"
                anchors.centerIn: parent
                width: 18
                height: 18
                visible: !root.isEmoji && !root.isAppIcon
                source: !root.isEmoji && !root.isAppIcon ? root.iconName : ""
                color: Appearance.accent
                isMask: true
            }
        }
        Text {
            visible: root.isEmoji
            Layout.preferredWidth: 20
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: root.iconName
            renderType: Text.NativeRendering
            font.family: Tokens.font_family_ui
            font.pixelSize: Math.round(18 * Appearance.textScale)
        }
        ColumnLayout {
            visible: !root.isEmoji
            Layout.fillWidth: true
            spacing: 1
            Text {
                Layout.fillWidth: true
                text: root.title
                textFormat: Text.PlainText
                color: Appearance.text
                font.family: Tokens.font_family_ui
                font.pixelSize: Math.round((12) * Appearance.textScale)
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                visible: root.subtitle.length > 0
                text: root.subtitle
                textFormat: Text.PlainText
                color: Appearance.muted
                font.family: Tokens.font_family_ui
                font.pixelSize: Math.round((10) * Appearance.textScale)
                elide: Text.ElideRight
            }
        }
        // The name takes the width that it needs, and the short code the rest.
        Item {
            visible: root.isEmoji
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(emojiName.implicitHeight, emojiCode.implicitHeight)
            Text {
                id: emojiName
                objectName: "emojiName"
                width: Math.min(implicitWidth, parent.width)
                anchors.verticalCenter: parent.verticalCenter
                text: root.title
                textFormat: Text.PlainText
                color: Appearance.text
                font.family: Tokens.font_family_ui
                font.pixelSize: Math.round((12) * Appearance.textScale)
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Text {
                id: emojiCode
                anchors.left: emojiName.right
                anchors.leftMargin: Tokens.spacing_s
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: root.subtitle.length > 0
                text: root.subtitle
                textFormat: Text.PlainText
                color: Appearance.muted
                font.family: Tokens.font_family_mono
                font.pixelSize: Math.round((10) * Appearance.textScale)
                elide: Text.ElideRight
            }
        }
        Text {
            visible: root.isEmoji
            text: root.providerName.length > 0 ? root.providerName : qsTr("Emoji")
            textFormat: Text.PlainText
            color: Appearance.muted
            font.family: Tokens.font_family_ui
            font.pixelSize: Math.round((10) * Appearance.textScale)
        }
        Keycap {
            visible: root.current
            text: "↵"
        }
    }
}
