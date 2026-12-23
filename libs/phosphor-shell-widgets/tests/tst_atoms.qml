// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Smoke + contract tests for the Phosphor.Widgets atoms. These pin each
// atom's default property surface and the small amount of pure logic the
// atoms carry (keyboard activation, the ripple sweep), so a renamed
// property or a broken default fails the build rather than surfacing as
// a silent UI bug. Visual behavior (hover tint, ripple sweep, retinting)
// is exercised by the kitchen-sink demo, not here.

import QtQuick
import QtTest
import Phosphor.Widgets

TestCase {
    id: testCase

    name: "PhosphorAtoms"
    // Shown and sized to match tst_ripple_clip.qml beside it, so the cases
    // that drive forceActiveFocus() and keyClick() run against a real window
    // rather than relying on the offscreen platform's implicit focus. They do
    // pass either way under the harness's QT_QPA_PLATFORM=offscreen — this is
    // about not depending on that, not about repairing a broken assertion.
    when: windowShown
    visible: true
    width: 200
    height: 60

    Component {
        id: buttonComp

        PhosphorButton {}
    }

    Component {
        id: rippleComp

        PhosphorRipple {}
    }

    function test_button_defaults() {
        const b = createTemporaryObject(buttonComp, testCase);
        verify(b, "PhosphorButton instantiates");
        compare(b.text, "", "default text empty");
        compare(b.variant, PhosphorButton.Filled, "default variant Filled");
        verify(b.implicitHeight > 0, "has an implicit height");
    }

    function test_button_clicked_signal() {
        const b = createTemporaryObject(buttonComp, testCase);
        const spy = createTemporaryObject(signalSpyComp, testCase, {
            "target": b,
            "signalName": "clicked"
        });
        verify(spy.valid, "clicked signal exists");
        b.forceActiveFocus();
        verify(b.activeFocus, "button takes keyboard focus");
        keyClick(Qt.Key_Space);
        compare(spy.count, 1, "clicked actually fires on activation");
    }

    function test_ripple_defaults() {
        const r = createTemporaryObject(rippleComp, testCase);
        verify(r, "PhosphorRipple instantiates");
        compare(r.interactive, true, "interactive by default");
        compare(r.down, false, "not pressed at rest");
        compare(r.hovered, false, "not hovered at rest");
        compare(r.radius, 0, "square by default");
        compare(r.rippling, false, "no sweep at rest");
    }

    function test_ripple_sweep_lifecycle() {
        const r = createTemporaryObject(rippleComp, testCase, {
            "width": 120,
            "height": 40,
            "radius": 20
        });
        verify(r, "PhosphorRipple instantiates");
        r.start(10, 20);
        compare(r.rippling, true, "start() begins the sweep");
        // The sweep clears on its own; a second press restarts it from
        // the new point rather than stacking on the in-flight one.
        r.start(110, 20);
        compare(r.rippling, true, "a second press restarts the sweep");
        tryVerify(function () {
            return !r.rippling;
        }, 3000, "the sweep finishes");
    }

    function test_button_space_and_enter_activate() {
        const b = createTemporaryObject(buttonComp, testCase, {
            "text": "Go"
        });
        const spy = createTemporaryObject(signalSpyComp, testCase, {
            "target": b,
            "signalName": "clicked"
        });
        b.forceActiveFocus();
        verify(b.activeFocus, "button takes keyboard focus");
        keyClick(Qt.Key_Space);
        compare(spy.count, 1, "Space activates the button");
        keyClick(Qt.Key_Return);
        compare(spy.count, 2, "Return activates the button");
    }

    function test_disabled_button_skips_tab_order() {
        const b = createTemporaryObject(buttonComp, testCase, {
            "enabled": false
        });
        compare(b.activeFocusOnTab, false, "a disabled button is not Tab-focusable");
    }

    Component {
        id: signalSpyComp

        SignalSpy {}
    }
}
