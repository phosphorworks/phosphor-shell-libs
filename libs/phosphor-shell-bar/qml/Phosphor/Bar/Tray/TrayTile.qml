// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

// One cell of the tray grid: the icon of an app and its name. With `more`
// above 0, the cell stands for that number of other apps.
T.AbstractButton {
    id: root

    property var entry: ({})
    property int more: 0
    property bool attention: !!entry.attention
    signal contextRequested
    signal secondaryRequested

    implicitWidth: 92
    implicitHeight: Math.round(76 * Math.max(1, Appearance.textScale))
    scale: down ? Design.Metrics.pressScale : 1
    objectName: more > 0 ? "trayMore" : "trayApp-" + entry.preferenceKey
    Accessible.name: more > 0 ? qsTr("%1 more apps").arg(more) : TrayModel.title(entry)
    Accessible.description: more > 0 ? (attention ? qsTr("Needs attention") : "") : TrayModel.status(entry)
    // A held key presses one time.
    Keys.onReturnPressed: event => {
        if (!event.isAutoRepeat)
            clicked();
    }
    Keys.onEnterPressed: event => {
        if (!event.isAutoRepeat)
            clicked();
    }
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Menu || event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier) {
            root.contextRequested();
            event.accepted = true;
        }
    }

    Behavior on scale {
        Design.SnapSpring {
            epsilon: 0.002
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: root.contextRequested()
    }
    TapHandler {
        acceptedButtons: Qt.MiddleButton
        onTapped: root.secondaryRequested()
    }

    PlainToolTip {
        shown: root.hovered
        text: root.more > 0 ? "" : TrayModel.title(root.entry) + "\n" + TrayModel.status(root.entry)
    }

    contentItem: Item {
        Item {
            id: glyph

            anchors.horizontalCenter: parent.horizontalCenter
            y: Design.Metrics.space12
            width: Design.Metrics.iconLarge
            height: width

            TrayIcon {
                anchors.fill: parent
                visible: root.more === 0
                entry: root.entry
                indicator: false
                tint: Design.Theme.text
            }
            Design.Icon {
                anchors.fill: parent
                visible: root.more > 0
                name: "chevronDown"
                size: Design.Metrics.iconLarge
                color: Design.Theme.muted
            }
        }

        Design.Badge {
            objectName: "trayBadge"
            anchors.left: glyph.right
            anchors.leftMargin: -Design.Metrics.space4
            anchors.top: glyph.top
            anchors.topMargin: -Design.Metrics.space2
            shown: root.attention
        }

        DetailText {
            anchors.top: glyph.bottom
            anchors.topMargin: Design.Metrics.space8
            x: Design.Metrics.space4
            width: parent.width - Design.Metrics.space8
            horizontalAlignment: Text.AlignHCenter
            text: root.more > 0 ? qsTr("%1 more").arg(root.more) : TrayModel.title(root.entry)
            muted: true
            size: Design.Metrics.textCaption
            maximumLineCount: 1
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
        }
    }

    background: Rectangle {
        radius: Design.Metrics.radiusCard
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
