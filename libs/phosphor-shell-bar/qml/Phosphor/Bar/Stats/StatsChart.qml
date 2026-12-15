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
    readonly property var paths: {
        if (!samples || samples.length === 0) {
            return {
                line: "",
                area: ""
            };
        }
        const ceiling = Math.max(1, maximum), h = Math.max(1, height - 4), w = Math.max(1, width);
        const lineParts = [];
        const areaParts = [];
        let segmentParts = [];
        let start = "";
        let last = "";
        for (let i = 0; i < samples.length; ++i) {
            const sample = samples[i];
            if (sample.value < 0) {
                if (segmentParts.length > 0) {
                    areaParts.push(segmentParts.join(""), " L ", last, " ", height, " L ", start, " ", height, " Z ");
                    segmentParts = [];
                }
                continue;
            }
            const x = (sample.x * w).toFixed(2);
            const y = (2 + h * (1 - Math.max(0, Math.min(1, sample.value / ceiling)))).toFixed(2);
            const command = (segmentParts.length > 0 ? " L " : " M ") + x + " " + y;
            if (segmentParts.length === 0)
                start = x;
            last = x;
            segmentParts.push(command);
            lineParts.push(command);
        }
        if (segmentParts.length > 0)
            areaParts.push(segmentParts.join(""), " L ", last, " ", height, " L ", start, " ", height, " Z ");
        return {
            line: lineParts.join(""),
            area: areaParts.join("")
        };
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
            strokeWidth: 0
            strokeColor: "transparent"
            fillColor: Qt.alpha(root.tint, 0.09)
            PathSvg {
                path: root.paths.area
            }
        }
        ShapePath {
            strokeColor: root.tint
            strokeWidth: root.grid ? 1.6 : 1.2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: root.paths.line
            }
        }
    }
}
