// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Design as Design
import Phosphor.Lock
import Phosphor.Theme
import Phosphor.Widgets

TestCase {
    id: testCase
    name: "LockControls"
    width: 1440
    height: 900
    visible: true
    when: windowShown
    // The text size of the design comes from the settings, as in a shell.
    ThemeSync {}
    Component {
        id: sessionComponent
        QtObject {
            property int canSuspend: 1
            property int canHibernate: 1
            property int canReboot: 1
            property int canPowerOff: 1
            property bool shutdownBlocked: false
            property bool sleepBlocked: false
            property int sleeps: 0
            property int hibernations: 0
            property int reboots: 0
            property int shutdowns: 0
            function refreshCapabilities() {
            }
            function suspend() {
                ++sleeps;
            }
            function hibernate() {
                ++hibernations;
            }
            function reboot() {
                ++reboots;
            }
            function powerOff() {
                ++shutdowns;
            }
        }
    }
    Component {
        id: endingComponent
        QtObject {
            property var asker: null
            property var last: null
            property bool onlyApps: true
            property int count: 1
            property var requests: []
            property int goesOn: 0
            property int cancels: 0
            signal failed(menu: var, id: string, reason: string)
            signal ended(menu: var)
            function request(id, menu) {
                if (last && last !== menu) {
                    asker = null;
                    ended(last);
                }
                requests = requests.concat(id);
                last = menu;
            }
            function hold() {
                asker = last;
            }
            function goOn(menu) {
                if (menu !== last)
                    return;
                ++goesOn;
                asker = null;
            }
            function cancel(menu) {
                if (menu !== last)
                    return;
                ++cancels;
                asker = null;
                last = null;
            }
        }
    }
    Component {
        id: powerComponent
        LockPowerMenu {
            x: 1200
            y: 820
        }
    }
    Component {
        id: fieldComponent
        LockAuthField {
            property QtObject state: QtObject {
                property string phase: "idle"
                property string password: ""
                property string errorText: ""
            }
            x: 100
            y: 100
            controller: state
        }
    }
    Component {
        id: screenComponent
        LockScreen {
            width: 1440
            height: 900
        }
    }
    Component {
        id: playerComponent
        QtObject {
            property string identity: "Test player"
            property string trackTitle: "Private song"
            property string trackArtist: "Private artist"
            property string trackArtUrl: ""
            property bool isPlaying: true
            property bool canControl: true
            property bool canGoPrevious: false
            property bool canGoNext: true
            property bool canPlay: true
            property bool canPause: true
            property int nextCalls: 0
            property int previousCalls: 0
            property int toggleCalls: 0
            function next() {
                ++nextCalls;
            }
            function previous() {
                ++previousCalls;
            }
            function togglePlaying() {
                ++toggleCalls;
                isPlaying = !isPlaying;
            }
        }
    }
    function cleanup() {
        pluralForms.drop();
    }
    function init() {
        AppearanceStore.setValue("lockLayout", "split");
        AppearanceStore.setValue("lockMedia", false);
        AppearanceStore.setValue("lockNotifications", true);
        AppearanceStore.setValue("motion", false);
        AppearanceStore.setValue("textScale", 100);
    }
    function test_powerRequiresExplicitConfirmationAndRechecksCapability() {
        const session = createTemporaryObject(sessionComponent, testCase);
        const power = createTemporaryObject(powerComponent, testCase, {
            session: session
        });
        mouseClick(findChild(power, "lockPowerButton"));
        verify(power.open);
        verify(waitForRendering(power));
        mouseClick(findChild(power, "lockAction-reboot"));
        verify(waitForRendering(power));
        compare(session.reboots, 0);
        mouseClick(findChild(power, "lockPowerCancel"));
        verify(!power.open);
        compare(session.reboots, 0);
        mouseClick(findChild(power, "lockPowerButton"));
        verify(waitForRendering(power));
        mouseClick(findChild(power, "lockAction-reboot"));
        verify(waitForRendering(power));
        session.canReboot = 2;
        mouseClick(findChild(power, "lockPowerConfirm"));
        compare(session.reboots, 0);
        session.canReboot = 1;
        mouseClick(findChild(power, "lockPowerConfirm"));
        compare(session.reboots, 1);
        verify(!power.open);
        mouseClick(findChild(power, "lockPowerButton"));
        verify(waitForRendering(power));
        mouseClick(findChild(power, "lockAction-suspend"));
        compare(session.sleeps, 1);
        compare(session.shutdowns, 0);
        verify(!power.open);
    }
    // The menu after the user confirmed @p id.
    function confirmed(session, ending, id) {
        const power = createTemporaryObject(powerComponent, testCase, {
            session: session,
            ending: ending
        });
        mouseClick(findChild(power, "lockPowerButton"));
        verify(waitForRendering(power));
        mouseClick(findChild(power, "lockAction-" + id));
        verify(waitForRendering(power));
        compare(ending.requests.length, 0);
        mouseClick(findChild(power, "lockPowerConfirm"));
        return power;
    }
    function test_theMessageNamesNoAppAndNoProgram_data() {
        return [
            {
                tag: "an app",
                id: "reboot",
                onlyApps: true,
                count: 1,
                title: "An app has unsaved work",
                accept: "Restart anyway"
            },
            {
                tag: "two apps",
                id: "powerOff",
                onlyApps: true,
                count: 2,
                title: "2 apps have unsaved work",
                accept: "Shut down anyway"
            },
            {
                tag: "a program, restart",
                id: "reboot",
                onlyApps: false,
                count: 0,
                title: "A program is blocking the restart",
                accept: ""
            },
            {
                tag: "a program and an app, shutdown",
                id: "powerOff",
                onlyApps: false,
                count: 1,
                title: "A program is blocking the shutdown",
                accept: ""
            }
        ];
    }
    function test_theMessageNamesNoAppAndNoProgram(data) {
        const session = createTemporaryObject(sessionComponent, testCase);
        const ending = createTemporaryObject(endingComponent, testCase, {
            onlyApps: data.onlyApps,
            count: data.count
        });
        const power = confirmed(session, ending, data.id);
        compare(ending.requests, [data.id.toLowerCase()]);
        compare(session.reboots + session.shutdowns, 0);
        // The apps have their time to save. A second press does nothing.
        verify(power.open);
        verify(!findChild(power, "lockPowerConfirm").enabled);
        verify(findChild(power, "lockPowerCancel").activeFocus);

        ending.hold();
        const message = findChild(power, "lockPowerMessage");
        verify(message.visible);
        compare(message.title, data.title);
        compare(message.text, "");
        compare(message.acceptText, data.accept);
        compare(message.rejectText, "Cancel");
        verify(message.activeFocus);
        keyClick(Qt.Key_Return);
        compare(ending.cancels, 1);
        compare(ending.goesOn, 0);
        verify(!power.open);
    }
    function test_theMessageHasTheTextSizeOfTheUser() {
        const session = createTemporaryObject(sessionComponent, testCase);
        const ending = createTemporaryObject(endingComponent, testCase);
        const power = confirmed(session, ending, "reboot");
        ending.hold();
        const title = findChild(findChild(power, "lockPowerMessage"), "title");
        const normal = title.font.pixelSize;
        verify(AppearanceStore.setValue("textScale", 115));
        compare(title.font.pixelSize, Math.round(normal * 1.15));
    }
    function test_onlyTheButtonGoesOn() {
        const session = createTemporaryObject(sessionComponent, testCase);
        const ending = createTemporaryObject(endingComponent, testCase);
        const power = confirmed(session, ending, "reboot");
        ending.hold();
        const message = findChild(power, "lockPowerMessage");
        keyClick(Qt.Key_Space);
        compare(ending.goesOn, 0);
        keyClick(Qt.Key_Tab);
        verify(findChild(message, "accept").activeFocus);
        keyClick(Qt.Key_Return);
        compare(ending.goesOn, 1);
        compare(ending.cancels, 0);
        verify(power.open);
        // A program can start to block now.
        ending.onlyApps = false;
        ending.hold();
        verify(message.visible);
        compare(message.title, "A program is blocking the restart");
        keyClick(Qt.Key_Escape);
        compare(ending.cancels, 1);
        verify(!power.open);
    }
    // The apps save, or logind works after "anyway". Return is on Cancel in both cases.
    function test_returnCancelsDuringTheWait_data() {
        return [
            {
                tag: "the apps save",
                anyway: false
            },
            {
                tag: "after anyway",
                anyway: true
            }
        ];
    }
    function test_returnCancelsDuringTheWait(data) {
        const session = createTemporaryObject(sessionComponent, testCase);
        const ending = createTemporaryObject(endingComponent, testCase);
        const power = confirmed(session, ending, "reboot");
        if (data.anyway) {
            ending.hold();
            keyClick(Qt.Key_Tab);
            keyClick(Qt.Key_Return);
            compare(ending.goesOn, 1);
        }
        compare(ending.cancels, 0);
        verify(findChild(power, "lockPowerCancel").activeFocus);
        keyClick(Qt.Key_Return);
        compare(ending.cancels, 1);
        verify(!power.open);
    }
    // The held Return of "Restart anyway" does not cancel, although Cancel has the keyboard then.
    function test_aHeldReturnDoesNotTakeTheNextButton() {
        const session = createTemporaryObject(sessionComponent, testCase);
        const ending = createTemporaryObject(endingComponent, testCase);
        const power = confirmed(session, ending, "reboot");
        ending.hold();
        keyClick(Qt.Key_Tab);
        heldKey.hold(power, Qt.Key_Return);
        compare(ending.goesOn, 1);
        verify(findChild(power, "lockPowerCancel").activeFocus);
        compare(ending.cancels, 0);
        heldKey.hold(power, Qt.Key_Return);
        compare(ending.cancels, 1);
    }
    // The button with the keyboard goes when a program starts to block. Return then cancels.
    function test_aProgramTakesTheButtonAway() {
        const session = createTemporaryObject(sessionComponent, testCase);
        const ending = createTemporaryObject(endingComponent, testCase);
        const power = confirmed(session, ending, "reboot");
        ending.hold();
        const message = findChild(power, "lockPowerMessage");
        keyClick(Qt.Key_Tab);
        verify(findChild(message, "accept").activeFocus);
        ending.onlyApps = false;
        verify(message.activeFocus);
        verify(message.visualFocus);
        // Without a ring on the button, the card shows none.
        ending.onlyApps = true;
        findChild(message, "accept").forceActiveFocus(Qt.MouseFocusReason);
        ending.onlyApps = false;
        verify(message.activeFocus);
        verify(!message.visualFocus);
        keyClick(Qt.Key_Return);
        compare(ending.goesOn, 0);
        compare(ending.cancels, 1);
        verify(!power.open);
    }
    function test_theMessageClosesWithTheLastHolder() {
        const session = createTemporaryObject(sessionComponent, testCase);
        const ending = createTemporaryObject(endingComponent, testCase);
        const power = confirmed(session, ending, "reboot");
        ending.hold();
        ending.asker = null;
        ending.ended(power);
        verify(!power.open);
        compare(ending.goesOn, 0);
        compare(ending.cancels, 0);
    }
    // The menus of two monitors share the host. The one that asks last has the message.
    function test_twoMonitors_data() {
        return [
            {
                tag: "the same action",
                id: "reboot"
            },
            {
                tag: "another action",
                id: "powerOff"
            }
        ];
    }
    function test_twoMonitors(data) {
        const session = createTemporaryObject(sessionComponent, testCase);
        const ending = createTemporaryObject(endingComponent, testCase);
        const first = confirmed(session, ending, "reboot");
        ending.hold();
        verify(findChild(first, "lockPowerMessage").visible);
        const second = createTemporaryObject(powerComponent, testCase, {
            session: session,
            ending: ending
        });
        second.open = true;
        second.pending = data.id;
        second.invoke(second.actions.find(action => action.id === data.id), true);
        verify(!first.open);
        compare(ending.cancels, 0);
        ending.hold();
        verify(findChild(second, "lockPowerMessage").visible);
        verify(!findChild(first, "lockPowerMessage").visible);
        first.close();
        compare(ending.cancels, 0);
        ending.failed(second, data.id.toLowerCase(), "The system refused it.");
        verify(second.hasMessage);
        verify(!first.open);
    }
    function test_aFailureShowsItsReason() {
        const session = createTemporaryObject(sessionComponent, testCase);
        const ending = createTemporaryObject(endingComponent, testCase);
        const power = createTemporaryObject(powerComponent, testCase, {
            session: session,
            ending: ending
        });
        const sleep = () => {
            mouseClick(findChild(power, "lockPowerButton"));
            verify(waitForRendering(power));
            mouseClick(findChild(power, "lockAction-suspend"));
        };
        sleep();
        compare(ending.requests, ["suspend"]);
        compare(session.sleeps, 0);
        verify(!power.open);
        ending.failed(power, "reboot", "Not of this action.");
        ending.failed(null, "suspend", "Not of this menu.");
        verify(!power.open);
        ending.failed(power, "suspend", "A program is blocking it.");
        verify(power.open);
        const message = findChild(power, "lockPowerMessage");
        compare(message.title, "Could not sleep");
        compare(message.text, "A program is blocking it.");
        compare(message.acceptText, "");
        compare(message.rejectText, "Close");
        keyClick(Qt.Key_Escape);
        verify(!power.open);

        // A sleep that is over does not stop the next action.
        sleep();
        mouseClick(findChild(power, "lockPowerButton"));
        verify(waitForRendering(power));
        verify(!message.visible);
        mouseClick(findChild(power, "lockAction-reboot"));
        verify(waitForRendering(power));
        verify(findChild(power, "lockPowerConfirm").enabled);
    }
    // 4 is the answer of systemd 256 and 257 for a block, and 5 is the one of systemd 263.
    function test_aBlockHidesNoAction() {
        const session = createTemporaryObject(sessionComponent, testCase, {
            canReboot: 5,
            canPowerOff: 4,
            canSuspend: 4,
            canHibernate: 3
        });
        const ending = createTemporaryObject(endingComponent, testCase);
        const power = createTemporaryObject(powerComponent, testCase, {
            session: session
        });
        mouseClick(findChild(power, "lockPowerButton"));
        const shown = () => ["suspend", "hibernate", "reboot", "powerOff"].filter(id => findChild(power, "lockAction-" + id).visible);
        // Without a host, a press could not tell the reason.
        compare(shown(), []);
        power.ending = ending;
        compare(shown(), ["reboot"]);
        session.shutdownBlocked = true;
        compare(shown(), ["reboot", "powerOff"]);
        session.sleepBlocked = true;
        compare(shown(), ["suspend", "reboot", "powerOff"]);
    }
    function test_hibernateShowsOnlyWhenTheComputerCanDoIt() {
        const session = createTemporaryObject(sessionComponent, testCase);
        const power = createTemporaryObject(powerComponent, testCase, {
            session: session
        });
        mouseClick(findChild(power, "lockPowerButton"));
        verify(findChild(power, "lockAction-hibernate").visible);
        // Hibernate that needs an authorization cannot run on a locked screen.
        for (const answer of [0, 2, 3, 4]) {
            session.canHibernate = answer;
            verify(!findChild(power, "lockAction-hibernate").visible, "the answer is " + answer);
        }
        session.canHibernate = 1;
        verify(waitForRendering(power));
        mouseClick(findChild(power, "lockAction-hibernate"));
        compare(session.hibernations, 1);
        compare(session.sleeps, 0);
        verify(!power.open);
    }
    // An answer of the system can come while the user has the keyboard in the menu.
    function test_aNewAnswerLeavesTheFocusInTheMenu() {
        const session = createTemporaryObject(sessionComponent, testCase);
        const power = createTemporaryObject(powerComponent, testCase, {
            session: session
        });
        mouseClick(findChild(power, "lockPowerButton"));
        const row = id => findChild(power, "lockAction-" + id).children[0];
        row("hibernate").forceActiveFocus(Qt.TabFocusReason);
        session.canSuspend = 2;
        verify(row("hibernate").activeFocus);
        session.canHibernate = 2;
        verify(row("reboot").activeFocus, "the next action");
        verify(row("reboot").visualFocus, "with its ring");
        session.canPowerOff = 2;
        verify(row("reboot").activeFocus);
        session.canReboot = 2;
        verify(findChild(power, "lockPowerButton").activeFocus, "no action is left");
    }
    function test_lockedMenuOmitsActionsNeedingExternalAuthorization() {
        const session = createTemporaryObject(sessionComponent, testCase, {
            canSuspend: 4,
            canHibernate: 0,
            canReboot: 0,
            canPowerOff: 3
        });
        const power = createTemporaryObject(powerComponent, testCase, {
            session: session
        });
        mouseClick(findChild(power, "lockPowerButton"));
        verify(!findChild(power, "lockAction-suspend").visible);
        verify(!findChild(power, "lockAction-reboot").visible);
        verify(!findChild(power, "lockAction-powerOff").visible);
        compare(session.sleeps, 0);
    }
    function test_thePasswordFieldShowsThePointer() {
        const field = createTemporaryObject(fieldComponent, testCase);
        const ground = findChild(field, "lockFieldGround");
        mouseMove(testCase, 1, 1);
        tryVerify(() => Qt.colorEqual(ground.color, Design.Theme.field));
        mouseMove(field, field.width / 2, field.height / 2);
        tryVerify(() => Qt.colorEqual(ground.color, Design.Theme.track));
        // The check of the password starts below the pointer.
        field.state.phase = "authenticating";
        tryVerify(() => Qt.colorEqual(ground.color, Design.Theme.field));
    }
    function test_theNumberOfNotificationsHasItsPluralForm() {
        const name = notificationCount => {
            const screen = createTemporaryObject(screenComponent, testCase, {
                notificationCount
            });
            return findChild(screen, "lockNotificationCount").Accessible.name;
        };
        compare(name(3), "3 notifications");
        pluralForms.use("LockScreen");
        compare(name(1), "1 notification");
        compare(name(3), "few: 3 notifications");
        compare(name(5), "many: 5 notifications");
    }
    function test_mediaIsOptInAndTransportRespectsCapabilities() {
        const player = createTemporaryObject(playerComponent, testCase);
        const screen = createTemporaryObject(screenComponent, testCase, {
            player: player,
            notificationCount: 3
        });
        compare(findChild(screen, "lockMedia"), null);
        verify(findChild(screen, "lockNotificationCount").visible);
        AppearanceStore.setValue("lockMedia", true);
        tryVerify(() => findChild(screen, "lockMedia") !== null);
        waitForPolish(screen);
        waitForRendering(screen);
        verify(!findChild(screen, "lockPrevious").enabled);
        mouseClick(findChild(screen, "lockNext"));
        compare(player.nextCalls, 1);
        mouseClick(findChild(screen, "lockPlay"));
        compare(player.toggleCalls, 1);
        compare(player.isPlaying, false);
        compare(player.previousCalls, 0);
        AppearanceStore.setValue("lockMedia", false);
        tryCompare(screen, "showMedia", false);
        tryVerify(() => findChild(screen, "lockMedia") === null);
        AppearanceStore.setValue("lockNotifications", false);
        verify(!findChild(screen, "lockNotificationCount").visible);
    }
}
