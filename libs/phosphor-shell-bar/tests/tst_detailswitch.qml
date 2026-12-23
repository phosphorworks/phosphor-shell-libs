// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The keyboard focus of a switch that is on shows: a ring outside the
// switch, not its border, whose color is near the fill of the switch.
import QtQuick
import QtTest
import Phosphor.Bar
import "../../../tests/qml/FocusChecks.js" as FocusChecks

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

    Component {
        id: volumeComponent
        PanelVolume {
            x: 10
            y: 10
            width: 180
            name: "Speakers"
            node: QtObject {
                // An amplitude of 0.14 is 52 % for the user.
                property var volumes: [0.14]
                property real volumeLevel: 0.52
                property bool muted: false
                function setMuted(value) {
                    muted = value;
                }
                function setVolumeLevel(value) {
                    volumeLevel = value;
                }
            }
        }
    }

    // The slider and the mute button drive the node, and each has a ring.
    function test_theVolumeHasARingAndDrivesTheNode() {
        const volume = createTemporaryObject(volumeComponent, testCase);
        const slider = findChild(volume, "detailVolumeSlider");
        compare(slider.value, 0.52);
        compare(slider.Accessible.description, "52%");
        slider.forceActiveFocus(Qt.TabFocusReason);
        const rings = FocusChecks.itemsUnder(slider, node => node.target === slider && node.border !== undefined);
        compare(rings.length, 1);
        verify(rings[0].visible);
        keyClick(Qt.Key_Right);
        fuzzyCompare(volume.node.volumeLevel, 0.53, 0.001);
        const mute = findChild(volume, "detailVolumeMute");
        compare(mute.Accessible.name, "Mute Speakers");
        mouseClick(mute);
        compare(volume.node.muted, true);
        compare(mute.Accessible.name, "Unmute Speakers");
    }

    function test_focusIsARingOutsideTheSwitch() {
        const control = createTemporaryObject(switchComponent, testCase);
        control.forceActiveFocus(Qt.TabFocusReason);
        verify(control.visualFocus);
        const rings = FocusChecks.itemsUnder(control, node => node.target === control && node.border !== undefined);
        compare(rings.length, 1);
        const ring = rings[0];
        verify(ring.visible);
        verify(ring.x < -2, "the ring stands outside the switch");
        testCase.forceActiveFocus();
        verify(!ring.visible);
    }
}
