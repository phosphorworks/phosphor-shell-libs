// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Behavior tests for the bar panels' shared chrome: PanelFrame's sizing
// contract.
//
// This suite covers only the service-free PanelFrame atom. Real panels
// import Phosphor.Service.* modules that only the shell process registers.
// The test runner cannot instantiate them here, just as tst_slot.qml uses
// a fake registry for bar widgets.
//
// PanelFrame's sizing is worth pinning because a popout is measured by its
// content's IMPLICIT size: a frame that reported zero, or that grew without
// bound, would be a panel that either never appears or runs off the bottom
// of the screen, and neither shows up in a diff.

import QtQuick
import QtQuick.Controls
import QtTest
import Phosphor.Bar
import Phosphor.Theme

TestCase {
    id: testCase

    name: "Panel"
    when: windowShown

    Component {
        id: frameComponent

        PanelFrame {
            title: "Network"
            panelWidth: 300
            maxBodyHeight: 100
        }
    }

    // The media panel sets no width.
    Component {
        id: plainFrameComponent

        PanelFrame {
            title: "Media"
        }
    }

    // A frame whose body is taller than the cap, so the scroll path is the
    // one under test rather than the plain-growth path.
    Component {
        id: tallFrameComponent

        PanelFrame {
            title: "Long"
            panelWidth: 300
            maxBodyHeight: 100

            Rectangle {
                width: parent.width
                implicitHeight: 400
                height: implicitHeight
            }
        }
    }

    Component {
        id: shortFrameComponent

        PanelFrame {
            title: "Short"
            panelWidth: 300
            maxBodyHeight: 100

            Rectangle {
                width: parent.width
                implicitHeight: 40.4
                height: implicitHeight
            }
        }
    }

    function test_a_frame_has_a_width_of_its_own() {
        const frame = createTemporaryObject(plainFrameComponent, testCase);
        verify(frame.implicitWidth > 200, "the frame is " + frame.implicitWidth + " wide");
    }

    function test_frameTakesItsDeclaredWidth() {
        const frame = createTemporaryObject(frameComponent, testCase);
        verify(frame);
        // The width is fixed rather than content-derived so a person moving
        // between panels is not re-reading a differently shaped card.
        compare(frame.implicitWidth, 300);
    }

    function test_emptyFrameStillHasAHeight() {
        const frame = createTemporaryObject(frameComponent, testCase);
        verify(frame);
        // The header alone gives the frame a height. A zero here would mean
        // the popout measured the content as nothing and showed an empty
        // card, which is how a panel silently fails to appear.
        verify(frame.implicitHeight > 0);
    }

    function test_aTallBodyScrollsRatherThanGrowing() {
        const frame = createTemporaryObject(tallFrameComponent, testCase);
        verify(frame);
        // 400px of content against a 100px cap. The frame must stay near
        // header-plus-cap rather than growing to fit: an uncapped panel runs
        // off the bottom of the output, where its own scrollbar cannot be
        // reached either.
        verify(frame.implicitHeight < 400);
    }

    // A bar with an own handle does not hide by itself, so it was beside a
    // body that fits.
    function test_theScrollBarShowsOnlyForATallBody() {
        const bar = frame => findChild(frame, "panelScrollBar");
        // A body that fits has a part of a pixel, and the frame has whole pixels.
        const short = createTemporaryObject(shortFrameComponent, testCase);
        short.height = Qt.binding(() => Math.floor(short.implicitHeight));
        verify(!!bar(short), "Object exists");
        // The test case is not visible, so the policy has the answer.
        tryCompare(bar(short), "policy", ScrollBar.AlwaysOff);
        const tall = createTemporaryObject(tallFrameComponent, testCase, {
            "height": 160
        });
        tryCompare(bar(tall), "policy", ScrollBar.AlwaysOn);
    }
}
