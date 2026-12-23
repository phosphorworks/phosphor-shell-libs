// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Shapes
import Phosphor.Shell
import Phosphor.Theme

Item {
    id: root
    property string metric: "cpu"
    property int minutes: 1
    property real maximum: 100
    property color tint: Appearance.stops[0]
    property bool grid: true
    readonly property int revision: SystemStats.revision
    readonly property var samples: {
        if (!root.visible)
            return [];
        void revision;
        return SystemStats.history(metric, minutes);
    }
    // The line, with a gap where the computer had no reading.
    readonly property string path: {
        if (!samples || samples.length === 0) {
            return "";
        }
        const ceiling = Math.max(1, maximum), h = Math.max(1, height - 4), w = Math.max(1, width);
        const parts = [];
        let drawing = false;
        for (let i = 0; i < samples.length; ++i) {
            const sample = samples[i];
            if (sample.value < 0) {
                drawing = false;
                continue;
            }
            const x = (sample.x * w).toFixed(2);
            const y = (2 + h * (1 - Math.max(0, Math.min(1, sample.value / ceiling)))).toFixed(2);
            parts.push((drawing ? " L " : " M ") + x + " " + y);
            drawing = true;
        }
        return parts.join("");
    }
    Accessible.ignored: true
    Repeater {
        model: root.grid ? 3 : 0
        Rectangle {
            required property int index
            x: 0
            y: 2 + index * (root.height - 4) / 2
            width: root.width
            height: 1
            color: Appearance.outline
        }
    }
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: root.tint
            strokeWidth: 1.6
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: root.path
            }
        }
    }
}
