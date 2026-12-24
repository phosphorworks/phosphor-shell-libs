// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import QtQuick.Templates as T
import Phosphor.Widgets

// A slider whose host answers late. A write of `value` is what a screen reader does: it gives no
// `moved` signal.
TestCase {
    id: testCase
    name: "SliderLink"
    when: windowShown
    width: 240
    height: 60
    visible: true

    Component {
        id: sliderComponent

        T.Slider {
            id: control

            property real host: 30
            property var subject: null
            property alias link: link
            property var calls: []
            // A host that answers in the call.
            property var answer: null
            // Each length that an animated fill has.
            property real fill: position * 100
            property var fills: []
            onFillChanged: fills.push(fill)
            Behavior on fill {
                NumberAnimation {
                    duration: 100
                }
            }

            width: 200
            height: 30
            to: 100
            stepSize: 5
            handle: Item {
                implicitWidth: 10
                implicitHeight: 10
            }

            SliderLink {
                id: link

                slider: control
                host: control.host
                subject: control.subject
                patience: 200
                onAsked: value => {
                    control.calls.push(value);
                    if (control.answer)
                        control.host = control.answer(value);
                }
            }
        }
    }

    function make(values: var): var {
        const slider = createTemporaryObject(sliderComponent, testCase, values ?? {});
        verify(slider);
        waitForRendering(slider);
        return slider;
    }

    function init() {
        failOnWarning(/Binding loop detected/);
        failOnWarning(/TypeError/);
    }

    // The new value, the old value, and then the answers.
    function test_aValueBackToTheOldOneIsNotLost() {
        const slider = make();
        slider.value = 50;
        slider.value = 30;
        compare(slider.calls, [50, 30]);
        compare(slider.value, 30);
        slider.host = 50;
        compare(slider.value, 30, "the last value has no answer yet");
        slider.host = 30;
        compare(slider.value, 30);
        compare(slider.calls, [50, 30]);
        slider.host = 40;
        compare(slider.value, 40);
        compare(slider.calls, [50, 30]);
    }

    function test_theSameValueAgainGivesNoCall() {
        const slider = make();
        slider.value = 50;
        slider.value = 50;
        compare(slider.calls, [50]);
        slider.host = 50;
        slider.value = 50;
        compare(slider.calls, [50]);
    }

    function test_aRefusedValueGoesBack() {
        const slider = make();
        slider.value = 50;
        compare(slider.value, 50);
        tryCompare(slider, "value", 30);
        compare(slider.calls, [50]);
        slider.value = 50;
        compare(slider.calls, [50, 50]);
    }

    function test_aRefusalShowsAtOnce() {
        const slider = make();
        slider.link.patience = 5000;
        slider.value = 50;
        slider.value = 60;
        slider.link.refuse();
        compare(slider.value, 30);
        compare(slider.calls, [50, 60]);
        slider.value = 60;
        compare(slider.calls, [50, 60, 60], "the user can try again");
    }

    // The host refuses the first value of the drag and still takes the second one.
    function test_aDragBackAfterTheWaitIsNotLost_data() {
        return [
            {
                "tag": "refusal",
                "refuses": true
            },
            {
                "tag": "no answer",
                "refuses": false
            }
        ];
    }
    function test_aDragBackAfterTheWaitIsNotLost(data) {
        const slider = make({
            "host": 50
        });
        const y = slider.height / 2;
        mousePress(slider, slider.width / 2, y);
        mouseMove(slider, slider.width * 0.7, y);
        mouseMove(slider, slider.width * 0.8, y);
        compare(slider.calls.length, 2);
        if (data.refuses)
            slider.link.refuse();
        else
            wait(300);
        mouseMove(slider, slider.width / 2, y);
        compare(slider.calls.length, 3);
        compare(slider.calls[2], 50);
        mouseRelease(slider, slider.width / 2, y);
        compare(slider.calls.length, 3);
        compare(slider.value, 50);
    }

    // The slider goes back to the value of the host, and the user did not ask for that.
    function test_aReleaseAfterTheWaitGivesNoCall_data() {
        return test_aDragBackAfterTheWaitIsNotLost_data();
    }
    function test_aReleaseAfterTheWaitGivesNoCall(data) {
        const slider = make({
            "host": 50
        });
        const y = slider.height / 2;
        mousePress(slider, slider.width / 2, y);
        mouseMove(slider, slider.width * 0.7, y);
        mouseMove(slider, slider.width * 0.8, y);
        if (data.refuses)
            slider.link.refuse();
        else
            wait(300);
        mouseRelease(slider, slider.width * 0.8, y);
        compare(slider.calls.length, 2);
        compare(slider.value, 50);
        // The same with a key.
        slider.forceActiveFocus();
        keyPress(Qt.Key_Right);
        wait(300);
        keyRelease(Qt.Key_Right);
        compare(slider.calls.length, 3);
        compare(slider.value, 50);
    }

    function test_aPressDuringTheWaitGivesNoCall() {
        const slider = make();
        slider.value = 50;
        mousePress(slider, slider.width / 2, slider.height / 2);
        wait(300);
        mouseRelease(slider, slider.width / 2, slider.height / 2);
        compare(slider.calls, [50]);
        compare(slider.value, 30);
    }

    // Other values can still be on their way after each of these.
    function test_aDragBackIsNotLost_data() {
        return [
            {
                "tag": "two refusals",
                "act": slider => {
                    slider.link.refuse();
                    slider.link.refuse();
                }
            },
            {
                "tag": "a value between two refusals",
                "act": slider => {
                    slider.link.refuse();
                    mouseMove(slider, slider.width * 0.65, slider.height / 2);
                    slider.link.refuse();
                }
            },
            {
                "tag": "a value of another program",
                "host": 45,
                "act": slider => slider.host = 45
            }
        ];
    }
    function test_aDragBackIsNotLost(data) {
        const slider = make({
            "host": 50
        });
        const y = slider.height / 2;
        mousePress(slider, slider.width / 2, y);
        for (const part of [0.7, 0.8, 0.9])
            mouseMove(slider, slider.width * part, y);
        data.act(slider);
        const calls = slider.calls.length;
        const host = data.host ?? 50;
        const x = slider.leftPadding + slider.handle.width / 2 + host / 100 * (slider.availableWidth - slider.handle.width);
        mouseMove(slider, x, y);
        compare(slider.value, host);
        compare(slider.calls.length, calls + 1);
        compare(slider.calls[calls], host);
        mouseRelease(slider, x, y);
        compare(slider.calls.length, calls + 1);
    }

    function test_anotherValueOfTheHostEndsTheWait() {
        const slider = make();
        slider.value = 50;
        slider.host = 20;
        compare(slider.value, 20);
        compare(slider.calls, [50]);
    }

    function test_aRoundedAnswerIsAnAnswer() {
        const slider = make();
        slider.link.tolerance = 0.5;
        slider.value = 50.4;
        slider.value = 60;
        slider.host = 50;
        compare(slider.value, 60);
        slider.host = 60;
        compare(slider.value, 60);
    }

    // A value near the one of the host is a value too.
    function test_aValueInTheToleranceIsNotLost() {
        const slider = make();
        slider.link.tolerance = 1;
        slider.stepSize = 0;
        slider.value = 31;
        compare(slider.value, 31);
        slider.value = 30;
        compare(slider.calls, [31, 30]);
        slider.host = 31;
        slider.value = 38;
        slider.value = 50;
        slider.host = 30;
        slider.host = 38;
        compare(slider.value, 50);
        slider.host = 50;
        compare(slider.value, 50);
        compare(slider.calls, [31, 30, 38, 50]);
    }

    // The drag goes to the value that the host has by then, and back.
    function test_aDragBackToTheLastValueGivesACall() {
        const slider = make();
        mousePress(slider, 100, 15);
        mouseMove(slider, 120, 15);
        const value = slider.value;
        slider.host = value;
        slider.host = 40;
        slider.value = 40;
        slider.moved();
        slider.value = value;
        slider.moved();
        compare(slider.calls[slider.calls.length - 1], value);
        compare(slider.calls.filter(call => call === value).length, 2);
        mouseRelease(slider, 120, 15);
        compare(slider.value, value);
    }

    // A window that takes the focus does not end a drag.
    function test_theFocusGoesDuringADrag() {
        const slider = make();
        slider.link.live = false;
        slider.focusPolicy = Qt.StrongFocus;
        mousePress(slider, 100, 15);
        mouseMove(slider, 120, 15);
        slider.forceActiveFocus();
        slider.focus = false;
        verify(slider.pressed);
        mouseMove(slider, 150, 15);
        compare(slider.calls, []);
        mouseRelease(slider, 150, 15);
        compare(slider.calls.length, 1);
    }

    // The position of a track moves while the answer is on its way.
    function test_aHostThatRunsEndsNoWait() {
        const slider = make();
        slider.link.runs = true;
        slider.value = 50;
        slider.host = 31;
        compare(slider.value, 50);
        slider.value = 31;
        compare(slider.calls, [50, 31]);
        slider.host = 50;
        compare(slider.value, 31);
        slider.host = 32;
        tryCompare(slider, "value", 32);
        compare(slider.calls, [50, 31]);
    }

    function test_aHostThatAnswersInTheCall_data() {
        return [
            {
                "tag": "patience",
                "patience": 200
            },
            {
                "tag": "no patience",
                "patience": 0
            }
        ];
    }

    function test_aHostThatAnswersInTheCall(data) {
        const slider = make({
            "answer": value => Math.floor(value / 10) * 10
        });
        slider.link.patience = data.patience;
        slider.value = 57;
        compare(slider.calls, [57]);
        compare(slider.value, 50);
        slider.forceActiveFocus();
        keyClick(Qt.Key_Right);
        compare(slider.calls, [57, 55], "one call for a key");
        // The host keeps its value, so it tells no change.
        tryCompare(slider, "value", 50);
    }

    function test_aRefusalInTheCallShowsAtOnce() {
        const slider = make();
        slider.link.patience = 0;
        slider.value = 50;
        compare(slider.calls, [50]);
        compare(slider.value, 30);
    }

    function test_aKeyGivesOneCall_data() {
        return [
            {
                "tag": "live",
                "live": true
            },
            {
                "tag": "at the end",
                "live": false
            }
        ];
    }

    function test_aKeyGivesOneCall(data) {
        const slider = make();
        slider.link.live = data.live;
        slider.forceActiveFocus();
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Left);
        compare(slider.calls, [35, 30]);
        slider.host = 35;
        compare(slider.value, 30);
    }

    function test_aDrag_data() {
        return test_aKeyGivesOneCall_data();
    }

    function test_aDrag(data) {
        const slider = make();
        slider.link.live = data.live;
        mousePress(slider, 100, 15);
        mouseMove(slider, 120, 15);
        mouseMove(slider, 150, 15);
        const value = slider.value;
        verify(value > 60);
        compare(slider.calls.length > 0, data.live);
        // The host does not move the slider under the pointer.
        slider.host = 10;
        compare(slider.value, value);
        mouseRelease(slider, 150, 15);
        compare(slider.calls.filter(call => call === value).length, 1, "the last value gives one call");
        compare(slider.calls[slider.calls.length - 1], value);
        // The host has a different value since the last live call. The call at the end has no answer yet.
        compare(slider.value, data.live ? 10 : value);
    }

    function test_aNewSubjectEndsTheWaitAndTheDrag() {
        const slider = make({
            "subject": "one"
        });
        slider.value = 50;
        slider.subject = "two";
        compare(slider.value, 30);
        compare(slider.calls, [50]);
        slider.calls = [];
        mousePress(slider, 100, 15);
        mouseMove(slider, 120, 15);
        const count = slider.calls.length;
        slider.subject = "three";
        mouseMove(slider, 150, 15);
        mouseRelease(slider, 150, 15);
        compare(slider.calls.length, count);
        compare(slider.value, 30);
        slider.value = 40;
        compare(slider.calls.length, count + 1, "the next value goes to the new subject");
    }

    function test_aDisabledSliderGoesBack() {
        const slider = make({
            "enabled": false
        });
        slider.value = 50;
        compare(slider.value, 30);
        slider.link.step(5);
        compare(slider.calls, []);
    }

    function test_theRangeLimitsTheHost() {
        const slider = make({
            "host": 120
        });
        compare(slider.value, 100);
        slider.link.step(5);
        compare(slider.calls, [], "a step up does not lower the value");
        slider.to = 200;
        compare(slider.value, 120);
        slider.to = 80;
        compare(slider.value, 80);
        compare(slider.calls, []);
        slider.link.step(-5);
        compare(slider.calls, [75]);
    }

    // The slider opens at its value and does not move there.
    function test_theFirstValueIsNotAnimated() {
        const slider = createTemporaryObject(sliderComponent, testCase, {
            "host": 80
        });
        compare(slider.value, 80);
        compare(slider.fill, 80);
        wait(150);
        compare(slider.fills.filter(length => length !== 80 && length !== 0), []);
    }

    // The focus goes while a key is down, and the slider does not get the release.
    function test_theFocusGoesWhileAKeyIsDown() {
        const slider = make();
        slider.forceActiveFocus();
        keyPress(Qt.Key_Right);
        verify(slider.pressed);
        slider.focus = false;
        verify(!slider.pressed);
        keyRelease(Qt.Key_Right);
        compare(slider.calls, [35]);
        slider.host = 20;
        compare(slider.value, 20);
    }

    // At the end of the range the key does nothing. The host changes before its release.
    function test_aPressWithNoMoveGivesNoCall() {
        const slider = make({
            "host": 100
        });
        slider.forceActiveFocus();
        keyPress(Qt.Key_Right);
        slider.host = 20;
        keyRelease(Qt.Key_Right);
        compare(slider.calls, []);
        compare(slider.value, 20);
    }

    // The slider makes a value that is almost zero exactly zero.
    function test_aStepToZeroGivesOneCall() {
        const slider = make({
            "to": 1,
            "host": 0.15000000000000002
        });
        for (let i = 0; i < 3; ++i)
            slider.link.step(-0.05);
        compare(slider.calls.length, 3);
        compare(slider.value, 0);
    }

    function test_stepsAddUp() {
        const slider = make();
        slider.link.step(5);
        slider.link.step(5);
        slider.host = 35;
        slider.link.step(5);
        compare(slider.calls, [35, 40, 45]);
        compare(slider.value, 45);
    }
}
