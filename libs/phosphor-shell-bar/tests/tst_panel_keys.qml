// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtTest
import Phosphor.Bar

// The keys of a panel in the drawer of the bar. The controls of the bar come before the panel in the window, and the
// keyboard must not go to them from the open panel.
TestCase {
    id: testCase

    name: "PanelKeys"
    when: windowShown
    visible: true
    width: 900
    height: 700

    property Item body: null
    property Item home: null

    Component {
        id: chipComponent

        Button {
            objectName: "chip"
            text: "Launcher"
            focusPolicy: Qt.TabFocus
        }
    }

    Component {
        id: hostComponent

        BarHost {
            width: 900
            height: 700
            leftGroups: [["launcher"]]
            _barRegistry: QtObject {
                property string openPanelId: ""
                property real openPanelAnchorX: -1
                property string openPanelScreen: ""

                function createWidgetFor(id: string, parent: Item): Item {
                    return id === "launcher" ? chipComponent.createObject(parent) : null;
                }
            }
        }
    }

    // A panel that keeps the focus itself, as the quick settings and the notifications do.
    Component {
        id: panelComponent

        FocusScope {
            implicitWidth: 300
            implicitHeight: 300
            focus: true
            Accessible.role: Accessible.Pane
            Accessible.name: "Quick settings"

            Column {
                Button {
                    objectName: "first"
                    text: "First"
                    focusPolicy: Qt.TabFocus
                }
                // A card that takes the focus when its form closes.
                FocusScope {
                    objectName: "card"
                    width: 100
                    height: 40

                    Button {
                        objectName: "inCard"
                        text: "In the card"
                        focusPolicy: Qt.TabFocus
                    }
                }
                Button {
                    objectName: "last"
                    text: "Last"
                    focusPolicy: Qt.TabFocus
                }
            }
        }
    }

    // A panel that puts the focus on a control of its own.
    Component {
        id: ownFocusComponent

        FocusScope {
            implicitWidth: 300
            implicitHeight: 300

            Column {
                Button {
                    objectName: "first"
                    text: "First"
                    focusPolicy: Qt.TabFocus
                }
                Button {
                    objectName: "own"
                    text: "Own"
                    focus: true
                    focusPolicy: Qt.TabFocus
                }
                Button {
                    objectName: "last"
                    text: "Last"
                    focusPolicy: Qt.TabFocus
                }
            }
        }
    }

    Component {
        id: emptyComponent

        FocusScope {
            implicitWidth: 300
            implicitHeight: 300
            focus: true
        }
    }

    // The window of the host does not show. So the body goes into the window of the test.
    function openPanel(content: Component): Item {
        const host = createTemporaryObject(hostComponent, testCase);
        body = findChild(host, "shellBody");
        home = body.parent;
        body.parent = testCase.Window.window.contentItem;
        host.drawerSpec = {
            "id": "controlcenter",
            "anchor": "launcher",
            "content": content,
            "props": {},
            "interactive": true,
            "keyboard": true
        };
        tryVerify(() => host._bodyHeight > 100);
        tryVerify(() => host._mountedDrawerItem.activeFocus);
        return host._mountedDrawerItem;
    }

    function cleanup(): void {
        if (body)
            body.parent = home;
        body = null;
    }

    function focused(): Item {
        return testCase.Window.window.activeFocusItem;
    }

    function test_theFirstTabGoesToTheFirstControl(): void {
        const panel = openPanel(panelComponent);
        // A screen reader says the name of the panel, and no control has a ring.
        compare(focused(), panel);
        verify(!findChild(panel, "first").visualFocus);
        for (const name of ["first", "inCard", "last"]) {
            keyClick(Qt.Key_Tab);
            compare(focused().objectName, name);
            verify(focused().visualFocus);
        }
        // After the last control, the keyboard goes around the window, as before.
        keyClick(Qt.Key_Tab);
        compare(focused().objectName, "chip");
    }

    function test_aBackwardTabGoesToTheLastControl(): void {
        const panel = openPanel(panelComponent);
        keyClick(Qt.Key_Backtab, Qt.ShiftModifier);
        compare(focused().objectName, "last");
        verify(panel.activeFocus);
    }

    // The keyboard goes on from the card, and not from the start of the panel.
    function test_theTabGoesOnFromACard(): void {
        const panel = openPanel(panelComponent);
        const card = findChild(panel, "card");
        card.forceActiveFocus();
        compare(focused(), card);
        keyClick(Qt.Key_Tab);
        compare(focused().objectName, "inCard");
        verify(focused().visualFocus);
    }

    function test_aPanelWithItsOwnFocusStaysAsItIs(): void {
        openPanel(ownFocusComponent);
        compare(focused().objectName, "own");
        keyClick(Qt.Key_Tab);
        compare(focused().objectName, "last");
    }

    // A panel with no control does not hold the keyboard.
    function test_aPanelWithNoControlLetsTheTabGo(): void {
        openPanel(emptyComponent);
        keyClick(Qt.Key_Tab);
        compare(focused().objectName, "chip");
    }
}
