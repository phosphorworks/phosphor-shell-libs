// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Widgets as Widgets

// The screens in their positions, each with its picture. The user selects the screen that gets the
// next picture. The link gives each screen the same picture.
Row {
    id: root
    // Each screen is { value, x, y, width, height }.
    property var screens: []
    property bool linked: true
    property string current: ""
    property Component fallback: null
    // A function that gives the path of the picture of a screen.
    property var pictureOf: name => ""
    signal linkToggled
    signal picked(string name)
    readonly property rect _bounds: {
        const left = Math.min(...screens.map(screen => screen.x)), top = Math.min(...screens.map(screen => screen.y));
        const right = Math.max(...screens.map(screen => screen.x + screen.width)), bottom = Math.max(...screens.map(screen => screen.y + screen.height));
        return screens.length > 0 ? Qt.rect(left, top, right - left, bottom - top) : Qt.rect(0, 0, 1, 1);
    }
    readonly property real _scale: (height - 2 * Design.Metrics.space4) / Math.max(1, _bounds.height)
    height: Design.Metrics.fieldHeight
    spacing: Design.Metrics.space4
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Screen")

    Design.IconButton {
        objectName: "linkScreens"
        anchors.verticalCenter: parent.verticalCenter
        iconName: "link"
        text: qsTr("The same picture on each screen")
        color: root.linked ? Design.Theme.accent : enabled && hovered ? Design.Theme.text : Design.Theme.muted
        Accessible.checkable: true
        Accessible.checked: root.linked
        LookTip {}
        onClicked: root.linkToggled()
    }
    Item {
        width: Math.ceil(root._bounds.width * root._scale) + root.screens.length * 2 * Design.Metrics.space4
        height: parent.height
        Rectangle {
            anchors.fill: parent
            visible: root.linked
            radius: Design.Metrics.radiusControl
            color: Design.Theme.selected
        }
        Widgets.KeyedRepeater {
            id: targets
            entries: root.screens
            keyOf: screen => screen.value
            T.AbstractButton {
                id: target
                Keys.forwardTo: Design.HeldKeys
                required property string key
                required property int index
                readonly property var modelData: targets.entryOf(key)
                readonly property bool isCurrent: !root.linked && root.current === modelData.value
                objectName: "screen-" + modelData.value
                x: Math.round((modelData.x - root._bounds.x) * root._scale) + index * 2 * Design.Metrics.space4
                width: Math.round(modelData.width * root._scale) + 2 * Design.Metrics.space4
                height: parent.height
                hoverEnabled: true
                Accessible.role: Accessible.RadioButton
                Accessible.checkable: true
                Accessible.checked: isCurrent
                Accessible.name: modelData.value
                LookTip {
                    text: modelData.value
                }
                onClicked: root.picked(modelData.value)
                background: Rectangle {
                    radius: Design.Metrics.radiusControl
                    color: target.isCurrent ? Design.Theme.selected : target.enabled && target.hovered ? Design.Theme.hover : "transparent"
                    Design.FocusRing {
                        target: target
                        around: parent.radius
                    }
                }
                contentItem: Item {
                    LookImage {
                        x: Design.Metrics.space4
                        y: Math.round(Design.Metrics.space4 + (target.modelData.y - root._bounds.y) * root._scale)
                        width: parent.width - 2 * Design.Metrics.space4
                        height: Math.round(target.modelData.height * root._scale)
                        radius: Design.Metrics.radiusInner
                        path: root.pictureOf(target.modelData.value)
                        fallback: root.fallback
                        decodeWidth: 160
                    }
                }
            }
        }
    }
}
