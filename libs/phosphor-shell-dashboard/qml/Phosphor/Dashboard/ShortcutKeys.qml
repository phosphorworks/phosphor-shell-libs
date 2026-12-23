// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

Item {
    id: root
    property var bindings: []
    property color keyColor: Design.Theme.text
    readonly property real keyHeight: Math.max(22, metrics.height + 6)
    readonly property real naturalWidth: bindings.reduce((sum, binding, index) => sum + chordWidth(binding, index) + (index ? 6 : 0), 0)
    implicitWidth: naturalWidth
    implicitHeight: chords.implicitHeight
    Accessible.ignored: true
    function chordWidth(parts, index) {
        // advanceWidth() alone does not subscribe a binding to font changes.
        // Keep both chord and total widths in step with live text scaling.
        if (metrics.font.pixelSize <= 0)
            return 0;
        return parts.reduce((sum, part) => sum + Math.max(22, metrics.advanceWidth(part) + 14) + Design.Metrics.space4, index ? metrics.advanceWidth(qsTr("or")) + 7 : 0);
    }
    FontMetrics {
        id: metrics
        font.family: Design.Metrics.fontMono
        font.pixelSize: Math.round(Design.Metrics.textCaption * Appearance.textScale)
    }
    Flow {
        id: chords
        width: root.width
        spacing: 6
        Repeater {
            model: root.bindings
            delegate: Flow {
                id: chord
                required property var modelData
                required property int index
                width: Math.min(root.width, root.chordWidth(modelData, index))
                height: childrenRect.height
                spacing: Design.Metrics.space4
                ShortcutText {
                    visible: chord.index > 0
                    width: visible ? implicitWidth + 4 : 0
                    height: root.keyHeight
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("or")
                    muted: true
                    size: Design.Metrics.textCaption
                }
                Repeater {
                    model: chord.modelData
                    delegate: Rectangle {
                        required property string modelData
                        width: Math.min(chord.width, Math.max(22, keyLabel.implicitWidth + 14))
                        height: root.keyHeight
                        radius: Design.Metrics.radiusInner
                        color: Design.Theme.track
                        Text {
                            id: keyLabel
                            anchors.fill: parent
                            anchors.margins: 3
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            text: parent.modelData
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font: metrics.font
                            color: root.keyColor
                        }
                    }
                }
            }
        }
    }
}
