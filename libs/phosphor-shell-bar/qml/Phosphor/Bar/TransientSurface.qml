// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import Phosphor.Design as Design
import Phosphor.Shell
import Phosphor.Theme

// The surface of the transient panels of a bar, the OSD and the arrival toast,
// while a window covers the band.
//
// The surface is on the Overlay layer, above fullscreen windows. It reserves
// no space, takes no keyboard focus, and takes the pointer only on the card of
// a toast. It has a layer surface only while it shows something. The panel has
// a complete shape of its own, at the edge where the band rests.
//
// While the band is on screen, the bar shows these panels in its drawer. The
// panel is then one shape with the band, and only one surface can draw it: the
// compositor shows two surfaces in different frames, so the content would run
// ahead of the glass while the shape moves.
//
// A host makes one TransientSurface for each BarHost, on the same output, and
// sets `bar` and `BarHost.covered`. BarHost puts the content in `contentHost`.
PanelWindow {
    id: panel

    // The bar whose transient panels this surface shows.
    property BarHost bar: null
    // The distance of the panel from the screen edge.
    property real edgeOffset: Appearance.barOffset

    // The parent of the content that BarHost creates.
    readonly property Item contentHost: host
    // The height of the shape that this surface draws, from 0 to the height of
    // the content. BarHost keeps the content until the shape has closed.
    readonly property real bodyHeight: Math.max(0, glass._h)
    // The shape, for the blur of the compositor.
    readonly property rect glassRect: glass._shown ? Qt.rect(Math.round(glass.x), Math.round(glass.y), Math.round(glass.width), Math.round(glass.height)) : Qt.rect(0, 0, 0, 0)
    readonly property real glassRadius: glass.radius

    // A transient panel is open on this surface.
    readonly property bool _open: panel.bar !== null && panel.bar.transientApart
    edge: Appearance.bottom ? PanelWindow.Bottom : PanelWindow.Top
    alignment: PanelWindow.Fill
    panelLayer: PanelWindow.LayerOverlay
    exclusiveZoneEnabled: false
    keyboardFocus: PanelWindow.None
    thickness: Tokens.bar_thickness
    // The room for the content below the band. A surface as high as the output
    // costs video memory and keeps a fullscreen window from direct scanout.
    shadowSize: 480
    mapped: host.children.length > 0 || panel.bodyHeight > 0.5
    inputRegion: {
        if (!panel._open || !panel.bar.transientInteractive)
            return [];
        const r = panel._target;
        if (r.width <= 0 || r.height <= 0)
            return [];
        return [r];
    }

    // The rectangle of the open panel in this surface, at the end of its
    // motion.
    readonly property rect _target: {
        if (panel.bar === null)
            return Qt.rect(0, 0, 0, 0);
        const r = panel.bar.drawerRect;
        if (r.width <= 0 || r.height <= 0)
            return Qt.rect(0, 0, 0, 0);
        return Qt.rect(r.x, Appearance.bottom ? panel.height - panel.edgeOffset - r.height : panel.edgeOffset, r.width, r.height);
    }

    Binding {
        target: panel.bar
        property: "transientSurface"
        value: panel
        when: panel.bar !== null
    }

    // The shape of a panel with no band to join. It has the glass, the rim and
    // the motion of the drawer of Design.ShellBody.
    Item {
        id: glass

        property real _x: 0
        property real _w: 0
        property real _h: 0
        property bool _jump: false
        readonly property bool _shown: _h > 0.5 && _w > 2 * Design.Metrics.rimWidth
        // The brightness of the rim, from 0 to 1.
        property real energy: 0
        // The target of the last open, for the close.
        property rect _last: Qt.rect(0, 0, 0, 0)
        readonly property real radius: Math.min(Design.Metrics.radiusSurface, height / 2, width / 2)
        readonly property real _sourceWidth: panel.bar !== null && panel.bar.drawerSourceItem ? panel.bar.drawerSourceItem.width : 0

        function _sync(): void {
            if (panel._open) {
                const r = panel._target;
                if (r.width <= 0 || r.height <= 0)
                    return;
                const start = Math.min(r.width, glass._sourceWidth);
                glass._last = r;
                if (glass._h < 0.5) {
                    glass._jump = true;
                    glass._x = r.x + (r.width - start) / 2;
                    glass._w = start;
                    glass._h = 0;
                    glass._jump = false;
                }
                glass._x = r.x;
                glass._w = r.width;
                glass._h = r.height;
                return;
            }
            const end = Math.min(glass._last.width, glass._sourceWidth);
            glass._x = glass._last.x + (glass._last.width - end) / 2;
            glass._w = end;
            glass._h = 0;
        }

        function _path(inset: real): string {
            const r = Math.max(0, glass.radius - inset);
            const right = width - inset, bottom = height - inset;
            const arc = (x, y) => r > 0.05 ? `A${r} ${r} 0 0 1 ${x} ${y}` : `L${x} ${y}`;
            return `M${inset + r} ${inset}H${right - r}${arc(right, inset + r)}V${bottom - r}${arc(right - r, bottom)}H${inset + r}${arc(inset, bottom - r)}V${inset + r}${arc(inset + r, inset)}Z`;
        }

        function _pulse(amount: real): void {
            glowFade.stop();
            glass.energy = Math.max(glass.energy, amount);
            glowFade.start();
        }

        x: _x
        y: Appearance.bottom ? panel.height - panel.edgeOffset - height : panel.edgeOffset
        width: Math.max(0, _w)
        height: Math.max(0, _h)
        visible: _shown

        NumberAnimation {
            id: glowFade

            target: glass
            property: "energy"
            to: 0
            duration: Design.Motion.glowFade
            easing.type: Easing.OutCubic
        }

        Behavior on _x {
            enabled: !glass._jump

            Design.FlowSpring {
                epsilon: 0.05
            }
        }
        Behavior on _w {
            enabled: !glass._jump

            Design.FlowSpring {
                epsilon: 0.05
            }
        }
        Behavior on _h {
            enabled: !glass._jump

            SpringAnimation {
                spring: Design.Motion.springFor(Design.Motion.flowOmega * 0.85, Design.Motion.flowZeta)
                damping: Design.Motion.dampingFor(Design.Motion.flowOmega * 0.85, Design.Motion.flowZeta)
                epsilon: 0.05
            }
        }

        Connections {
            target: panel

            function on_OpenChanged(): void {
                // The bar shows something now, so the shape has no content
                // and must not close over the band.
                if (!panel._open && panel.bar !== null && panel.bar._bodyKind !== 0) {
                    glass._jump = true;
                    glass._h = 0;
                    glass._jump = false;
                    return;
                }
                glass._sync();
                glass._pulse(panel._open ? 1 : 0.5);
            }
            function on_TargetChanged(): void {
                if (panel._open)
                    glass._sync();
            }
        }

        // The glow behind the shape.
        Shape {
            anchors.fill: parent
            visible: Design.Theme.glow && glass.energy > 0.01
            opacity: glass.energy * 0.75
            layer.enabled: visible
            layer.effect: MultiEffect {
                blurEnabled: true
                blur: 1
                blurMax: 28
                autoPaddingEnabled: true
            }

            ShapePath {
                strokeColor: "transparent"
                fillGradient: BandSpectrum {
                    strength: 1
                }

                PathSvg {
                    path: glass._path(0)
                }
            }
        }

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: "transparent"
                fillColor: Design.Theme.shellSurface

                PathSvg {
                    path: glass._path(0)
                }
            }

            ShapePath {
                strokeColor: "transparent"
                fillRule: ShapePath.OddEvenFill
                fillGradient: BandSpectrum {
                    strength: 0.38 + 0.6 * glass.energy
                }

                PathSvg {
                    path: glass._path(0) + glass._path(Design.Metrics.rimWidth)
                }
            }
        }
    }

    // The spectrum of the band, at the place where the band has it.
    component BandSpectrum: LinearGradient {
        id: spectrum

        property real strength: 1

        x1: (panel.bar !== null ? panel.bar.bandRect.x : 0) - glass.x
        x2: x1 + (panel.bar !== null ? panel.bar.bandRect.width : panel.width)
        y1: 0
        y2: 0

        GradientStop {
            position: 0
            color: Design.Theme.tint(Design.Theme.spectrum[0], spectrum.strength)
        }
        GradientStop {
            position: 0.34
            color: Design.Theme.tint(Design.Theme.spectrum[1], spectrum.strength)
        }
        GradientStop {
            position: 0.68
            color: Design.Theme.tint(Design.Theme.spectrum[2], spectrum.strength)
        }
        GradientStop {
            position: 1
            color: Design.Theme.tint(Design.Theme.spectrum[3], spectrum.strength)
        }
    }

    // The content shows through this item, which has the place of the shape.
    Item {
        id: view

        x: glass.x
        y: glass.y
        width: glass.width
        height: glass.height
        clip: true
        visible: height > 0.5
        // The clip is a rectangle and the shape is round: while the shape is
        // low, its corners would cut less than they must. So the content comes
        // with the second half of the height, and goes with it.
        opacity: glass._last.height > 0 ? Math.max(0, Math.min(1, 2 * glass.height / glass._last.height - 1)) : 1

        Item {
            id: host

            // The side of the content next to the screen edge shows first.
            x: (parent.width - width) / 2
            y: Appearance.bottom ? parent.height - height : 0
            width: panel.bar !== null ? panel.bar.drawerContentWidth : 0
            height: panel.bar !== null ? panel.bar.drawerContentHeight : 0
            opacity: panel._open ? 1 : 0

            Behavior on opacity {
                Design.Fade {}
            }
        }
    }
}
