// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The volume of one node: the slider of the shell and a mute button. An item
// that you put in it is at the right of the mute button.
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
        width: parent.width - trailing.width - Design.Metrics.space4
        iconName: root.muted ? root.mutedIcon : root.icon
        label: root.label
        from: 0
        to: 1
        stepSize: 0.01
        value: root.volume
        enabled: root.node !== null && root.node.volumes.length > 0
        Accessible.name: root.name
        Accessible.description: qsTr("%1%").arg(Math.round(root.volume * 100))
        onMoved: root.node.setVolumeLevel(Math.max(0, Math.min(1, value)))
    }

    Row {
        id: trailing

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter

        Design.IconButton {
            objectName: "detailVolumeMute"
            iconName: root.muted ? root.mutedIcon : root.icon
            text: root.muted ? qsTr("Unmute %1").arg(root.name) : qsTr("Mute %1").arg(root.name)
            color: root.muted ? Design.Theme.danger : hovered ? Design.Theme.text : Design.Theme.muted
            enabled: root.node !== null
            Accessible.checkable: true
            Accessible.checked: root.muted
            onClicked: root.node.setMuted(!root.muted)
        }
    }
}
