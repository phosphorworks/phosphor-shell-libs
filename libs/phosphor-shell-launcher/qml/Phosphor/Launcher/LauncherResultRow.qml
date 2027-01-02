// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Phosphor.Design as Design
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
    property bool current: false
    readonly property bool isEmoji: providerId === "emoji"
    readonly property bool isAppIcon: !isEmoji && (providerId === "apps" || providerId === "windows")
    // The name has a muted text beside it: the short code of an emoji, or the size of a copied picture.
    readonly property bool hasDetail: isEmoji || (providerId === "clipboard" && subtitle !== "")
    signal clicked
    // A right-click, at the position in the row.
    signal menuRequested(position: point)
    // The kind of the result at the end of the row. An app has none.
    readonly property string kind: providerId === "apps" ? "" : providerId === "windows" ? qsTr("Window") : providerId === "shell-actions" ? qsTr("Action") : isEmoji ? qsTr("Emoji") : providerName
    implicitHeight: Design.Metrics.listRowHeight
    Accessible.role: Accessible.ListItem
    Accessible.name: root.subtitle.length ? qsTr("%1, %2").arg(root.title).arg(root.subtitle) : root.title
    Accessible.selected: current
    Accessible.onPressAction: root.clicked()

    Rectangle {
        anchors.fill: parent
        radius: Design.Metrics.radiusControl
        color: root.current ? Design.Theme.selected : hover.hovered ? Design.Theme.hover : "transparent"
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
        onTapped: point => root.menuRequested(point.position)
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Design.Metrics.padRow
        anchors.rightMargin: Design.Metrics.padRow
        spacing: Design.Metrics.iconGap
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
                color: root.current ? Design.Theme.accent : Design.Theme.muted
                isMask: true
            }
        }
        Text {
            // No weight: an emoji has none.
            visible: root.isEmoji
            Layout.preferredWidth: 20
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: root.iconName
            renderType: Text.NativeRendering
            font.family: Design.Metrics.fontUi
            font.pixelSize: Math.round(18 * Design.Metrics.textScale)
        }
        Text {
            objectName: "resultTitle"
            visible: !root.hasDetail
            Layout.fillWidth: true
            text: root.title
            textFormat: Text.PlainText
            color: Design.Theme.text
            font.family: Design.Metrics.fontUi
            font.pixelSize: Design.Metrics.textRow
            font.weight: Design.Metrics.weightStrong
            elide: Text.ElideRight
        }
        // The name takes the width that it needs, and the detail the rest.
        Item {
            visible: root.hasDetail
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(detailedName.implicitHeight, detailText.implicitHeight)
            Text {
                id: detailedName
                objectName: "detailedName"
                width: Math.min(implicitWidth, parent.width)
                anchors.verticalCenter: parent.verticalCenter
                text: root.title
                textFormat: Text.PlainText
                color: Design.Theme.text
                font.family: Design.Metrics.fontUi
                font.pixelSize: Design.Metrics.textRow
                font.weight: Design.Metrics.weightStrong
                elide: Text.ElideRight
            }
            Text {
                id: detailText
                objectName: "detail"
                anchors.left: detailedName.right
                anchors.leftMargin: Design.Metrics.space8
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: root.subtitle.length > 0
                text: root.subtitle
                textFormat: Text.PlainText
                color: Design.Theme.muted
                font.family: Design.Metrics.fontMono
                font.pixelSize: Design.Metrics.textLabel
                font.weight: Design.Metrics.weightBody
                elide: Text.ElideRight
            }
        }
        Text {
            objectName: "resultKind"
            visible: text !== ""
            text: root.kind
            textFormat: Text.PlainText
            color: Design.Theme.muted
            font.family: Design.Metrics.fontUi
            font.pixelSize: Design.Metrics.textLabel
            font.weight: Design.Metrics.weightBody
        }
        Design.Keycap {
            objectName: "resultKey"
            visible: root.current
            text: "↵"
        }
    }
}
