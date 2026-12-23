// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Effects
import Phosphor.Design as Design
import Phosphor.Theme

QuickDetailFrame {
    id: root
    property string screenName: ""
    // The picture that the shell shows when the user has chosen none.
    property url defaultImage: ""
    signal appearanceRequested(string page)
    title: i18n("Wallpaper")
    readonly property var assignments: AppearanceStore.values.wallpapers
    readonly property var assignment: assignments[screenName] || assignments[""] || ({})
    readonly property string imagePath: assignment.path || ""
    readonly property string imageName: imagePath ? imagePath.split("/").pop() : i18n("Default picture")
    readonly property url imageUrl: imagePath ? "file://" + imagePath.split("/").map(part => encodeURIComponent(part)).join("/") : defaultImage
    readonly property string fit: assignment.fit || "fill"
    PanelMessage {
        objectName: "wallpaperPreviewNotice"
        text: AppearanceStore.editing ? i18n("Appearance is open. Apply the preview there to save it.") : ""
    }
    PanelCard {
        spacing: Design.Metrics.space10
        title: root.imageName
        description: root.screenName && root.assignments[root.screenName] ? i18n("Wallpaper on %1").arg(root.screenName) : ""
        Rectangle {
            width: parent.width
            height: Math.round(width * 9 / 16)
            radius: Design.Metrics.radiusControl
            color: Design.Theme.field
            Image {
                id: preview
                objectName: "wallpaperPreview"
                anchors.fill: parent
                source: root.imageUrl
                sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
                sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
                asynchronous: true
                fillMode: root.fit === "fit" ? Image.PreserveAspectFit : root.fit === "stretch" ? Image.Stretch : root.fit === "center" ? Image.Pad : Image.PreserveAspectCrop
                clip: true
                // The software renderer has no effects. It shows square corners.
                layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: corners
                    // Keeps the full radius with a smooth edge.
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1
                }
                Accessible.role: Accessible.Graphic
                Accessible.name: i18n("Current wallpaper preview")
            }
            Item {
                id: corners
                anchors.fill: parent
                layer.enabled: true
                visible: false
                Rectangle {
                    anchors.fill: parent
                    radius: Design.Metrics.radiusControl
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: Design.Metrics.radiusControl
                color: "transparent"
                border.width: Design.Metrics.lineWidth
                border.color: Design.Theme.line
            }
            Column {
                objectName: "wallpaperMissing"
                anchors.centerIn: parent
                width: parent.width - 2 * Design.Metrics.pad
                visible: String(root.imageUrl) === "" || preview.status === Image.Error
                spacing: Design.Metrics.space8
                Design.Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "image"
                    size: Design.Metrics.iconLarge
                    color: Design.Theme.muted
                }
                DetailText {
                    width: parent.width
                    // A picture that is gone is a problem. No picture is not.
                    visible: root.imagePath !== ""
                    text: i18n("This picture is not there now.")
                    horizontalAlignment: Text.AlignHCenter
                    muted: true
                }
            }
        }
        Design.PushButton {
            objectName: "chooseWallpaper"
            text: i18n("Choose wallpaper")
            highlighted: true
            onClicked: root.appearanceRequested("wallpaper")
        }
    }
    Column {
        width: parent.width
        PanelRow {
            objectName: "wallpaperDisplays"
            text: i18n("Display wallpapers")
            icon: "screen"
            onClicked: root.appearanceRequested("wallpaper")
        }
        PanelRow {
            objectName: "wallpaperStyle"
            text: i18n("Style settings")
            icon: "palette"
            onClicked: root.appearanceRequested("style")
        }
    }
}
