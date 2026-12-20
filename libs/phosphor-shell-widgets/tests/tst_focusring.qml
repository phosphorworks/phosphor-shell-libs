// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The keyboard focus of a filled control is a ring outside it, with a gap of
// the ground, so it shows when the fill is the focus color.
import QtQuick
import QtTest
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
