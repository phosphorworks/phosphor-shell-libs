// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The keyboard focus of a filled control is a ring outside it, with a gap of
// the ground, so it shows when the fill is the focus color.
import QtQuick
import QtTest
import QtQuick.Controls.Basic
import Phosphor.Theme
import Phosphor.Widgets

TestCase {
    id: testCase
    name: "FocusRing"
    when: windowShown
    width: 200
    height: 200
    visible: true

    Component {
        id: filledComponent
        Rectangle {
            x: 40
            y: 40
            width: 40
            height: 20
            radius: 10
            color: Appearance.focus
            FocusRing {
                controlRadius: parent.radius
            }
        }
    }

    Component {
        id: buttonComponent
        AbstractButton {
            id: button
            x: 40
            y: 100
            width: 60
            height: 24
            background: Rectangle {
                radius: 6
                color: Appearance.focus
                FocusRing {
                    control: button
                    controlRadius: parent.radius
                }
            }
        }
    }

    // The ring shows the visual focus of its control, and nothing else.
    function test_theRingFollowsTheVisualFocusOfItsControl() {
        const button = createTemporaryObject(buttonComponent, testCase);
        const ring = button.background.children[0];
        verify(!ring.visible);
        button.forceActiveFocus(Qt.MouseFocusReason);
        verify(button.activeFocus && !button.visualFocus);
        verify(!ring.visible);
        // Focus that comes back from the keyboard is visual focus.
        testCase.forceActiveFocus();
        verify(!button.activeFocus);
        button.forceActiveFocus(Qt.TabFocusReason);
        verify(button.visualFocus);
        verify(ring.visible);
    }

    Component {
        id: sliderComponent
        PhosphorSlider {
            x: 20
            y: 150
            width: 160
            value: 0.5
        }
    }

    // The knob of the slider shows focus with the ring only: no halo of the
    // focus color behind it.
    function test_theSliderKnobHasOnlyTheRing() {
        const slider = createTemporaryObject(sliderComponent, testCase);
        const ring = findChild(slider, "slider-focus-ring");
        verify(ring !== null && !ring.visible);
        const before = shownItems(slider);
        slider.forceActiveFocus(Qt.TabFocusReason);
        verify(ring.visible);
        // Focus shows the ring and nothing else: no halo, no other fill.
        wait(400);
        const added = shownItems(slider).filter(item => before.indexOf(item) < 0);
        compare(added.length, 1, "focus shows " + added);
        verify(added[0] === ring);
    }

    // Every item under `item` that paints: visible and not transparent.
    function shownItems(item) {
        let found = [];
        for (let i = 0; i < item.children.length; ++i) {
            const child = item.children[i];
            if (child.visible && child.opacity > 0)
                found = found.concat([child], shownItems(child));
        }
        return found;
    }

    function test_theRingStandsOutsideTheFill() {
        const control = createTemporaryObject(filledComponent, testCase);
        const ring = control.children[0];
        compare(ring.border.width, 2);
        verify(Qt.colorEqual(ring.border.color, Appearance.focus));
        verify(Qt.colorEqual(ring.color, "transparent"));
        // 2 px of ring, then 2 px of the ground, then the fill.
        compare(ring.x, -4);
        compare(ring.width, control.width + 8);
        compare(ring.radius, control.radius + 4);
    }
}
