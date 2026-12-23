// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The ground of a shell surface is flat: the design has one color for each
// panel, and the spectrum only on the edge of the shell body.

import QtQuick
import QtTest
import Phosphor.Widgets

TestCase {
    id: testCase

    name: "ShellSurface"
    when: windowShown
    visible: true
    width: 240
    height: 160

    Component {
        id: surfaceComponent

        ShellSurface {
            width: 200
            height: 120
            shadowed: false
        }
    }

    function test_theGroundHasOneColor() {
        const surface = createTemporaryObject(surfaceComponent, testCase);
        verify(surface);
        waitForRendering(surface);
        const shot = grabImage(surface);
        const middle = shot.pixel(100, 60);
        // From below the border at the top to above the border at the bottom.
        for (let y = 2; y < 118; ++y)
            verify(Qt.colorEqual(shot.pixel(100, y), middle), "row " + y + " is " + shot.pixel(100, y) + ", not " + middle);
    }

    function test_theBorderHasOneColorAtTheTopAndTheBottom() {
        const surface = createTemporaryObject(surfaceComponent, testCase);
        verify(surface);
        waitForRendering(surface);
        const shot = grabImage(surface);
        verify(Qt.colorEqual(shot.pixel(100, 0), shot.pixel(100, 119)));
        verify(Qt.colorEqual(shot.pixel(60, 0), shot.pixel(140, 0)));
    }
}
