// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar

TestCase {
    id: testCase

    name: "BarMedia"

    Component {
        id: mediaComp

        Media {}
    }
    SignalSpy {
        id: activatedSpy

        signalName: "activated"
    }

    // BAR-12: the chip opens the media panel, so its name and its press action
    // tell and do the same. Its name was Play or Pause before, and the press
    // action of a screen reader toggled the player.
    function test_thePressActionOpensThePanel() {
        const media = createTemporaryObject(mediaComp, testCase);
        verify(media);
        const button = findChild(media, "mediaButton");
        verify(button);
        compare(button.Accessible.name, "Media");
        activatedSpy.target = media;
        activatedSpy.clear();
        button.Accessible.pressAction();
        compare(activatedSpy.count, 1);
    }
}
