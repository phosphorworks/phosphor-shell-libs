// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import QtTest
import Phosphor.Bar

TestCase {
    id: testCase

    name: "PowerButton"
    when: windowShown
    width: 300
    height: 80
    visible: true

    Component {
        id: buttonComponent

        PowerButton {
            id: button

            property var presses: []

            onActivated: presses = presses.concat([button.keyboardFocus])
        }
    }

    // The host lights a row of the power menu for a key, and not for a pointer.
    function test_theChipTellsAKeyFromAPointer() {
        const button = createTemporaryObject(buttonComponent, testCase);
        verify(waitForRendering(button));
        mouseClick(button);
        compare(button.presses, [false]);
        const chip = button.children[0];
        chip.focus = false;
        chip.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(button.presses, [false, true]);
    }
}
