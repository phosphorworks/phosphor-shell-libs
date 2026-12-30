// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Widgets
import Phosphor.Service.PipeWire

// The volume of one node: the slider of the shell, whose icon is the mute button.
// An item that you put in it is at the right of the slider.
Item {
    id: root

    property var node: null
    // The name of the node for a screen reader. `label` also draws it.
    property string name: ""
    property string label: ""
    property string icon: "volume"
    property string mutedIcon: "volumeMute"
    readonly property Item control: slider
    default property alias buttons: trailing.data
    readonly property real volume: node ? Math.max(0, Math.min(1, node.volumeLevel)) : 0
    readonly property bool muted: node ? node.muted : false

    width: parent ? parent.width : 0
    implicitHeight: slider.implicitHeight
    opacity: slider.enabled ? 1 : Design.Theme.disabled

    Design.BigSlider {
        id: slider

        objectName: "detailVolumeSlider"
        // An anchor and no `x`: in a right-to-left layout the buttons are at the left.
        anchors.left: parent.left
        width: parent.width - (trailing.width > 0 ? trailing.width + Design.Metrics.space4 : 0)
        iconName: root.muted ? root.mutedIcon : root.icon
        label: root.label
        from: 0
        to: 1
        stepSize: 0.01
        enabled: root.node !== null && root.node.volumes.length > 0
        Accessible.name: root.name
        Accessible.description: qsTr("%1%").arg(Math.round(value * 100))

        Connections {
            target: root.node
            ignoreUnknownSignals: true
            function onWriteFailed(): void {
                link.refuse();
            }
        }
        // The daemon reports a refusal as an error of the connection.
        Connections {
            target: PipeWireHost
            function onError(): void {
                link.refuse();
            }
        }

        SliderLink {
            id: link

            slider: slider
            host: root.volume
            subject: root.node
            tolerance: 0.005
            onAsked: value => root.node.setVolumeLevel(value)
        }
    }

    // The icon of the slider is the mute button. The slider draws the icon.
    T.AbstractButton {
        id: mute
        Keys.forwardTo: Design.HeldKeys

        objectName: "detailVolumeMute"
        x: slider.x
        // The fill of the slider has at least this width.
        width: 46
        height: parent.height
        enabled: root.node !== null
        Accessible.name: root.muted ? qsTr("Unmute %1").arg(root.name) : qsTr("Mute %1").arg(root.name)
        Accessible.checkable: true
        Accessible.checked: root.muted
        onClicked: root.node.setMuted(!root.muted)

        background: Item {
            Rectangle {
                anchors.fill: parent
                anchors.margins: Design.Metrics.space4
                radius: Design.Metrics.radiusControl - 2
                color: Design.Theme.ink
                opacity: mute.down ? 0.24 : mute.enabled && mute.hovered ? 0.14 : 0
            }
            Rectangle {
                // The ring of the design is outside its control. This control
                // is on the accent, so the ring is inside, in the icon color.
                objectName: "detailVolumeMuteRing"
                anchors.fill: parent
                anchors.margins: Design.Metrics.space4
                radius: Design.Metrics.radiusControl - 2
                color: "transparent"
                border.width: Design.Metrics.focusWidth
                border.color: Design.Theme.ink
                visible: mute.visualFocus
            }
        }
    }

    Row {
        id: trailing

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
    }
}
