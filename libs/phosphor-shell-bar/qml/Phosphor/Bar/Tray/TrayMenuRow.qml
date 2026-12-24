// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Widgets

// One entry of the menu of an app. It is not Phosphor.Design's ListRow, for
// the app sends its own pictures, shortcuts and choices.
T.AbstractButton {
    id: root

    // The picture of the app. With `mask` it has one color, which follows the
    // color scheme.
    property var picture
    property bool mask: false
    // The menu has a picture in some entry, so each name starts after it.
    property bool pictures: false
    property string shortcutText: ""
    property bool opens: false
    // "", "checkmark" or "radio". `state` is 1 for on, 0 for off and -1 for
    // a mix.
    property string toggle: ""
    property int toggleState: 0
    readonly property bool _on: toggle !== "" && toggleState !== 0

    width: parent ? parent.width : implicitWidth
    implicitHeight: Math.max(Design.Metrics.listRowHeight, label.implicitHeight + Design.Metrics.space16)
    opacity: enabled ? 1 : Design.Theme.disabled
    Accessible.name: text
    Accessible.description: [shortcutText, opens ? qsTr("Opens a menu") : ""].filter(part => part !== "").join(", ")
    Accessible.role: toggle === "radio" ? Accessible.RadioButton : toggle === "checkmark" ? Accessible.CheckBox : Accessible.MenuItem
    Accessible.checkable: toggle !== ""
    Accessible.checked: toggle !== "" && toggleState === 1
    Accessible.checkStateMixed: toggle !== "" && toggleState === -1
    // A held key presses one time.
    Keys.onReturnPressed: event => {
        if (!event.isAutoRepeat)
            clicked();
    }
    Keys.onEnterPressed: event => {
        if (!event.isAutoRepeat)
            clicked();
    }

    contentItem: Item {
        ThemeIcon {
            objectName: "trayMenuPicture"
            x: Design.Metrics.padRow
            anchors.verticalCenter: parent.verticalCenter
            width: Design.Metrics.iconSize
            height: width
            visible: status === ThemeIcon.Ready
            source: root.picture
            isMask: root.mask
            color: Design.Theme.text
        }

        DetailText {
            id: label

            anchors.left: parent.left
            anchors.leftMargin: Design.Metrics.padRow + (root.pictures ? Design.Metrics.iconSize + Design.Metrics.space12 : 0)
            anchors.right: trailing.left
            anchors.rightMargin: Design.Metrics.space8
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            color: root._on && root.toggle === "checkmark" ? Design.Theme.accent : Design.Theme.text
            size: Design.Metrics.textRow
            maximumLineCount: 3
            elide: Text.ElideRight
        }

        Row {
            id: trailing

            anchors.right: parent.right
            anchors.rightMargin: Design.Metrics.space10
            anchors.verticalCenter: parent.verticalCenter
            spacing: Design.Metrics.space10

            DetailText {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, 72)
                visible: text !== ""
                text: root.shortcutText
                muted: true
                size: Design.Metrics.textCaption
                font.family: Design.Metrics.fontMono
                wrapMode: Text.NoWrap
                elide: Text.ElideRight
            }

            Design.Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.opens || root.toggle === "checkmark" && root._on
                name: root.opens ? "chevronRight" : root.toggleState === 1 ? "check" : "minus"
                size: Design.Metrics.iconSmall
                color: root.opens ? Design.Theme.muted : Design.Theme.accent
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.toggle === "radio"
                width: Design.Metrics.space12
                height: width
                radius: width / 2
                color: "transparent"
                border.width: Design.Metrics.lineWidth
                border.color: root._on ? Design.Theme.accent : Design.Theme.muted

                Rectangle {
                    anchors.centerIn: parent
                    visible: root._on
                    width: Design.Metrics.space6
                    height: width
                    radius: width / 2
                    color: Design.Theme.accent
                }
            }
        }
    }

    background: Rectangle {
        radius: Design.Metrics.radiusControl + 2
        color: root.enabled && root.hovered ? Design.Theme.hover : "transparent"

        Behavior on color {
            Design.Tint {}
        }

        Design.FocusRing {
            target: root
            around: parent.radius
        }
    }
}
