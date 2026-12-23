// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import QtTest
import Phosphor.Design as Design
import Phosphor.Notifications

TestCase {
    id: testCase

    name: "NotificationCenter"
    when: windowShown
    width: 480
    height: 760
    visible: true

    Component {
        id: backendComp

        QtObject {
            id: backend

            property var rows: []
            property int count: 0
            property int unreadCount: 0
            property bool doNotDisturb: false
            property bool serverActive: true
            property bool canUndo: false

            property var dismissed: []
            property var cleared: []

            signal entriesChanged

            function setExpiryPaused(id: int, paused: bool, holder: string): void {
            }
            function dismiss(id: int): void {
                dismissed = dismissed.concat([id]);
            }
            function clearGroup(ids: var): void {
                cleared = ids;
            }
            function presentation(unreadOnly: bool, byApp: bool, expandedGroups: var): var {
                return backend.rows;
            }
        }
    }

    Component {
        id: rulesComp

        NotificationRulesModel {}
    }

    Component {
        id: centerComp

        NotificationCenter {
            width: 444
            height: 680
        }
    }

    function card(id: int, over: var): var {
        return {
            "kind": "notification",
            "key": "n" + id,
            "payload": Object.assign({
                "id": id,
                "appName": "Builder",
                "summary": "Build " + id,
                "body": "It is ready.",
                "live": true,
                "unread": true,
                "actions": []
            }, over ?? {})
        };
    }

    // The panel is as high as its cards, and never higher than the screen.
    function test_the_height_follows_the_content() {
        const backend = createTemporaryObject(backendComp, testCase);
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend,
            "maximumHeight": 500
        });
        waitForPolish(center);
        const empty = center.implicitHeight;
        verify(empty < 140, "the empty panel is " + empty + " px high");
        verify(findChild(center, "notificationEmpty").visible);
        backend.count = 1;
        backend.rows = [card(1)];
        backend.entriesChanged();
        tryVerify(() => center.implicitHeight > empty);
        verify(!findChild(center, "notificationEmpty").visible);
        const one = center.implicitHeight;
        verify(one < 200, "one card is " + one + " px high");
        backend.rows = Array.from({
            "length": 20
        }, (item, at) => card(at + 1));
        backend.entriesChanged();
        tryCompare(center, "implicitHeight", 500);
    }

    // The rules page sets its own height.
    function test_the_rules_page_sets_the_height() {
        const backend = createTemporaryObject(backendComp, testCase);
        const rules = createTemporaryObject(rulesComp, testCase);
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend,
            "rulesModel": rules,
            "maximumHeight": 600
        });
        center.showingRules = true;
        const panel = findChild(center, "notificationRulesPanel");
        tryVerify(() => panel.implicitHeight > 0 && center.implicitHeight === Math.min(600, panel.implicitHeight));
        verify(center.implicitHeight < 400, "the page is " + center.implicitHeight + " px high");
    }

    // The user must know that another program shows the notifications.
    function test_another_program_is_named() {
        const backend = createTemporaryObject(backendComp, testCase, {
            "serverActive": false
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        verify(findChild(center, "notificationElsewhere").visible);
        verify(!findChild(center, "notificationEmpty").visible);
        backend.serverActive = true;
        verify(!findChild(center, "notificationElsewhere").visible);
        verify(findChild(center, "notificationEmpty").visible);
    }

    // The small controls keep their function.
    function test_the_controls_change_the_state() {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 1,
            "unreadCount": 1,
            "rows": [card(1)]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        waitForRendering(center);
        mouseClick(findChild(center, "notificationDnd"));
        verify(backend.doNotDisturb);
        backend.doNotDisturb = false;
        verify(!findChild(center, "notificationDnd").checked, "a change of the backend shows");
        mouseClick(findChild(center, "notificationUnreadFilter"));
        verify(center.unreadOnly);
        mouseClick(findChild(center, "notificationUnreadFilter"));
        verify(!center.unreadOnly);
    }

    function test_the_small_controls_have_a_tooltip_data() {
        return ["notificationDnd", "notificationRulesButton", "notificationUnreadFilter", "notificationMarkAllRead"].map(name => ({
                    "tag": name
                }));
    }
    function test_the_small_controls_have_a_tooltip(data) {
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": createTemporaryObject(backendComp, testCase, {
                "count": 1,
                "unreadCount": 1,
                "rows": [card(1)]
            }),
            "rulesModel": createTemporaryObject(rulesComp, testCase)
        });
        waitForRendering(center);
        const button = findChild(center, data.tag);
        verify(button.visible);
        const tip = findChild(button, "notificationButtonTip");
        verify(!tip.visible);
        // The offscreen platform has no hover effects by default.
        button.hoverEnabled = true;
        mouseMove(button, button.width / 2, button.height / 2);
        tryVerify(() => tip.visible);
        compare(tip.text, button.text);
        compare(tip.contentItem.font.weight, Design.Metrics.weightBody);
        mouseMove(testCase, testCase.width - 1, testCase.height - 1);
        tryVerify(() => !tip.visible);
    }

    // The cards of one app are a stack. A press opens it, and the dismiss
    // button of a closed stack clears each of its cards.
    function test_a_press_opens_a_stack() {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 4,
            "rows": [card(4, {
                    "groupKey": "today/builder",
                    "groupIds": [4, 3, 2, 1]
                })]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        tryVerify(() => findChild(center, "notificationEarlier") !== null);
        verify(waitForRendering(center));
        const button = findChild(center, "notificationEarlier");
        verify(findChild(center, "notificationTally").visible);
        compare(button.text, "Earlier notifications: 3");
        mouseClick(findChild(center, "notificationTitle"));
        compare(center.expandedGroups, ["today/builder"]);
        compare(button.text, "Show fewer notifications");
        findChild(center, "dismissNotification").clicked();
        compare(backend.dismissed, [4], "an open stack loses one card");
        button.clicked();
        compare(center.expandedGroups, []);

        // A card that is open closes with its stack.
        button.clicked();
        let cardItem = findChild(center, "notificationTitle");
        while (cardItem.expandable === undefined)
            cardItem = cardItem.parent;
        cardItem.expanded = true;
        cardItem.replying = true;
        const reply = findChild(center, "notificationReply");
        reply.forceActiveFocus();
        verify(reply.activeFocus);
        button.clicked();
        verify(!cardItem.expanded);
        verify(!cardItem.replying);
        verify(!reply.activeFocus);
        findChild(center, "dismissNotification").clicked();
        compare(backend.cleared, [4, 3, 2, 1]);
    }

    // The cards of an open stack are 6 px apart, and two stacks are 8 px apart.
    function test_theCardsOfAnOpenStackAreCloserTogether() {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 4,
            "rows": [card(4, {
                    "groupKey": "today/builder",
                    "groupIds": [4, 3]
                }), card(3, {}), card(2, {})]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend,
            "expandedGroups": ["today/builder"]
        });
        const list = findChild(center, "notificationHistory");
        tryCompare(list, "count", 3);
        tryVerify(() => list.itemAtIndex(2) !== null);
        compare([0, 1, 2].map(index => list.itemAtIndex(index).gapAbove), [0, 6, 8]);
        const cards = [0, 1, 2].map(index => findChild(list.itemAtIndex(index), "notificationTitle"));
        const place = index => cards[index].mapToItem(list.contentItem, 0, 0).y;
        const high = list.itemAtIndex(0).height;
        fuzzyCompare(place(1) - place(0), high + 6, 0.5);
        fuzzyCompare(place(2) - place(1), high + 8, 0.5);
    }

    // The next card gets the stack when the first one goes. The user can read it.
    function test_an_open_card_stays_open_when_it_becomes_the_first() {
        const group = ids => ({
                    "groupKey": "today/builder",
                    "groupIds": ids
                });
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 3,
            "rows": [card(3, group([3, 2, 1])), card(2), card(1)]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend,
            "expandedGroups": ["today/builder"]
        });
        const find = (item, id) => {
            if (item.expandable !== undefined && item.notification.id === id)
                return item;
            for (const child of item.children) {
                const found = find(child, id);
                if (found)
                    return found;
            }
            return null;
        };
        tryVerify(() => find(center, 2) !== null);
        const second = find(center, 2);
        second.expanded = true;
        backend.count = 2;
        backend.rows = [card(2, group([2, 1])), card(1)];
        backend.entriesChanged();
        tryCompare(second, "stackCount", 2);
        verify(second.expanded);
    }

    // A closed card has one line of text and a small picture.
    function test_a_press_opens_a_card() {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 1,
            "rows": [card(1, {
                    "body": "Archive drive disconnected. Reconnect it to finish the backup that started at 14:02. ".repeat(2),
                    "actions": [
                        {
                            "key": "retry",
                            "label": "Try again"
                        }
                    ]
                })]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        tryVerify(() => findChild(center, "notificationMessage") !== null);
        verify(waitForRendering(center));
        const message = findChild(center, "notificationMessage");
        const action = findChild(center, "notificationAction");
        compare(message.lineCount, 1);
        verify(!action.visible);
        mouseClick(message);
        tryVerify(() => message.lineCount > 1);
        verify(action.visible);
        mouseClick(message);
        tryCompare(message, "lineCount", 1);
    }

    // A long title is also a reason to open a card, and a finger on the time
    // opens it as the pointer does.
    // The wait is in the press: a finger that stays gives the card a hover.
    function test_a_tap_on_the_time_opens_a_card_with_a_long_title_data() {
        return [
            {
                "tag": "short",
                "hold": 0
            },
            {
                "tag": "long",
                "hold": 300
            }
        ];
    }

    function test_a_tap_on_the_time_opens_a_card_with_a_long_title(data) {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 1,
            "rows": [card(1, {
                    "summary": "The build of the branch with the long name is ready for you. ".repeat(3),
                    "body": ""
                })]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        tryVerify(() => findChild(center, "notificationTitle") !== null);
        verify(waitForRendering(center));
        const title = findChild(center, "notificationTitle");
        compare(title.lineCount, 1);
        const button = findChild(center, "dismissNotification");
        const touch = touchEvent(button);
        touch.press(1, button).commit();
        wait(data.hold);
        touch.release(1, button).commit();
        tryVerify(() => title.lineCount > 1);
        compare(backend.dismissed, []);
    }

    // The rules know the tone of each app, and a change of the rules reaches the list.
    function test_a_card_has_the_tone_of_the_rules() {
        const rules = createTemporaryObject(rulesComp, testCase);
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 1,
            "rows": [card(1, {
                    "desktopEntry": "org.example.app",
                    "appName": "Notes"
                })]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend,
            "rulesModel": rules
        });
        tryVerify(() => findChild(center, "notificationIcon") !== null);
        const icon = findChild(center, "notificationIcon");
        const before = rules.toneFor(backend.rows[0].payload);
        verify(Qt.colorEqual(icon.color, Design.Theme[before]));
        // This rule finds the app by its name.
        verify(rules.addRule("Notes"));
        const after = rules.toneFor(backend.rows[0].payload);
        verify(before !== after);
        verify(Qt.colorEqual(icon.color, Design.Theme[after]));
        center.rulesModel = null;
        verify(Qt.colorEqual(icon.color, Design.Theme.accent));
    }

    // A critical card is closed as each other card. A press shows its buttons.
    function test_a_critical_card_opens_to_its_buttons() {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 1,
            "rows": [card(1, {
                    "urgency": 2,
                    "actions": [
                        {
                            "key": "saver",
                            "label": "Use Power saver"
                        }
                    ]
                })]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        tryVerify(() => findChild(center, "notificationAction") !== null);
        verify(waitForRendering(center));
        verify(!findChild(center, "notificationAction").visible);
        mouseClick(findChild(center, "notificationTitle"));
        tryVerify(() => findChild(center, "notificationAction").visible);
    }
}
