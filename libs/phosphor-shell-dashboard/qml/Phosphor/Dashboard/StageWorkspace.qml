// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Widgets

// A workspace at the side of the stage: the picture of its windows, and below it the name that the user
// gave it. `dropTarget` is the workspace that the window of a drag goes to.
Column {
    id: root

    property string name: ""
    // The name for a screen reader. Each workspace has one.
    property string label: ""
    property bool current: false
    property bool dropTarget: false
    property bool canRemove: false
    // A drag moves a window. The card then shows no pointer, and its button does nothing.
    property bool dragging: false
    // A finger gives no hover, so the button that removes the workspace shows after a touch.
    property bool touched: false
    // The time of the touch that made the button show. The next tap of a double tap can be on the button before the
    // user sees it, so it does nothing.
    property double _touchedAt: 0
    // The windows, as LayoutPreview takes them, and their number.
    property var windows: []
    property int windowCount: 0
    // The output for the live picture of the current workspace, or an empty text.
    property string screenName: ""
    property bool livePreview: true
    readonly property alias button: card

    signal clicked
    signal removeRequested

    onTouchedChanged: if (touched)
        _touchedAt = Date.now()

    spacing: Design.Metrics.space4

    T.AbstractButton {
        id: card

        width: root.width
        height: 82
        padding: Design.Metrics.space6
        hoverEnabled: true
        scale: down ? Design.Metrics.pressScale : 1
        onClicked: root.clicked()

        Accessible.name: [root.label, qsTr("%n window(s)", "", root.windowCount)].join(", ")
        Accessible.description: root.current ? qsTr("Current workspace") : qsTr("Goes to this workspace")
        Accessible.selected: root.current

        Behavior on scale {
            Design.SnapSpring {
                epsilon: 0.002
            }
        }

        Keys.onReturnPressed: event => {
            if (!event.isAutoRepeat)
                click();
        }
        Keys.onEnterPressed: event => {
            if (!event.isAutoRepeat)
                click();
        }

        contentItem: Item {
            Design.LayoutPreview {
                objectName: "stage-workspace-picture"
                anchors.fill: parent
                visible: !output.hasFrame
                Accessible.ignored: true
                windows: root.windows
                art: AppIcon {
                    source: parent.window?.source ?? ""
                }
            }

            RoundClip {
                anchors.fill: parent
                radius: Design.Metrics.radiusInner
                active: output.hasFrame

                WindowThumbnail {
                    id: output

                    objectName: "stage-workspace-output"
                    anchors.fill: parent
                    screenName: root.screenName
                    active: root.livePreview && screenName !== ""
                    visible: active
                    fillMode: WindowThumbnail.PreserveAspectCrop
                }
            }
        }

        background: Rectangle {
            radius: Design.Metrics.radiusCard
            // A click on the current workspace changes nothing, so it does not show the pointer.
            color: root.current ? Design.Theme.selected : card.enabled && card.hovered && !root.dragging ? Design.Theme.hover : Design.Theme.card
            border.width: root.dropTarget ? Design.Metrics.focusWidth : 0
            border.color: Design.Theme.accent

            Behavior on color {
                Design.Tint {}
            }

            Design.FocusRing {
                objectName: "stage-workspace-ring"
                target: card
                around: parent.radius
            }
        }

        T.AbstractButton {
            id: remove

            // The button covers a window of the picture, so it shows only for the pointer, the keyboard and a finger.
            readonly property bool shown: !root.dragging && (card.hovered || hovered || card.visualFocus || visualFocus || root.touched)
            // The first tap of a finger can be on the button before it shows. That tap is for the workspace.
            property bool _wasHidden: false

            objectName: "stage-remove-workspace"
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: Design.Metrics.space4
            width: Design.Metrics.targetMin
            height: Design.Metrics.targetMin
            visible: root.canRemove
            enabled: root.canRemove && !root.dragging
            hoverEnabled: true
            onPressed: _wasHidden = !shown
            onClicked: {
                const hidden = _wasHidden;
                _wasHidden = false;
                if (hidden) {
                    root.clicked();
                } else if (Date.now() - root._touchedAt > Application.styleHints.mouseDoubleClickInterval) {
                    root.removeRequested();
                }
            }

            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Remove %1").arg(root.label)
            // A screen reader knows the button also when it does not show.
            Accessible.onPressAction: if (enabled)
                root.removeRequested()

            Keys.onReturnPressed: event => {
                if (!event.isAutoRepeat)
                    click();
            }
            Keys.onEnterPressed: event => {
                if (!event.isAutoRepeat)
                    click();
            }

            // The button itself stays opaque, because a screen reader does not find an item with no opacity.
            contentItem: Item {
                objectName: "stage-remove-workspace-icon"
                opacity: remove.shown ? 1 : 0

                Design.Icon {
                    anchors.centerIn: parent
                    name: "close"
                    size: Design.Metrics.space12
                    color: remove.enabled && (remove.hovered || remove.down) ? Design.Theme.danger : Design.Theme.muted
                }
            }

            background: Rectangle {
                opacity: remove.shown ? 1 : 0
                radius: Design.Metrics.radiusControl
                color: remove.enabled && (remove.hovered || remove.down) ? Qt.tint(Design.Theme.surface, Design.Theme.tint(Design.Theme.danger, 0.22)) : Design.Theme.surface

                Behavior on color {
                    Design.Tint {}
                }

                Design.FocusRing {
                    target: remove
                    around: parent.radius
                }
            }
        }
    }

    Text {
        objectName: "stage-workspace-name"
        visible: root.name !== ""
        width: root.width
        horizontalAlignment: Text.AlignHCenter
        text: root.name
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: root.current ? Design.Theme.text : Design.Theme.muted
        font.family: Design.Metrics.fontUi
        font.pixelSize: Design.Metrics.textCaption
        font.weight: root.current ? Design.Metrics.weightStrong : Design.Metrics.weightBody
    }
}
