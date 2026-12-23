// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import QtTest
import Phosphor.Design as Design
import Phosphor.Widgets

TestCase {
    id: testCase

    name: "PlainToolTip"
    when: windowShown
    visible: true
    width: 300
    height: 200

    Component {
        id: tipComp

        PlainToolTip {
            parent: testCase
            text: "<b>Home</b>"
        }
    }

    Component {
        id: spyComp

        SignalSpy {
            signalName: "opacityChanged"
        }
    }

    // It fades in and out, as the tooltip of the design does.
    function test_itFades() {
        const tip = createTemporaryObject(tipComp, testCase);
        const steps = createTemporaryObject(spyComp, testCase, {
            "target": tip
        });
        tip.shown = true;
        tryVerify(() => tip.opened);
        verify(steps.count > 1, "in: " + steps.count);
        compare(tip.opacity, 1);
        steps.clear();
        tip.shown = false;
        tryVerify(() => !tip.visible);
        verify(steps.count > 1, "out: " + steps.count);
    }
    // A network that goes away takes the text with it. The box keeps its text
    // and its size until it is gone.
    function test_itKeepsItsTextWhileItFades() {
        const tip = createTemporaryObject(tipComp, testCase);
        tip.shown = true;
        tryVerify(() => tip.opened);
        compare(tip.contentItem.text, "<b>Home</b>");
        const width = tip.width;
        tip.text = "";
        verify(tip.visible);
        compare(tip.contentItem.text, "<b>Home</b>");
        compare(tip.width, width);
        tryVerify(() => !tip.visible);
        tip.text = "Office";
        tryVerify(() => tip.opened);
        compare(tip.contentItem.text, "Office");
    }
    function cleanup() {
        Design.Metrics.uiFont = "";
    }
    // An open tooltip takes the font that the user selects, and its box takes the size of the text.
    function test_itFollowsTheSelectedFont() {
        const tip = createTemporaryObject(tipComp, testCase, {
            "text": "Wired connection"
        });
        tip.shown = true;
        tryVerify(() => tip.opened);
        compare(tip.contentItem.font.family, "Manrope");
        const width = tip.width;
        Design.Metrics.uiFont = "JetBrains Mono";
        compare(tip.contentItem.font.family, "JetBrains Mono");
        tryVerify(() => tip.width > width);
        verify(!tip.contentItem.truncated);
        Design.Metrics.uiFont = "";
        compare(tip.contentItem.font.family, "Manrope");
        tryCompare(tip, "width", width);
    }
    function test_itShowsNothingWithNoText() {
        const tip = createTemporaryObject(tipComp, testCase, {
            "text": "",
            "delay": 0
        });
        tip.shown = true;
        wait(50);
        verify(!tip.visible);
    }
}
