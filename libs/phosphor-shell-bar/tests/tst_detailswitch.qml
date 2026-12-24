// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The keyboard focus of a switch that is on shows: a ring outside the
// switch, not its border, whose color is near the fill of the switch.
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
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
        id: partComponent
        Item {
            enabled: false
            opacity: Design.Theme.disabled
            DetailSwitch {
                objectName: "inner"
            }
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
                property int calls: 0
                function setMuted(value) {
                    muted = value;
                }
                function setVolumeLevel(value) {
                    ++calls;
                    volumeLevel = value;
                }
            }
        }
    }

    // A node that gives no answer.
    Component {
        id: lateVolumeComponent
        PanelVolume {
            width: 180
            node: QtObject {
                property var volumes: [0.125]
                property real volumeLevel: 0.5
                property bool muted: false
                signal writeFailed
                function setVolumeLevel(value) {
                }
            }
        }
    }

    Component {
        id: volumeWithButtonComponent
        PanelVolume {
            width: 180
            LayoutMirroring.childrenInherit: true
            node: QtObject {
                property var volumes: [1]
                property real volumeLevel: 0.5
                property bool muted: false
                function setMuted(value) {
                    muted = value;
                }
            }
            MouseArea {
                objectName: "otherButton"
                width: 40
                height: 38
            }
        }
    }

    function test_aNewNodeEndsTheDrag() {
        const other = createTemporaryObject(volumeComponent, testCase).node;
        other.volumeLevel = 0.3;
        // The last item is the one below the pointer.
        const volume = createTemporaryObject(volumeComponent, testCase);
        waitForRendering(volume);
        const slider = findChild(volume, "detailVolumeSlider");
        const y = slider.height / 2;
        mousePress(slider, slider.width / 2, y);
        mouseMove(slider, slider.width * 0.7, y);
        verify(volume.node.calls > 0);
        volume.node = other;
        mouseMove(slider, slider.width * 0.8, y);
        mouseRelease(slider, slider.width * 0.8, y);
        compare(other.calls, 0);
        fuzzyCompare(slider.value, 0.3, 0.001);
    }

    function test_aRefusedVolumeGoesBackAtOnce() {
        const volume = createTemporaryObject(lateVolumeComponent, testCase);
        const slider = findChild(volume, "detailVolumeSlider");
        verify(screenReader.setValue(slider, 0.8));
        fuzzyCompare(slider.value, 0.8, 0.001);
        volume.node.writeFailed();
        fuzzyCompare(slider.value, 0.5, 0.001);
    }

    function test_aScreenReaderChangesTheVolume() {
        const volume = createTemporaryObject(volumeComponent, testCase);
        const slider = findChild(volume, "detailVolumeSlider");
        verify(screenReader.increase(slider));
        fuzzyCompare(volume.node.volumeLevel, 0.53, 0.001);
        verify(screenReader.decrease(slider));
        verify(screenReader.decrease(slider));
        fuzzyCompare(volume.node.volumeLevel, 0.51, 0.001);
        compare(volume.node.calls, 3, "one call for each step");
        verify(screenReader.setValue(slider, 0.8));
        fuzzyCompare(volume.node.volumeLevel, 0.8, 0.001);
        compare(volume.node.calls, 4);
        // The slider still follows the node, and the node gets no call for its own change.
        volume.node.volumeLevel = 0.2;
        fuzzyCompare(slider.value, 0.2, 0.001);
        compare(volume.node.calls, 4);
        // A node with no volume: the slider goes back.
        volume.node.volumes = [];
        verify(screenReader.setValue(slider, 0.9));
        fuzzyCompare(slider.value, 0.2, 0.001);
        compare(volume.node.calls, 4);
        volume.node.volumeLevel = 0.3;
        fuzzyCompare(slider.value, 0.3, 0.001);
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
        // The icon in the slider is the button, and there is no second icon.
        compare(slider.width, volume.width);
        const level = volume.node.volumeLevel;
        const icon = slider.iconName;
        mouseClick(volume, 22, volume.height / 2);
        compare(volume.node.muted, true);
        compare(volume.node.volumeLevel, level, "the button does not move the slider");
        compare(mute.Accessible.name, "Unmute Speakers");
        verify(mute.Accessible.checked);
        verify(slider.iconName !== icon, "the icon shows the muted state");
        const ring = findChild(volume, "detailVolumeMuteRing");
        verify(!ring.visible);
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Tab);
        verify(mute.activeFocus && ring.visible);
        keyClick(Qt.Key_Space);
        compare(volume.node.muted, false);
        for (const x of [2, 44]) {
            const muted = volume.node.muted;
            mouseClick(volume, x, volume.height / 2);
            compare(volume.node.muted, !muted, "the button has the whole end of the slider");
        }
        mouseClick(volume, volume.width - 2, volume.height / 2);
        fuzzyCompare(volume.node.volumeLevel, 1, 0.02);
    }

    // In a right-to-left layout the buttons go to the left, and not over the
    // mute button.
    function test_theButtonsDoNotCoverTheMuteButton() {
        const volume = createTemporaryObject(volumeWithButtonComponent, testCase);
        const mute = findChild(volume, "detailVolumeMute");
        const other = findChild(volume, "otherButton");
        for (const mirrored of [false, true]) {
            volume.LayoutMirroring.enabled = mirrored;
            tryVerify(() => other.mapToItem(volume, 0, 0).x === (mirrored ? 0 : volume.width - other.width));
            const muted = volume.node.muted;
            const point = mute.mapToItem(volume, 20, mute.height / 2);
            mouseClick(volume, point.x, point.y);
            compare(volume.node.muted, !muted, "mirrored: " + mirrored);
        }
    }

    // As the Switch of Phosphor.Style: the hover color covers the track.
    function test_theTrackShowsThePointer() {
        const control = createTemporaryObject(switchComponent, testCase, {
            // The offscreen platform has no hover effects of its own.
            hoverEnabled: true
        });
        const cover = findChild(control, "detailSwitchHover");
        mouseMove(testCase, 1, 1);
        tryVerify(() => Qt.colorEqual(cover.color, "transparent"));
        mouseMove(control, control.width / 2, control.height / 2);
        tryVerify(() => Qt.colorEqual(cover.color, Design.Theme.hover));
        mouseMove(testCase, 1, 1);
        tryVerify(() => Qt.colorEqual(cover.color, "transparent"));
    }

    // In a part that is dim already, the switch does not become dim a second time.
    function test_aDisabledSwitchIsDimOnce() {
        const control = createTemporaryObject(switchComponent, testCase);
        control.enabled = false;
        compare(control.opacity, Design.Theme.disabled);
        control.enabled = true;
        compare(control.opacity, 1);
        const part = createTemporaryObject(partComponent, testCase);
        const inner = findChild(part, "inner");
        compare(inner.opacity, 1);
        part.opacity = 1;
        compare(inner.opacity, Design.Theme.disabled);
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
