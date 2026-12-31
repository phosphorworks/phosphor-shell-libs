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
            property date doNotDisturbUntil
            property bool serverActive: true
            property bool canUndo: false

            property var dismissed: []
            property var cleared: []
            property int seen: 0

            signal entriesChanged

            function markAllRead(): void {
                ++seen;
                unreadCount = 0;
                entriesChanged();
            }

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
        id: stackComp

        QtObject {
            property var closed: []
            property var open: []
            property int count: 0
            property int unreadCount: 0
            property bool doNotDisturb: false
            property bool serverActive: true
            property bool canUndo: false

            signal entriesChanged

            function setExpiryPaused(id: int, paused: bool, holder: string): void {
            }
            function presentation(unreadOnly: bool, byApp: bool, expandedGroups: var): var {
                return expandedGroups.length > 0 ? open : closed;
            }
        }
    }

    // A backend that makes the stacks as the host does: `messages` has the newest one first.
    Component {
        id: chatComp

        QtObject {
            property var messages: []
            readonly property int count: messages.length
            property int unreadCount: 0
            property bool doNotDisturb: false
            property bool serverActive: true
            property bool canUndo: false
            property var replies: []
            property var cleared: []
            // The messages with a pause for an open reply.
            property var paused: []
            // The messages with a pause for a card in use.
            property var held: []

            signal entriesChanged

            function setExpiryPaused(id: int, on: bool, holder: string): void {
                if (holder === "center")
                    held = held.filter(other => other !== id).concat(on ? [id] : []);
                if (holder === "reply")
                    paused = paused.filter(other => other !== id).concat(on ? [id] : []);
            }
            function clearGroup(ids: var): void {
                cleared = Array.from(ids);
            }
            property bool refuses: false
            property bool resident: false
            // The server closes the message before the call returns, but not a resident one.
            function reply(id: int, text: string): bool {
                if (refuses)
                    return false;
                replies = replies.concat([[id, text]]);
                if (!resident)
                    show(messages.map(message => message.payload.id !== id ? message : Object.assign({}, message, {
                            "payload": Object.assign({}, message.payload, {
                                "live": false
                            })
                        })));
                return true;
            }
            // A list of the host is no array of JavaScript.
            function hostList(ids: list<int>): list<int> {
                return ids;
            }
            function show(next: var): void {
                messages = next;
                entriesChanged();
            }
            function presentation(unreadOnly: bool, byApp: bool, expandedGroups: var): var {
                const next = [];
                const seen = [];
                for (const message of messages) {
                    const app = message.payload.appName;
                    if (!byApp) {
                        next.push(message);
                        continue;
                    }
                    if (seen.includes(app))
                        continue;
                    seen.push(app);
                    const group = messages.filter(other => other.payload.appName === app);
                    next.push(Object.assign({}, message, {
                        "payload": Object.assign({}, message.payload, group.length > 1 ? {
                            "groupKey": app,
                            "groupIds": hostList(group.map(other => other.payload.id))
                        } : {})
                    }));
                    if (expandedGroups.includes(app))
                        next.push(...group.slice(1));
                }
                return next;
            }
        }
    }

    Component {
        id: spyComp

        SignalSpy {}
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

    // The center tells why no card came, with cards and without them.
    function test_do_not_disturb_is_named() {
        const backend = createTemporaryObject(backendComp, testCase);
        const center = createTemporaryObject(centerComp, testCase, {
            backend: backend
        });
        const message = findChild(center, "notificationQuiet");
        verify(!message.visible);
        const height = center.implicitHeight;
        backend.doNotDisturb = true;
        verify(message.visible);
        compare(message.text, "Do not disturb is on.");
        backend.doNotDisturbUntil = new Date(2026, 11, 27, 12, 24);
        compare(message.text, "Do not disturb is on until 12:24.");
        tryVerify(() => center.implicitHeight > height);
        // The message is about the notifications of the shell.
        backend.serverActive = false;
        verify(!message.visible);
        backend.serverActive = true;
        const off = findChild(center, "notificationQuietOff");
        off.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(backend.doNotDisturb, false);
        verify(!message.visible);
        verify(!off.activeFocus, "a hidden button has no focus");
        let closed = 0;
        center.closeRequested.connect(() => ++closed);
        keyClick(Qt.Key_Escape);
        compare(closed, 1);
        tryCompare(center, "implicitHeight", height);
    }

    // The user sees each notification in the open center, so the bell loses its mark.
    function test_the_open_center_marks_all_as_seen() {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 1,
            "unreadCount": 1,
            "rows": [card(1)]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend,
            "rulesModel": createTemporaryObject(rulesComp, testCase),
            "visible": false
        });
        compare(backend.unreadCount, 1, "a hidden center shows nothing");
        center.visible = true;
        compare(backend.unreadCount, 0);
        compare(backend.seen, 1);
        backend.unreadCount = 1;
        backend.entriesChanged();
        compare(backend.unreadCount, 0, "one that arrives in the open center");
        center.showingRules = true;
        backend.unreadCount = 1;
        backend.entriesChanged();
        compare(backend.unreadCount, 1, "the rules cover the list");
        center.showingRules = false;
        compare(backend.unreadCount, 0);
    }

    function test_the_message_of_another_program_marks_nothing() {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 1,
            "unreadCount": 1,
            "serverActive": false,
            "rows": [card(1)]
        });
        createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        compare(backend.unreadCount, 1);
        backend.serverActive = true;
        compare(backend.unreadCount, 0);
        const later = createTemporaryObject(backendComp, testCase, {
            "count": 1,
            "unreadCount": 1,
            "serverActive": false,
            "rows": [card(1)]
        });
        const center = createTemporaryObject(centerComp, testCase);
        center.backend = later;
        compare(later.unreadCount, 1, "a backend that comes later");
    }

    // The list cuts what is outside it, so it has room for the focus ring of each card.
    function test_the_focus_ring_shows_whole_and_the_list_follows_the_keyboard() {
        const cards = [];
        for (let id = 1; id <= 12; ++id)
            cards.push(card(id, {
                "groupKey": "app" + id,
                "groupIds": [id, 100 + id]
            }));
        const center = createTemporaryObject(centerComp, testCase, {
            "height": 400,
            "backend": createTemporaryObject(backendComp, testCase, {
                "count": 12,
                "rows": cards
            })
        });
        const list = findChild(center, "notificationHistory");
        waitForRendering(center);
        const room = Design.Metrics.focusOffset;
        const first = list.itemAtIndex(0).children[0].mapToItem(list, 0, 0);
        verify(first.x >= room && first.y >= room);
        compare(list.itemAtIndex(0).children[0].width, list.width - 2 * room);
        const last = list.itemAtIndex(11);
        verify(last.mapToItem(list, 0, 0).y > list.height);
        findChild(last, "notificationOpener").forceActiveFocus(Qt.TabFocusReason);
        const end = () => last.children[0].mapToItem(list, 0, last.children[0].height - 8).y;
        tryVerify(() => end() + room <= list.height + 0.5, 2000, "the last ring shows whole");
        findChild(list.itemAtIndex(0) ?? list, "notificationOpener").forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => list.itemAtIndex(0) && list.itemAtIndex(0).children[0].mapToItem(list, 0, 0).y >= room);
    }

    function test_a_change_of_the_list_leaves_the_focus_data(): var {
        return [
            {
                "tag": "a new one comes",
                "ids": [9, 1, 2, 3, 4],
                "at": 3
            },
            {
                "tag": "the first one goes",
                "ids": [2, 3, 4],
                "at": 3
            },
            {
                "tag": "the last one comes up",
                "ids": [4, 1, 2, 3],
                "at": 3
            },
            {
                "tag": "its own one goes",
                "ids": [1, 2, 4],
                "at": 4
            },
            {
                "tag": "its own one and the ones after it go",
                "ids": [1, 2],
                "at": 2
            }
        ];
    }

    // The dismiss button keeps the focus when a different message comes or goes. When its own message goes, the button
    // of the next one gets it, or of the one before when there is no next one.
    function test_a_change_of_the_list_leaves_the_focus(data: var): void {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 4,
            "rows": [1, 2, 3, 4].map(id => card(id))
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        const list = findChild(center, "notificationHistory");
        waitForRendering(center);
        const button = findChild(list.itemAtIndex(2), "dismissNotification");
        button.forceActiveFocus(Qt.TabFocusReason);
        verify(button.visualFocus);
        backend.rows = data.ids.map(id => card(id));
        backend.entriesChanged();
        waitForRendering(center);
        const at = data.ids.indexOf(data.at);
        const next = findChild(list.itemAtIndex(at), "dismissNotification");
        tryCompare(center.Window.window, "activeFocusItem", next);
        verify(next.visualFocus, "the ring shows for the user of the keyboard");
        keyClick(Qt.Key_Return);
        compare(backend.dismissed, [data.at]);
    }

    // A center with the keyboard on a button of the card at `at`.
    function centerWithFocus(rows: var, at: int, name: string, reason: int): Item {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": rows.length,
            "rows": rows
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        waitForRendering(center);
        const button = findChild(findChild(center, "notificationHistory").itemAtIndex(at), name);
        button.forceActiveFocus(reason);
        compare(center.Window.window.activeFocusItem, button);
        return center;
    }

    function change(center: Item, rows: var): void {
        center.backend.rows = rows;
        center.backend.entriesChanged();
    }

    function stack(ids: var, app: string): var {
        return card(ids[0], ids.length > 1 ? {
            "appName": app,
            "groupKey": "today/" + app,
            "groupIds": ids
        } : {
            "appName": app
        });
    }

    function test_a_stack_keeps_the_focus_data(): var {
        return [
            {
                "tag": "a new message comes to the stack",
                "ids": [5, 4],
                "next": [9, 5, 4]
            },
            {
                "tag": "a second message makes a stack",
                "ids": [5],
                "next": [9, 5]
            },
            {
                "tag": "the top message goes",
                "ids": [5, 4, 3],
                "next": [4, 3]
            },
            {
                "tag": "one message stays",
                "ids": [5, 4],
                "next": [4]
            }
        ];
    }

    // The newest message gives the card of a stack its key. The next key must not clear the messages of another app.
    function test_a_stack_keeps_the_focus(data: var): void {
        const other = stack([2, 1], "Mail");
        const center = centerWithFocus([stack(data.ids, "Chat"), other], 0, "dismissNotification", Qt.TabFocusReason);
        change(center, [stack(data.next, "Chat"), other]);
        waitForRendering(center);
        const next = findChild(findChild(center, "notificationHistory").itemAtIndex(0), "dismissNotification");
        tryCompare(center.Window.window, "activeFocusItem", next);
        verify(next.visualFocus);
    }

    // The list has no keys of its own: a row would take the focus from the button.
    function test_the_arrow_keys_leave_the_focus(): void {
        const center = centerWithFocus([card(1), card(2)], 1, "dismissNotification", Qt.TabFocusReason);
        const button = center.Window.window.activeFocusItem;
        for (const key of [Qt.Key_Down, Qt.Key_Up]) {
            keyClick(key);
            compare(center.Window.window.activeFocusItem, button);
        }
        change(center, [card(3), card(1), card(2)]);
        waitForRendering(center);
        compare(center.Window.window.activeFocusItem, button);
    }

    // The changes come faster than the frames.
    function test_two_changes_in_one_frame_keep_the_focus(): void {
        const center = centerWithFocus([card(1), card(2), card(3), card(4)], 2, "dismissNotification", Qt.TabFocusReason);
        change(center, [card(9), card(1), card(2), card(3), card(4)]);
        change(center, [card(9), card(1), card(2), card(4)]);
        waitForRendering(center);
        const next = findChild(findChild(center, "notificationHistory").itemAtIndex(3), "dismissNotification");
        tryCompare(center.Window.window, "activeFocusItem", next);
    }

    // A pointer gave the focus, so the next card shows no ring.
    function test_the_next_card_shows_no_ring_after_a_pointer(): void {
        const center = centerWithFocus([card(1), card(2)], 0, "dismissNotification", Qt.MouseFocusReason);
        change(center, [card(2)]);
        waitForRendering(center);
        const next = findChild(findChild(center, "notificationHistory").itemAtIndex(0), "dismissNotification");
        tryCompare(center.Window.window, "activeFocusItem", next);
        verify(!next.visualFocus);
    }

    function test_the_opener_gives_the_focus_to_an_opener_data(): var {
        return [
            {
                "tag": "the next card opens",
                "opens": true
            },
            {
                "tag": "the next card does not open",
                "opens": false
            }
        ];
    }

    // Return on the opener reads a message. It must not dismiss the next one.
    function test_the_opener_gives_the_focus_to_an_opener(data: var): void {
        const open = {
            "actions": [
                {
                    "key": "show",
                    "label": "Show"
                }
            ]
        };
        const center = centerWithFocus([card(1, open), card(2, data.opens ? open : {})], 0, "notificationOpener", Qt.TabFocusReason);
        change(center, [card(2, data.opens ? open : {})]);
        waitForRendering(center);
        const opener = findChild(findChild(center, "notificationHistory").itemAtIndex(0), "notificationOpener");
        compare(opener.enabled, data.opens);
        tryCompare(center.Window.window, "activeFocusItem", data.opens ? opener : center);
        keyClick(Qt.Key_Return);
        compare(center.backend.dismissed, []);
    }

    // The user writes a reply, and no card takes a space or Return of the text.
    function test_a_reply_that_goes_away_gives_its_keys_to_no_card(): void {
        const center = replyCenter();
        const card = findChild(center, "notificationHistory").itemAtIndex(0).card;
        card.expanded = true;
        card.replying = true;
        const field = findChild(card, "notificationReply");
        tryVerify(() => field.visible);
        field.forceActiveFocus(Qt.TabFocusReason);
        compare(center.Window.window.activeFocusItem, field);
        change(center, center.backend.rows.slice(1));
        waitForRendering(center);
        tryCompare(center.Window.window, "activeFocusItem", center);
    }

    // The card gives the focus of an action that goes away to the next action, and the center leaves it there.
    function test_a_new_action_keeps_the_focus(): void {
        const actions = keys => ({
                    "actions": keys.map(key => ({
                                "key": key,
                                "label": key
                            }))
                });
        const center = centerWithFocus([card(1, actions(["open", "mute"])), card(2)], 0, "notificationOpener", Qt.TabFocusReason);
        const shown = findChild(center, "notificationHistory").itemAtIndex(0).card;
        shown.expanded = true;
        waitForRendering(center);
        const focused = () => center.Window.window.activeFocusItem;
        for (let n = 0; n < 6 && focused().key !== "mute"; ++n)
            keyClick(Qt.Key_Tab);
        compare(focused().key, "mute");
        change(center, [card(1, actions(["open", "later"])), card(2)]);
        waitForRendering(center);
        compare(focused().key, "later");
        verify(focused().visualFocus);
    }

    // The list does not follow the focus of a pointer.
    function test_a_card_that_moves_far_away_from_a_pointer_leaves_the_list(): void {
        const cards = Array.from({
            length: 60
        }, (_, i) => card(i + 1));
        const center = centerWithFocus(cards, 0, "dismissNotification", Qt.MouseFocusReason);
        const list = findChild(center, "notificationHistory");
        const before = list.contentY - list.originY;
        change(center, cards.slice(1).concat([cards[0]]));
        waitForRendering(center);
        compare(list.contentY - list.originY, before);
        compare(center.Window.window.activeFocusItem, center);
    }

    // The list releases the card that moves far away, and makes it again.
    function test_a_card_that_moves_far_away_keeps_the_focus(): void {
        const cards = Array.from({
            length: 60
        }, (_, i) => card(i + 1));
        const center = centerWithFocus(cards, 0, "dismissNotification", Qt.TabFocusReason);
        change(center, cards.slice(1).concat([cards[0]]));
        waitForRendering(center);
        keyClick(Qt.Key_Return);
        compare(center.backend.dismissed, [1]);
    }

    // The last message goes, and the center keeps the keyboard for Escape.
    function test_the_center_keeps_the_keyboard_without_messages(): void {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 1,
            "rows": [card(1)]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        const list = findChild(center, "notificationHistory");
        waitForRendering(center);
        findChild(list.itemAtIndex(0), "dismissNotification").forceActiveFocus(Qt.TabFocusReason);
        backend.count = 0;
        backend.rows = [];
        backend.entriesChanged();
        wait(50);
        compare(center.Window.window.activeFocusItem, center);
        const closed = createTemporaryObject(spyComp, testCase, {
            "target": center,
            "signalName": "closeRequested"
        });
        keyClick(Qt.Key_Escape);
        compare(closed.count, 1);
    }

    // The keyboard is not in the list, so a change of the list does not take it there.
    function test_a_change_of_the_list_takes_no_focus(): void {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 2,
            "rows": [card(1), card(2)]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        waitForRendering(center);
        center.forceActiveFocus();
        compare(center.Window.window.activeFocusItem, center);
        backend.rows = [card(3), card(2)];
        backend.entriesChanged();
        waitForRendering(center);
        compare(center.Window.window.activeFocusItem, center);
    }

    function chat(id: int, app: string, over: var): var {
        return card(id, Object.assign({
            "appName": app,
            "actions": [
                {
                    "key": "inline-reply",
                    "label": "Reply"
                }
            ]
        }, over ?? {}));
    }

    function chatCenter(messages: var, over: var): Item {
        const center = createTemporaryObject(centerComp, testCase, Object.assign({
            "backend": createTemporaryObject(chatComp, testCase, {
                "messages": messages
            })
        }, over ?? {}));
        waitForRendering(center);
        return center;
    }

    // The messages from the top to the bottom, each with the messages of its stack.
    function shown(center: Item): var {
        const list = findChild(center, "notificationHistory");
        list.forceLayout();
        return Array.from({
            "length": list.count
        }, (_, at) => {
            const payload = list.itemAtIndex(at).payload;
            return payload.groupIds ? [payload.id, Array.from(payload.groupIds).length] : payload.id;
        });
    }

    function cardOf(center: Item, id: int): Item {
        const list = findChild(center, "notificationHistory");
        list.forceLayout();
        for (let at = 0; at < list.count; ++at) {
            const row = list.itemAtIndex(at);
            if (row?.payload.id === id)
                return row.card;
        }
        return null;
    }

    // The user opens the field of a card and writes.
    function writeReply(center: Item, id: int, text: string): Item {
        const shownCard = cardOf(center, id);
        shownCard.expanded = true;
        findChild(shownCard, "notificationReplyAction").clicked();
        const field = findChild(shownCard, "notificationReply");
        tryCompare(field, "activeFocus", true);
        for (const letter of text)
            keyClick(letter);
        compare(field.text, text);
        return field;
    }

    function test_a_new_message_leaves_a_reply_in_its_place_data(): var {
        return [
            {
                "tag": "the only message of the app",
                "before": [chat(5, "Chat"), chat(1, "Mail")],
                "next": [chat(6, "Chat"), chat(5, "Chat"), chat(1, "Mail")],
                "shown": [5, 6, 1],
                "after": [[6, 2], 1]
            },
            {
                "tag": "the top of a closed stack",
                "before": [chat(5, "Chat"), chat(4, "Chat"), chat(1, "Mail")],
                "next": [chat(6, "Chat"), chat(5, "Chat"), chat(4, "Chat"), chat(1, "Mail")],
                "shown": [5, [6, 2], 1],
                "after": [[6, 3], 1]
            },
            {
                "tag": "the top of an open stack",
                "open": ["Chat"],
                "before": [chat(5, "Chat"), chat(4, "Chat"), chat(1, "Mail")],
                "next": [chat(6, "Chat"), chat(5, "Chat"), chat(4, "Chat"), chat(1, "Mail")],
                "shown": [[5, 3], 6, 4, 1],
                "after": [[6, 3], 5, 4, 1]
            },
            {
                "tag": "in an open stack",
                "open": ["Chat"],
                "before": [chat(8, "Chat"), chat(5, "Chat"), chat(4, "Chat")],
                "next": [chat(9, "Chat"), chat(8, "Chat"), chat(5, "Chat"), chat(4, "Chat")],
                "shown": [[8, 4], 5, 9, 4],
                "after": [[9, 4], 8, 5, 4]
            },
            {
                "tag": "a message of a different app",
                "before": [chat(5, "Chat"), chat(1, "Mail")],
                "next": [chat(6, "News"), chat(5, "Chat"), chat(1, "Mail")],
                "shown": [5, 6, 1],
                "after": [6, 5, 1]
            },
            {
                "tag": "the app above gets a message",
                "before": [chat(7, "Mail"), chat(5, "Chat")],
                "next": [chat(8, "Mail"), chat(7, "Mail"), chat(5, "Chat")],
                "shown": [[8, 2], 5],
                "after": [[8, 2], 5]
            },
            {
                "tag": "without stacks",
                "single": true,
                "before": [chat(5, "Chat"), chat(1, "Mail")],
                "next": [chat(6, "Chat"), chat(5, "Chat"), chat(1, "Mail")],
                "shown": [5, 6, 1],
                "after": [6, 5, 1]
            }
        ];
    }

    // The user writes, and the next message must not take the card with the text away.
    function test_a_new_message_leaves_a_reply_in_its_place(data: var): void {
        const center = chatCenter(data.before, {
            "byApp": !data.single,
            "expandedGroups": data.open ?? []
        });
        const field = writeReply(center, 5, "on my");
        center.backend.show(data.next);
        waitForRendering(center);
        compare(shown(center), data.shown);
        compare(center.Window.window.activeFocusItem, field);
        keyClick("x");
        compare(field.text, "on myx");
        verify(field.visible);
        // The usual order comes back when the reply is sent.
        keyClick(Qt.Key_Return);
        compare(center.backend.replies, [[5, "on myx"]]);
        tryVerify(() => JSON.stringify(shown(center)) === JSON.stringify(data.after), 1000, "the order is " + JSON.stringify(shown(center)));
    }

    // The message is closed when the call returns, and the stack has the card then.
    function test_a_sent_reply_leaves_nothing_data(): var {
        return [
            {
                "tag": "closed",
                "resident": false
            },
            {
                "tag": "resident",
                "resident": true
            }
        ];
    }
    function test_a_sent_reply_leaves_nothing(data: var): void {
        const center = chatCenter([chat(5, "Chat")]);
        center.backend.resident = data.resident;
        writeReply(center, 5, "hey");
        center.backend.show([chat(6, "Chat"), chat(5, "Chat")]);
        keyClick(Qt.Key_Return);
        tryVerify(() => cardOf(center, 5) === null);
        center.expandedGroups = ["Chat"];
        waitForRendering(center);
        verify(!cardOf(center, 5).replying);
        compare(findChild(cardOf(center, 5), "notificationReply").text, "");
    }

    function test_a_reply_that_fails_stays(): void {
        const center = chatCenter([chat(5, "Chat")]);
        center.backend.refuses = true;
        const field = writeReply(center, 5, "hey");
        keyClick(Qt.Key_Return);
        waitForRendering(center);
        compare(field.text, "hey");
        verify(cardOf(center, 5).replying);
        compare(center.Window.window.activeFocusItem, field);
    }

    // The other cards keep the order of the host.
    function test_an_open_reply_keeps_the_order_of_a_long_list(): void {
        const mails = Array.from({
            "length": 9
        }, (_, at) => chat(20 - at, "App " + at));
        const center = chatCenter([chat(5, "Chat")].concat(mails), {
            "height": 2000
        });
        writeReply(center, 5, "a");
        center.backend.show([chat(31, "New 1"), chat(30, "New 2"), chat(5, "Chat")].concat(mails));
        compare(shown(center), [5, 31, 30, 20, 19, 18, 17, 16, 15, 14, 13, 12]);
    }

    function test_two_open_replies_keep_their_places(): void {
        const center = chatCenter([chat(7, "Mail"), chat(6, "News"), chat(5, "Chat")]);
        writeReply(center, 7, "a");
        writeReply(center, 5, "b");
        center.backend.show([chat(9, "Chat"), chat(8, "Mail"), chat(7, "Mail"), chat(6, "News"), chat(5, "Chat")]);
        compare(shown(center), [7, 6, 5, 9, 8]);
        compare(findChild(cardOf(center, 7), "notificationReply").text, "a");
        compare(findChild(cardOf(center, 5), "notificationReply").text, "b");
    }

    // The top card of the closed stack can be a different one than the card that the user pressed.
    function test_a_stack_that_closes_closes_each_reply(): void {
        const center = chatCenter([chat(8, "Chat"), chat(4, "Chat")], {
            "expandedGroups": ["Chat"]
        });
        writeReply(center, 8, "a");
        center.backend.show([chat(9, "Chat"), chat(8, "Chat"), chat(4, "Chat")]);
        writeReply(center, 9, "b");
        cardOf(center, 8).stackToggled();
        waitForRendering(center);
        compare(shown(center), [[9, 3]]);
        verify(!cardOf(center, 9).replying);
        verify(!cardOf(center, 9).expanded);
        compare(findChild(cardOf(center, 9), "notificationReply").text, "b");
    }

    // The user deletes the text to write it again.
    function test_an_open_reply_without_text_stays(): void {
        const center = chatCenter([chat(5, "Chat")]);
        const field = writeReply(center, 5, "a");
        center.backend.show([chat(6, "Chat"), chat(5, "Chat")]);
        keyClick(Qt.Key_Backspace);
        waitForRendering(center);
        compare(field.text, "");
        compare(center.Window.window.activeFocusItem, field);
        compare(shown(center), [5, 6]);
    }

    // The button of the stack below a reply clears only what the stack shows.
    function test_a_stack_clears_no_message_with_an_open_reply(): void {
        const center = chatCenter([chat(5, "Chat"), chat(4, "Chat")]);
        writeReply(center, 5, "a");
        center.backend.show([chat(6, "Chat"), chat(5, "Chat"), chat(4, "Chat")]);
        findChild(cardOf(center, 6), "dismissNotification").clicked();
        compare(center.backend.cleared, [6, 4]);
    }

    // Escape closes the field. The text comes back when the user finds the message in its stack again.
    function test_a_closed_reply_keeps_its_text_in_the_stack(): void {
        const center = chatCenter([chat(6, "Chat"), chat(5, "Chat")], {
            "expandedGroups": ["Chat"]
        });
        writeReply(center, 5, "later");
        keyClick(Qt.Key_Escape);
        center.expandedGroups = [];
        compare(shown(center), [[6, 2]]);
        center.expandedGroups = ["Chat"];
        waitForRendering(center);
        const field = findChild(cardOf(center, 5), "notificationReply");
        verify(!cardOf(center, 5).replying);
        compare(field.text, "later");
    }

    // The user closes the stack, and that closes its replies.
    function test_a_stack_that_closes_takes_its_replies(): void {
        const center = chatCenter([chat(6, "Chat"), chat(5, "Chat")], {
            "expandedGroups": ["Chat"]
        });
        writeReply(center, 5, "later");
        cardOf(center, 6).stackToggled();
        waitForRendering(center);
        compare(shown(center), [[6, 2]]);
        cardOf(center, 6).stackToggled();
        waitForRendering(center);
        compare(findChild(cardOf(center, 5), "notificationReply").text, "later");
    }

    // The list releases the cards that are far away.
    function test_a_reply_far_away_keeps_its_text(): void {
        const messages = Array.from({
            "length": 60
        }, (_, at) => chat(at + 1, "App " + at));
        const center = chatCenter(messages);
        writeReply(center, 1, "later");
        const list = findChild(center, "notificationHistory");
        list.positionViewAtEnd();
        tryVerify(() => list.itemAtIndex(0) === null);
        compare(center.backend.paused, [1]);
        list.positionViewAtBeginning();
        tryVerify(() => list.itemAtIndex(0) !== null);
        verify(cardOf(center, 1).replying);
        compare(findChild(cardOf(center, 1), "notificationReply").text, "later");
    }

    // The message can expire again as soon as the field is closed, in each way.
    function test_only_an_open_reply_stops_the_expiry_data(): var {
        return [
            {
                "tag": "Escape",
                "end": center => keyClick(Qt.Key_Escape)
            },
            {
                "tag": "send",
                "end": center => keyClick(Qt.Key_Return)
            },
            {
                "tag": "the stack closes",
                "end": center => cardOf(center, 6).stackToggled()
            },
            {
                "tag": "hidden previews",
                "end": center => center.previews = false
            },
            {
                "tag": "the center goes away",
                "end": center => center.destroy()
            }
        ];
    }
    function test_only_an_open_reply_stops_the_expiry(data: var): void {
        const center = chatCenter([chat(6, "Chat"), chat(5, "Chat")], {
            "previews": true,
            "expandedGroups": ["Chat"]
        });
        const backend = center.backend;
        writeReply(center, 5, "a");
        compare(backend.paused, [5]);
        data.end(center);
        tryCompare(backend, "paused", []);
    }

    // The card of the reply does not exist, so only the center can end the pause.
    function test_a_reply_far_away_ends_its_pause_data(): var {
        return [
            {
                "tag": "hidden previews",
                "end": center => center.previews = false
            },
            {
                "tag": "the center goes away",
                "end": center => center.destroy()
            },
            {
                "tag": "the message goes",
                "end": center => center.backend.show(center.backend.messages.slice(1))
            },
            {
                "tag": "a new backend",
                "end": center => center.backend = createTemporaryObject(chatComp, testCase)
            },
            {
                "tag": "no backend",
                "end": center => center.backend = null
            }
        ];
    }
    function test_a_reply_far_away_ends_its_pause(data: var): void {
        const center = chatCenter(Array.from({
            "length": 60
        }, (_, at) => chat(at + 1, "App " + at)), {
            "previews": true
        });
        const backend = center.backend;
        writeReply(center, 1, "a");
        const list = findChild(center, "notificationHistory");
        list.positionViewAtEnd();
        tryVerify(() => list.itemAtIndex(0) === null);
        compare(backend.paused, [1]);
        data.end(center);
        tryCompare(backend, "paused", []);
    }

    // The new backend can have a different message with the same ID.
    function test_a_new_backend_gets_no_reply(): void {
        const center = chatCenter([chat(5, "Chat")]);
        writeReply(center, 5, "a");
        center.backend = createTemporaryObject(chatComp, testCase, {
            "messages": [chat(5, "Mail")]
        });
        waitForRendering(center);
        verify(!cardOf(center, 5).replying);
        compare(findChild(cardOf(center, 5), "notificationReply").text, "");
        compare(center.backend.paused, []);
    }

    // The next key of the text must not press a button of a different message.
    function test_a_new_backend_takes_the_keyboard_off_the_cards(): void {
        const center = chatCenter([chat(5, "Chat")]);
        writeReply(center, 5, "a");
        center.backend = createTemporaryObject(chatComp, testCase, {
            "messages": [chat(9, "Mail"), chat(8, "Music")]
        });
        waitForRendering(center);
        verify(center.activeFocus);
        for (const id of [9, 8])
            verify(!cardOf(center, id).activeFocus);
    }

    // An open card holds its message at the backend that has it.
    function test_a_new_backend_gets_the_pause_of_an_open_card(): void {
        const center = chatCenter([chat(5, "Chat")]);
        const first = center.backend;
        cardOf(center, 5).expanded = true;
        compare(first.held, [5]);
        const second = createTemporaryObject(chatComp, testCase, {
            "messages": [chat(5, "Mail")]
        });
        center.backend = second;
        compare(first.held, []);
        compare(second.held, [5]);
        center.backend = null;
        compare(second.held, []);
        cardOf(center, 5).expanded = false;
    }

    // The app takes its message back: nothing can get the reply, so its card has the usual place.
    function test_a_reply_to_a_closed_message_holds_no_place(): void {
        const center = chatCenter([chat(5, "Chat")]);
        writeReply(center, 5, "a");
        center.backend.show([chat(6, "Chat"), chat(5, "Chat", {
                "live": false
            })]);
        compare(shown(center), [[6, 2]]);
    }

    // Hidden previews hide each text, also the text of a card that does not show.
    function test_hidden_previews_forget_the_replies(): void {
        const center = chatCenter([chat(6, "Chat"), chat(5, "Chat")], {
            "previews": true,
            "expandedGroups": ["Chat"]
        });
        writeReply(center, 5, "secret");
        cardOf(center, 6).stackToggled();
        center.previews = false;
        center.previews = true;
        cardOf(center, 6).stackToggled();
        waitForRendering(center);
        compare(findChild(cardOf(center, 5), "notificationReply").text, "");
    }

    // A center with 12 cards that have a reply. It is lower than its cards.
    function replyCenter(): Item {
        const cards = [];
        for (let id = 1; id <= 12; ++id)
            cards.push(card(id, {
                "actions": [
                    {
                        "key": "inline-reply",
                        "label": "Reply"
                    }
                ]
            }));
        const center = createTemporaryObject(centerComp, testCase, {
            "height": 400,
            "backend": createTemporaryObject(backendComp, testCase, {
                "count": 12,
                "rows": cards
            })
        });
        waitForRendering(center);
        return center;
    }

    function test_the_list_follows_the_keyboard_into_the_reply_data() {
        return [
            {
                "tag": "Space",
                "key": Qt.Key_Space
            },
            {
                "tag": "Return",
                "key": Qt.Key_Return
            }
        ];
    }

    Component {
        id: plainButton
        Design.PushButton {}
    }

    function test_the_list_follows_the_keyboard_into_the_reply(data) {
        const plain = createTemporaryObject(plainButton, testCase);
        let clicks = 0;
        plain.clicked.connect(() => ++clicks);
        plain.forceActiveFocus(Qt.TabFocusReason);
        keyClick(data.key);
        if (clicks === 0)
            skip("this version of Phosphor.Design does not press a button with this key");
        const list = findChild(replyCenter(), "notificationHistory");
        const last = list.itemAtIndex(11);
        findChild(last, "notificationOpener").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        const button = findChild(last, "notificationReplyAction");
        tryVerify(() => button.visible);
        button.forceActiveFocus(Qt.TabFocusReason);
        keyClick(data.key);
        const field = findChild(last, "notificationReply");
        tryVerify(() => field.activeFocus && field.height > 0);
        verify(waitForRendering(list));
        tryVerify(() => {
            const y = field.mapToItem(list, 0, 0).y;
            return y >= 0 && y + field.height <= list.height;
        }, 2000, "the field shows whole");

        // A press on a different card opens that card, and it stays under the pointer.
        const other = Array.from({
            length: 11
        }, (_, index) => list.itemAtIndex(index)).find(item => item && item.mapToItem(list, 0, 0).y >= 0);
        verify(other, "a card above shows whole");
        const y = other.mapToItem(list, 0, 0).y;
        const height = other.height;
        mouseClick(findChild(other, "notificationTitle"));
        tryVerify(() => other.height > height);
        verify(waitForRendering(list));
        verify(field.activeFocus);
        compare(other.mapToItem(list, 0, 0).y, y);

        // The next letter shows the field again.
        list.contentY = list.originY - list.topMargin;
        verify(field.mapToItem(list, 0, 0).y > list.height);
        keyClick("a");
        const at = field.mapToItem(list, 0, 0).y;
        verify(at >= 0 && at + field.height <= list.height, "the field shows whole at " + at);
    }

    // The press ends the reply, and the user still holds the key. Only a new press closes the center.
    function test_aHeldEscapeEndsOnlyTheReply() {
        const center = replyCenter();
        const first = findChild(center, "notificationHistory").itemAtIndex(0);
        let closed = 0;
        center.closeRequested.connect(() => ++closed);
        findChild(first, "notificationOpener").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        const button = findChild(first, "notificationReplyAction");
        tryVerify(() => button.visible);
        button.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        const field = findChild(first, "notificationReply");
        tryVerify(() => field.activeFocus);
        heldKey.press(center, Qt.Key_Escape);
        tryVerify(() => !field.activeFocus);
        for (let i = 0; i < 4; ++i)
            heldKey.repeat(center, Qt.Key_Escape);
        heldKey.release(center, Qt.Key_Escape);
        compare(closed, 0);
        keyClick(Qt.Key_Escape);
        compare(closed, 1);
    }

    // The focus of the keyboard on "Reply" does not make a press of the pointer a key.
    function test_a_press_on_a_focused_reply_button_keeps_the_place_data() {
        return [
            {
                "tag": "after a key",
                "held": false
            },
            {
                "tag": "with a key that the user releases during the press",
                "held": true
            }
        ];
    }

    function test_a_press_on_a_focused_reply_button_keeps_the_place(data) {
        const list = findChild(replyCenter(), "notificationHistory");
        const last = list.itemAtIndex(11);
        findChild(last, "notificationOpener").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        const button = findChild(last, "notificationReplyAction");
        tryVerify(() => button.visible);
        button.forceActiveFocus(Qt.TabFocusReason);
        verify(waitForRendering(list));
        const y = button.mapToItem(list, 0, 0).y;
        keyClick(Qt.Key_Shift);
        if (data.held) {
            keyPress(Qt.Key_Shift);
            mousePress(button);
            keyRelease(Qt.Key_Shift);
            wait(0);
            mouseRelease(button);
        } else {
            mouseClick(button);
        }
        const field = findChild(last, "notificationReply");
        tryVerify(() => field.activeFocus && field.height > 0);
        verify(waitForRendering(list));
        compare(field.focusReason, Qt.OtherFocusReason);
        compare(button.mapToItem(list, 0, 0).y, y);

        // The next press with a key is a key again.
        keyClick(Qt.Key_Escape);
        tryVerify(() => !field.activeFocus);
        button.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryVerify(() => field.activeFocus);
        compare(field.focusReason, Qt.TabFocusReason);
    }

    // The list does not move under a press, or the button would miss its click.
    function test_a_press_on_a_cut_card_keeps_its_place() {
        const cards = [];
        for (let id = 1; id <= 12; ++id)
            cards.push(card(id));
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 12,
            "rows": cards
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "height": 400,
            "backend": backend
        });
        const list = findChild(center, "notificationHistory");
        waitForRendering(center);
        let cut = null;
        for (let index = 0; index < 12 && !cut; ++index) {
            const item = list.itemAtIndex(index);
            const y = item.children[0].mapToItem(list, 0, 0).y;
            if (y + 26 < list.height && y + item.children[0].height > list.height)
                cut = item;
        }
        if (!cut) {
            // The height decides which card is cut.
            center.height += 26;
            waitForRendering(center);
            cut = Array.from({
                length: 12
            }, (_, index) => list.itemAtIndex(index)).find(item => {
                const y = item.children[0].mapToItem(list, 0, 0).y;
                return y + 26 < list.height && y + item.children[0].height > list.height;
            });
        }
        verify(cut, "one card is cut");
        const button = findChild(cut, "dismissNotification");
        mouseMove(button, 5, 5);
        tryCompare(button.parent, "opacity", 1);
        const at = list.contentY;
        mousePress(button, 5, 5);
        wait(50);
        mouseMove(button, 6, 5);
        compare(list.contentY, at);
        mouseRelease(button, 6, 5);
        compare(backend.dismissed.length, 1);
    }

    // The bottom row has the rules at the left, Undo in the middle and Clear at the right.
    function test_the_bottom_row() {
        const backend = createTemporaryObject(backendComp, testCase);
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        const rules = findChild(center, "notificationRulesButton");
        const undo = findChild(center, "notificationUndo");
        const clear = findChild(center, "notificationClearAll");
        verify(!rules.visible && !undo.visible && !clear.visible);
        center.rulesModel = createTemporaryObject(rulesComp, testCase);
        verify(rules.visible, "the rules open from an empty center too");
        backend.canUndo = true;
        verify(undo.visible);
        backend.count = 1;
        backend.rows = [card(1)];
        backend.entriesChanged();
        verify(clear.visible);
        waitForRendering(center);
        verify(rules.x === 0 && rules.x + rules.width < undo.x && undo.x + undo.width < clear.x);
        backend.serverActive = false;
        verify(!rules.visible && !undo.visible && !clear.visible);
        verify(!findChild(center, "notificationHistory").visible);
        backend.serverActive = true;
        mouseClick(rules);
        verify(center.showingRules);
    }

    function test_the_rules_button_has_a_tooltip() {
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": createTemporaryObject(backendComp, testCase),
            "rulesModel": createTemporaryObject(rulesComp, testCase)
        });
        waitForRendering(center);
        const button = findChild(center, "notificationRulesButton");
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
        tryVerify(() => findChild(center, "notificationOpener") !== null);
        verify(waitForRendering(center));
        const button = findChild(center, "notificationOpener");
        verify(findChild(center, "notificationTally").visible);
        compare(button.text, "Earlier notifications: 3");
        mouseClick(findChild(center, "notificationTitle"));
        compare(center.expandedGroups, ["today/builder"]);
        compare(button.text, "Show fewer notifications");
        findChild(center, "dismissNotification").clicked();
        compare(backend.dismissed, [4], "an open stack loses one card");
        button.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        compare(center.expandedGroups, []);

        // A card that is open closes with its stack.
        keyClick(Qt.Key_Space);
        compare(center.expandedGroups, ["today/builder"]);
        let cardItem = findChild(center, "notificationTitle");
        while (cardItem.expandable === undefined)
            cardItem = cardItem.parent;
        cardItem.expanded = true;
        cardItem.replying = true;
        const reply = findChild(center, "notificationReply");
        reply.forceActiveFocus();
        verify(reply.activeFocus);
        cardItem.stackToggled();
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

    function test_the_center_opens_at_a_message_data() {
        return [
            {
                "tag": "first",
                "id": 1
            },
            {
                "tag": "far below",
                "id": 40
            },
            {
                "tag": "gone",
                "id": 99
            },
            {
                "tag": "hidden preview",
                "id": 1,
                "hidden": true
            }
        ];
    }

    function test_the_center_opens_at_a_message(data) {
        const rows = [];
        for (let id = 1; id <= 40; ++id) {
            rows.push(card(id, {
                "body": "Archive drive disconnected. Reconnect it to finish the backup that started at 14:02. ".repeat(3)
            }));
        }
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": rows.length,
            "rows": rows
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend,
            "previews": data.hidden !== true,
            "openId": data.id
        });
        tryVerify(() => findChild(center, "notificationMessage") !== null);
        verify(waitForRendering(center));
        const list = findChild(center, "notificationHistory");
        if (data.id === 99 || data.hidden) {
            wait(50);
            verify(!list.itemAtIndex(0).card.expanded);
            // A message that comes back later does not open.
            backend.rows = [card(99, {})].concat(rows);
            backend.entriesChanged();
            wait(50);
            verify(!list.itemAtIndex(0).card.expanded);
            return;
        }
        tryVerify(() => list.itemAtIndex(data.id - 1)?.card.expanded === true);
        const row = list.itemAtIndex(data.id - 1);
        tryVerify(() => row.card.activeFocus);
        verify(findChild(row, "notificationMessage").lineCount > 1);
        tryVerify(() => row.y >= list.contentY - 1 && row.y + row.height <= list.contentY + list.height + 1, 5000, "the whole message shows");
        // The user can close it, and it stays closed.
        keyClick(Qt.Key_Return);
        verify(!row.card.expanded);
        backend.entriesChanged();
        wait(20);
        verify(!row.card.expanded);
    }

    function test_the_center_opens_a_message_when_its_backend_comes_later() {
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": null,
            "openId": 2
        });
        wait(20);
        const text = "Archive drive disconnected. Reconnect it to finish the backup that started at 14:02. ".repeat(3);
        center.backend = createTemporaryObject(backendComp, testCase, {
            "count": 2,
            "rows": [card(1, {
                    "body": text
                }), card(2, {
                    "body": text
                })]
        });
        const list = findChild(center, "notificationHistory");
        tryVerify(() => list.itemAtIndex(1)?.card.expanded === true);
        verify(!list.itemAtIndex(0).card.expanded);
    }

    function test_the_center_opens_the_stack_of_a_message() {
        const top = card(3, {
            "groupKey": "today/shell",
            "groupIds": [3, 2]
        });
        const below = card(2, {
            "body": "Archive drive disconnected. Reconnect it to finish the backup that started at 14:02. ".repeat(3)
        });
        const backend = createTemporaryObject(stackComp, testCase, {
            "count": 2,
            "closed": [top],
            "open": [top, below]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend,
            "openId": 2
        });
        const list = findChild(center, "notificationHistory");
        tryVerify(() => list.itemAtIndex(1)?.card.expanded === true);
        compare(center.expandedGroups, ["today/shell"]);
        tryVerify(() => list.itemAtIndex(1).card.activeFocus);
        verify(!list.itemAtIndex(0).card.expanded);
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
