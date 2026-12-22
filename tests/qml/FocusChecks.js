// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Checks of keyboard focus that the QML tests of the shell libraries share.
// A check takes the TestCase as `tc` for its verify, compare and wait.
//
// The tests import this file by its path in the repository. Each library
// that uses it links Phosphor.Widgets, whose FocusRing the checks read. A
// library that leaves the repository with `git subtree split` takes a copy
// of this file into its own tests.
.pragma library

// Two colors within rounding of each other: a color read back from its text
// has 8 bits a channel.
function nearColor(a, b) {
    return Math.abs(a.r - b.r) < 0.01 && Math.abs(a.g - b.g) < 0.01 && Math.abs(a.b - b.b) < 0.01 && Math.abs(a.a - b.a) < 0.01;
}

// Every item under `item` (itself included) that `pick` accepts.
function itemsUnder(item, pick) {
    const out = [];
    const walk = node => {
        if (pick(node))
            out.push(node);
        for (let i = 0; i < node.children.length; ++i)
            walk(node.children[i]);
    };
    walk(item);
    return out;
}

// A state border stays when its control gets keyboard focus, and the focus
// is one ring outside it.
function stateKeepsItsBorder(tc, control, background, stateColor) {
    tc.verify(nearColor(background.border.color, stateColor), "the state border is " + background.border.color);
    const before = Qt.color(background.border.color.toString());
    const width = background.border.width;
    const rings = itemsUnder(background, node => node !== background && (node.control === control || node.target === control) && node.border !== undefined);
    tc.compare(rings.length, 1);
    tc.verify(!rings[0].visible);
    control.forceActiveFocus(Qt.TabFocusReason);
    tc.verify(control.visualFocus);
    // A Behavior on the border would show a value between the two at some
    // frame: look at the border for a second, not once after a fixed time.
    for (let i = 0; i < 20; ++i) {
        tc.verify(nearColor(background.border.color, before), "the focus changed the state border to " + background.border.color);
        tc.compare(background.border.width, width, "the focus changed the width of the state border");
        tc.wait(50);
    }
    tc.verify(rings[0].visible);
    tc.verify(rings[0].x < 0, "the ring is outside the control");
}

// The knob of a slider shows keyboard focus with a ring outside it.
function knobHasARing(tc, slider) {
    const handle = slider.handle;
    let ring = null;
    for (let i = 0; i < handle.children.length; ++i) {
        if (handle.children[i].control === slider)
            ring = handle.children[i];
    }
    tc.verify(ring !== null, "the knob has a focus ring");
    tc.verify(!ring.visible);
    slider.forceActiveFocus(Qt.TabFocusReason);
    tc.verify(slider.visualFocus);
    tc.verify(ring.visible);
    tc.verify(ring.x < 0 && ring.width > handle.width);
}

// True when all of `ring` is inside `area`, to half a pixel.
function ringInside(ring, area) {
    const p = ring.mapToItem(area, 0, 0);
    return p.x >= -0.5 && p.y >= -0.5 && p.x + ring.width <= area.width + 0.5 && p.y + ring.height <= area.height + 0.5;
}
