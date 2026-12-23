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

            onActivated: presses = presses.concat([button.pointerPress])
        }
    }

    Component {
        id: rowComponent

        OverflowRow {
            property var presses: []

            width: 200
            icon: "power"
            text: "Power"
            onChosen: pointer => presses = presses.concat([pointer])
        }
    }

    Component {
        id: hostComponent

        BarHost {
            id: host

            rightGroups: [["power"]]
            _barRegistry: QtObject {
                property string openPanelId: ""
                property real openPanelAnchorX: -1
                property string openPanelScreen: ""

                function createWidgetFor(id: string, parent: Item): Item {
                    return id === "power" ? buttonComponent.createObject(parent) : null;
                }
            }
        }
    }

    // Tab can give the button its focus before the click of a pointer.
    function pressBoth(item: Item, button: Item): void {
        mouseClick(item);
        compare(item.presses, [true]);
        wait(0);
        button.focus = false;
        button.forceActiveFocus(Qt.TabFocusReason);
        verify(button.visualFocus);
        mouseClick(item);
        compare(item.presses, [true, true]);
        wait(0);
        keyClick(Qt.Key_Space);
        compare(item.presses, [true, true, false]);
        // A press that ends beside the button is no click, and the next key is a key.
        mousePress(item);
        mouseMove(item, 5, item.height + 20);
        mouseRelease(item, 5, item.height + 20);
        compare(item.presses.length, 3);
        wait(0);
        keyClick(Qt.Key_Space);
        compare(item.presses, [true, true, false, false]);
    }

    function test_anOverflowRowTellsAKeyFromAPointer() {
        const row = createTemporaryObject(rowComponent, testCase);
        verify(waitForRendering(row));
        pressBoth(row, row.children[0].children[0]);
    }

    // The host lights a row of the power menu for a key, and not for a pointer.
    function test_theChipTellsAKeyFromAPointer() {
        const button = createTemporaryObject(buttonComponent, testCase);
        verify(waitForRendering(button));
        pressBoth(button, button.children[0]);
    }

    // The menu counts as the chip that it hides.
    function test_theOverflowMenuRelaysThePress() {
        const host = createTemporaryObject(hostComponent, testCase);
        const button = host._cellFor("power").widget;
        host._activateHidden("power", true);
        compare(button.presses, [true]);
        verify(!button.pointerPress, "only during the press");
        host._activateHidden("power", false);
        compare(button.presses, [true, false]);
    }

    // The row of the menu itself presses the chip, with the press that it had.
    function test_theRowOfTheMenuPressesTheChip() {
        const host = createTemporaryObject(hostComponent, testCase, {
            "width": 60
        });
        const button = host._cellFor("power").widget;
        let top = button;
        while (top.parent)
            top = top.parent;
        tryVerify(() => findChild(top, "overflowRow:power") !== null, 2000, "the chip is in the menu");
        const row = findChild(top, "overflowRow:power");
        host._overflowOpen = true;
        row.chosen(true);
        verify(!host._overflowOpen);
        row.chosen(false);
        compare(button.presses, [true, false]);
    }
}
