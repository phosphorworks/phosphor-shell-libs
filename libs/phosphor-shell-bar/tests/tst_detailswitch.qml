// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The keyboard focus of a switch that is on shows: a ring outside the
// switch, not its border, whose color is near the fill of the switch.
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Theme
import Phosphor.Widgets

TestCase {
    id: testCase
    name: "DetailSwitchFocus"
    when: windowShown
    width: 200
    height: 120
    visible: true

    Component {
        id: switchComponent
        DetailSwitch {
            x: 40
            y: 40
            on: true
        }
    }

    // The knob shows keyboard focus with a ring outside it.
    function checkKnob(slider) {
        const handle = slider.handle;
        let ring = null;
        for (let i = 0; i < handle.children.length; ++i) {
            if (handle.children[i].control === slider)
                ring = handle.children[i];
        }
        verify(ring !== null, "the knob has a focus ring");
        verify(!ring.visible);
        slider.forceActiveFocus(Qt.TabFocusReason);
        verify(slider.visualFocus);
        verify(ring.visible);
        verify(ring.x < 0 && ring.width > handle.width);
    }
    Component {
        id: volumeComponent
        DetailVolume {
            x: 10
            y: 10
            width: 180
            label: "Speakers"
            node: QtObject {
                property var volumes: [0.5]
                property bool muted: false
                function setMuted(value) {
                }
                function setVolume(value) {
                }
            }
        }
    }
    function test_theVolumeKnobHasARing() {
        const volume = createTemporaryObject(volumeComponent, testCase);
        checkKnob(findChild(volume, "detailVolumeSlider"));
    }

    function test_focusIsARingOutsideTheSwitch() {
        const control = createTemporaryObject(switchComponent, testCase);
        control.forceActiveFocus(Qt.TabFocusReason);
        verify(control.visualFocus);
        const background = control.background;
        verify(!Qt.colorEqual(background.border.color, Appearance.focus), "the border of the fill is not the ring");
        let ring = null;
        for (let i = 0; i < background.children.length; ++i) {
            const child = background.children[i];
            if (child.border !== undefined && child.border.width === 2 && Qt.colorEqual(child.border.color, Appearance.focus))
                ring = child;
        }
        verify(ring !== null);
        verify(ring.visible);
        verify(ring.x < -2, "the ring stands outside the switch");
        testCase.forceActiveFocus();
        verify(!ring.visible);
    }
}
