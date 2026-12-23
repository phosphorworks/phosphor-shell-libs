// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Authentication, multi-output input, and responsive lock-screen composition.

import QtQuick
import QtTest
import Phosphor.Design as Design
import Phosphor.Lock
import Phosphor.Theme

TestCase {
    id: testCase

    name: "LockScreen"

    width: 1920
    height: 1080
    visible: true
    when: windowShown

    // A LockService stand-in: 0 Unlocked, 1 Locking, 2 Locked,
    // 3 Authenticating. unlock() moves to Authenticating and records the
    // password; the test then decides the outcome.
    Component {
        id: fakeLockComponent

        QtObject {
            id: fakeLock

            property int state: 2
            readonly property bool locked: state === 2 || state === 3
            property string lastPassword: ""
            property int unlockCalls: 0

            signal authenticationFailed(string reason)
            signal unlocked

            function unlock(password) {
                if (state !== 2)
                    return;
                unlockCalls += 1;
                lastPassword = password;
                state = 3;
            }
            function fail(reason) {
                state = 2;
                authenticationFailed(reason);
            }
            function succeed() {
                state = 0;
                unlocked();
            }
        }
    }

    // The real LockService does NOT go straight to `unlocked` on a correct
    // password. It enters Releasing, emits `aboutToUnlock` so the surfaces can
    // play their exit while the compositor lock is still held, and waits for
    // the controller to call `finishUnlock()`. The fake above models a service
    // WITHOUT that handshake (the fallback leg of onUnlocked); this one models
    // the production path, which nothing exercised.
    Component {
        id: fakeReleasingLockComponent

        QtObject {
            id: releasingLock

            property int state: 2
            readonly property bool locked: state === 2 || state === 3 || state === 4
            property string lastPassword: ""
            property int finishUnlockCalls: 0

            signal authenticationFailed(string reason)
            signal aboutToUnlock
            signal unlocked

            function unlock(password) {
                if (state !== 2)
                    return;
                lastPassword = password;
                state = 3;
            }
            function fail(reason) {
                state = 2;
                authenticationFailed(reason);
            }
            function succeed() {
                // Authenticating -> Releasing, surfaces still up and still locked.
                state = 4;
                aboutToUnlock();
            }
            function finishUnlock() {
                if (state !== 4)
                    return;
                finishUnlockCalls += 1;
                state = 0;
                unlocked();
            }
        }
    }

    Component {
        id: controllerComponent

        LockController {}
    }

    Component {
        id: screenComponent

        LockScreen {
            width: 1920
            height: 1080
        }
    }

    Component {
        id: keyboardComponent

        QtObject {
            property string layoutName: "English (US)"
            property string layoutCode: "US"
            property bool capsLock: false
        }
    }

    // The screen shows the short code, and a screen reader says the name.
    function test_keyboardLayoutShowsItsCode() {
        const s = makeScene();
        const keyboard = createTemporaryObject(keyboardComponent, testCase);
        s.screen.keyboard = keyboard;
        const layout = findChild(s.screen, "lockKeyboard");
        compare(layout.text, "US");
        verify(layout.Accessible.name.includes("English (US)"));
        keyboard.layoutCode = "";
        compare(layout.text, "English (US)");
    }

    function keyEvent(key, text, modifiers) {
        return {
            "key": key,
            "text": text === undefined ? "" : text,
            "modifiers": modifiers === undefined ? Qt.NoModifier : modifiers,
            "accepted": false
        };
    }

    function makeScene(lockComponent) {
        const lock = createTemporaryObject(lockComponent === undefined ? fakeLockComponent : lockComponent, testCase);
        const controller = createTemporaryObject(controllerComponent, testCase, {
            "lock": lock
        });
        const screen = createTemporaryObject(screenComponent, testCase, {
            "controller": controller,
            "userName": "test-user"
        });
        verify(screen);
        return {
            "lock": lock,
            "controller": controller,
            "screen": screen
        };
    }

    function init() {
        AppearanceStore.applyPreset("phosphor");
        AppearanceStore.setValue("lockLayout", "split");
        AppearanceStore.setValue("lockMedia", false);
        AppearanceStore.setValue("lockNotifications", true);
        AppearanceStore.setValue("motion", true);
    }

    function test_referenceComposition() {
        const s = makeScene();
        s.screen.width = 1440;
        s.screen.height = 900;
        const card = findChild(s.screen, "lockCard");
        const clock = findChild(s.screen, "lockClock");
        // The split layout has the clock at the left and the field at the
        // right, each in the middle of the height.
        fuzzyCompare(card.mapToItem(s.screen, card.width, 0).x, 1440 * 0.88, 1);
        fuzzyCompare(card.mapToItem(s.screen, 0, card.height / 2).y, 450, 1);
        fuzzyCompare(clock.mapToItem(s.screen, 0, 0).x, 1440 * 0.12, 1);
        fuzzyCompare(clock.mapToItem(s.screen, 0, clock.height / 2).y, 450, 1);
        // The centered layout has the clock above the field.
        AppearanceStore.setValue("lockLayout", "centered");
        verify(s.screen.centered);
        fuzzyCompare(card.mapToItem(s.screen, card.width / 2, 0).x, 720, 1);
        fuzzyCompare(clock.mapToItem(s.screen, clock.width / 2, 0).x, 720, 1);
        fuzzyCompare(clock.mapToItem(s.screen, 0, clock.height).y, 450 - 16, 1);
        fuzzyCompare(card.mapToItem(s.screen, 0, 0).y, 450 + 16, 1);
    }

    function test_smallOutputKeepsUnlockAndPowerReachable() {
        const s = makeScene();
        s.screen.width = 360;
        s.screen.height = 640;
        verify(s.screen.centered);
        const card = findChild(s.screen, "lockCard");
        verify(card.width <= 320);
        const power = findChild(s.screen, "lockPower");
        const at = power.mapToItem(s.screen, 0, 0);
        verify(at.x >= 0 && at.x + power.width <= 360);
        verify(at.y + power.height <= 640);
    }

    function test_shortOutputShowsTheWholeUnlockCard() {
        const s = makeScene();
        s.screen.width = 800;
        s.screen.height = 600;
        waitForRendering(s.screen);
        const card = findChild(s.screen, "lockCard");
        const power = findChild(s.screen, "lockPower");
        tryVerify(() => {
            const top = card.mapToItem(s.screen, 0, 0).y;
            return top >= 0 && top + card.height <= power.mapToItem(s.screen, 0, 0).y;
        }, 1000, "the field fits above the power button");
    }

    // The clock keeps its size on a short output that has the room.
    function test_aShortOutputKeepsTheLargeClock() {
        const s = makeScene();
        AppearanceStore.setValue("lockLayout", "centered");
        s.screen.width = 760;
        s.screen.height = 470;
        waitForRendering(s.screen);
        const clock = findChild(s.screen, "lockClock");
        const card = findChild(s.screen, "lockCard");
        compare(clock.timeSize, Design.Metrics.textDisplay);
        verify(clock.mapToItem(s.screen, 0, 0).y >= 0);
        verify(card.mapToItem(s.screen, 0, card.height).y <= findChild(s.screen, "lockPower").mapToItem(s.screen, 0, 0).y);
    }

    function test_sharedPasswordAcrossOutputsAndLongInput() {
        const s = makeScene();
        const second = createTemporaryObject(screenComponent, testCase, {
            controller: s.controller
        });
        s.controller.password = "p".repeat(200);
        compare(findChild(s.screen, "lockPassword").dotCount, 200);
        compare(findChild(second, "lockPassword").dotCount, 200);
        s.controller.password = "a🙂";
        s.controller.handleKey(keyEvent(Qt.Key_Backspace));
        compare(s.controller.password, "a");
        s.controller.clear();
        compare(findChild(second, "lockPassword").dotCount, 0);
    }

    function test_keyboardInputReachesReadyField() {
        const s = makeScene();
        s.screen.focusPassword();
        keyClick(Qt.Key_P);
        compare(s.controller.password, "p");
        keyClick(Qt.Key_Return);
        compare(s.lock.lastPassword, "p");
        s.lock.fail("That password didn’t match. Try again.");
        verify(findChild(s.screen, "lockPassword").activeFocus);
        keyClick(Qt.Key_X);
        compare(s.controller.password, "x");
        keyClick(Qt.Key_Escape);
        compare(s.controller.password, "");
        verify(s.controller.locked);
    }

    function test_typingFillsTheSharedField() {
        const s = makeScene();
        const c = s.controller;
        compare(c.phase, "idle");
        verify(c.handleKey(keyEvent(Qt.Key_A, "a")));
        verify(c.handleKey(keyEvent(Qt.Key_B, "b")));
        compare(c.password, "ab");
        verify(c.handleKey(keyEvent(Qt.Key_Backspace)));
        compare(c.password, "a");
        // Control chords and modifier-only keys are not password input.
        verify(!c.handleKey(keyEvent(Qt.Key_C, "\u0003", Qt.ControlModifier)));
        verify(!c.handleKey(keyEvent(Qt.Key_Shift, "")));
        compare(c.password, "a");
        verify(c.handleKey(keyEvent(Qt.Key_Escape)));
        compare(c.password, "");
    }

    function test_enterSubmitsAndTheEdgeGoesBlue() {
        const s = makeScene();
        const c = s.controller;
        // Enter on an empty field submits nothing.
        c.handleKey(keyEvent(Qt.Key_Return));
        compare(s.lock.unlockCalls, 0);
        c.handleKey(keyEvent(Qt.Key_P, "p"));
        c.handleKey(keyEvent(Qt.Key_W, "w"));
        c.handleKey(keyEvent(Qt.Key_Return));
        compare(s.lock.unlockCalls, 1);
        compare(s.lock.lastPassword, "pw");
        compare(c.phase, "authenticating");
        // Nothing gets typed while PAM is thinking.
        verify(!c.handleKey(keyEvent(Qt.Key_X, "x")));
        compare(c.password, "pw");
        // The check is the accent. Only keyboard focus is the focus role.
        const findField = item => {
            if (item.edgeColor !== undefined && item.dotCount !== undefined)
                return item;
            for (let i = 0; i < item.children.length; ++i) {
                const found = findField(item.children[i]);
                if (found)
                    return found;
            }
            return null;
        };
        const field = findField(s.screen);
        verify(field !== null);
        testCase.forceActiveFocus();
        verify(!field.activeFocus);
        verify(Qt.colorEqual(field.edgeColor, Design.Theme.accent), "the edge of a check without focus is " + field.edgeColor);
        field.forceActiveFocus();
        verify(Qt.colorEqual(field.edgeColor, Design.Theme.focus));
    }

    function test_failureClearsAndShowsTheReason() {
        const s = makeScene();
        const c = s.controller;
        const failedSpy = createTemporaryObject(spyComponent, testCase, {
            "target": c,
            "signalName": "failed"
        });
        c.handleKey(keyEvent(Qt.Key_P, "p"));
        c.submit();
        s.lock.fail("Wrong password");
        compare(c.phase, "error");
        compare(c.errorText, "Wrong password");
        compare(c.password, "");
        compare(failedSpy.count, 1);
        verify(c.locked);
        // The next key clears the error.
        c.handleKey(keyEvent(Qt.Key_Q, "q"));
        compare(c.phase, "idle");
        compare(c.errorText, "");
    }

    function test_successDismissesThenReleasesTheSurfaces() {
        const s = makeScene();
        const c = s.controller;
        const dismissedSpy = createTemporaryObject(spyComponent, testCase, {
            "target": c,
            "signalName": "dismissed"
        });
        verify(c.surfacesWanted);
        c.handleKey(keyEvent(Qt.Key_P, "p"));
        c.submit();
        s.lock.succeed();
        // The lock is gone but the surfaces stay for the dismiss.
        verify(!c.locked);
        compare(c.phase, "dismissing");
        verify(c.surfacesWanted);
        verify(!c.handleKey(keyEvent(Qt.Key_X, "x")));
        tryCompare(dismissedSpy, "count", 1);
        verify(!c.surfacesWanted);
        compare(c.password, "");
        compare(c.phase, "idle");
    }

    function test_releaseHandshakeHoldsTheLockUntilTheExitHasPlayed() {
        const s = makeScene(fakeReleasingLockComponent);
        const c = s.controller;
        const dismissedSpy = createTemporaryObject(spyComponent, testCase, {
            "target": c,
            "signalName": "dismissed"
        });
        c.handleKey(keyEvent(Qt.Key_P, "p"));
        c.submit();
        compare(s.lock.lastPassword, "p");
        s.lock.succeed();
        // Releasing: the compositor lock is STILL held, the surfaces are still
        // up, and the controller has not let go yet.
        compare(c.phase, "dismissing");
        verify(c.locked, "the session is still locked while the exit plays");
        verify(c.surfacesWanted);
        compare(s.lock.finishUnlockCalls, 0, "the lock is not released before the exit");
        verify(!c.handleKey(keyEvent(Qt.Key_X, "x")), "no input during the dismiss");
        // Once the exit has played the controller releases the lock, exactly
        // once, and only then do the surfaces go.
        tryCompare(dismissedSpy, "count", 1);
        compare(s.lock.finishUnlockCalls, 1);
        verify(!c.locked);
        verify(!c.surfacesWanted);
        compare(c.password, "");
        compare(c.phase, "idle");
    }

    function test_altGrCharactersReachThePassword() {
        // A German layout's "@" is AltGr+Q; a Polish "ą" is AltGr+A. Both must
        // land, or those users cannot type their password at all.
        const c = makeScene().controller;
        c.handleKey(keyEvent(Qt.Key_Q, "@", Qt.GroupSwitchModifier));
        // The platforms that spell AltGr as Control+Alt must work too.
        c.handleKey(keyEvent(Qt.Key_A, "ą", Qt.ControlModifier | Qt.AltModifier));
        compare(c.password, "@ą");
        // A real command chord still contributes nothing.
        verify(!c.handleKey(keyEvent(Qt.Key_C, "\u0003", Qt.ControlModifier)));
        compare(c.password, "@ą");
    }

    function test_clockIsTabularTime() {
        const s = makeScene();
        verify(/^\d\d:\d\d$/.test(s.screen.clockText));
    }

    function test_idle_and_dismissing_omit_state_telling_text() {
        const s = makeScene(fakeReleasingLockComponent);
        const msg = findChild(s.screen, "lockMessage");
        verify(msg !== null);
        compare(s.controller.phase, "idle");
        compare(msg.text, "", "idle phase shows no state-telling text");

        s.controller.handleKey(keyEvent(Qt.Key_P, "p"));
        s.controller.submit();
        compare(s.controller.phase, "authenticating");
        compare(msg.text, "", "the spinner of the field shows the check");
        verify(findChild(s.screen, "lockSpinner").visible);
        verify(findChild(s.screen, "lockPassword").Accessible.description.length > 0, "a screen reader hears the check");

        s.lock.fail("Incorrect password");
        compare(s.controller.phase, "error");
        compare(msg.text, "Incorrect password");
        verify(!findChild(s.screen, "lockSpinner").visible);
        verify(Qt.colorEqual(findChild(s.screen, "lockPassword").edgeColor, Design.Theme.danger));

        s.controller.handleKey(keyEvent(Qt.Key_P, "p"));
        s.controller.submit();
        s.lock.succeed();
        compare(s.controller.phase, "dismissing");
        compare(msg.text, "", "dismissing phase shows no state-telling text");
    }

    Component {
        id: batteryComponent

        QtObject {
            property QtObject displayDevice: QtObject {
                property bool isPresent: true
                property real percentage: 82
            }
        }
    }

    function test_the_battery_shows_and_a_low_one_is_red() {
        const s = makeScene();
        const row = findChild(s.screen, "lockBattery");
        verify(!row.visible, "a computer with no battery shows none");
        const battery = createTemporaryObject(batteryComponent, testCase);
        s.screen.battery = battery;
        verify(row.visible);
        compare(row.level, 82);
        verify(!row.low);
        battery.displayDevice.percentage = 9;
        verify(row.low);
        verify(Qt.colorEqual(findChild(row, "lockBatteryIcon").color, Design.Theme.danger));
        battery.displayDevice.isPresent = false;
        verify(!row.visible);
    }

    // The screen has the clock, the field and values, and no sentence.
    function test_the_locked_screen_has_no_sentence() {
        const s = makeScene();
        const texts = [];
        const walk = item => {
            if (item.visible && typeof item.text === "string" && item.text !== "" && item.font !== undefined)
                texts.push(item.text);
            for (let i = 0; i < item.children.length; ++i)
                walk(item.children[i]);
        };
        walk(s.screen);
        verify(texts.includes("Password for test-user"), texts.join(" | "));
        for (const text of texts)
            verify(!/PHOSPHOR|WELCOME|session|windows|Esc/i.test(text), text);
    }

    Component {
        id: spyComponent

        SignalSpy {}
    }
}
