// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtTest
import Phosphor.Design as Design
import Phosphor.Notifications
import "../../../tests/qml/FocusChecks.js" as FocusChecks

TestCase {
    id: testCase
    name: "NotificationCard"
    when: windowShown
    width: 500
    height: 900
    visible: true
    // The pointer stays where the last test left it, and a card under it shows its buttons.
    function init() {
        mouseMove(testCase, 495, 895);
    }
    Component {
        id: cardComponent
        NotificationCard {
            width: 396
            height: implicitHeight
        }
    }
    Component {
        id: backendComponent
        QtObject {
            property int replies: 0
            property string lastReply: ""
            function reply(id, text) {
                replies++;
                lastReply = text;
                return true;
            }
        }
    }
    function payload() {
        return {
            id: 1,
            appName: "Chat",
            appIcon: "mail-message",
            summary: "Private title",
            body: "A message with enough text to wrap. ".repeat(40),
            live: true,
            actions: [
                {
                    key: "inline-reply",
                    label: "Reply"
                }
            ]
        };
    }
    // A file loads at once. Qt loads a data: URL in a thread, and does not delete it when the card goes at that time.
    readonly property string _picture: Qt.resolvedUrl("tall.svg")

    // The height of an open picture has a limit. The round corners are the
    // corners of the picture, also when it is not as wide as the card.
    function test_theRoundCornersFitATallPicture() {
        const card = createTemporaryObject(cardComponent, testCase, {
            "expanded": true,
            "notification": Object.assign(payload(), {
                "actions": [],
                "imageSource": testCase._picture
            })
        });
        const picture = findChild(card, "notificationAttachment");
        tryVerify(() => picture.visible && picture.height > 0);
        compare(picture.height, 240);
        tryCompare(picture, "width", 60);
        compare(picture.paintedWidth, 60);
        compare(picture.parent.width, 60, "the round corners are at the edge of the picture");
        const at = picture.mapToItem(card, 0, 0);
        fuzzyCompare(at.x + 30, card.width / 2, 1);
        verify(Qt.colorEqual(grabImage(card).pixel(Math.round(at.x) + 30, Math.round(at.y) + 120), "red"), "the picture shows");
    }
    // A picture does not make the card higher, and the icon has the size of the design.
    function test_aPictureKeepsTheHeightOfTheCard_data() {
        return [
            {
                tag: "two lines",
                body: "Saved to Pictures"
            },
            {
                tag: "one line",
                body: ""
            }
        ];
    }
    function test_aPictureKeepsTheHeightOfTheCard(data) {
        const notification = {
            "id": 1,
            "appName": "Screenshot",
            "summary": "Screenshot",
            "body": data.body
        };
        const plain = createTemporaryObject(cardComponent, testCase, {
            "previews": true,
            "notification": notification
        });
        const pictured = createTemporaryObject(cardComponent, testCase, {
            "previews": true,
            "notification": Object.assign({
                "imageSource": testCase._picture
            }, notification)
        });
        const picture = findChild(pictured, "notificationThumbnail");
        tryCompare(picture, "visible", true);
        verify(waitForRendering(pictured));
        compare(picture.height, 40);
        compare(pictured.implicitHeight, plain.implicitHeight);
        // The picture stays on the card.
        verify(picture.mapToItem(pictured, 0, picture.height).y <= pictured.height);
        compare(findChild(plain, "notificationIcon").width, Design.Metrics.iconSize);
    }

    function test_long_message_expands_without_losing_content() {
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: payload()
        });
        const body = findChild(card, "notificationMessage");
        const opener = findChild(card, "notificationOpener");
        tryVerify(() => body.truncated && opener.enabled);
        verify(!findChild(card, "openNotification").visible, "a press opens the card, so it has no button for it");
        verify(waitForRendering(card));
        const collapsed = card.height;
        opener.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        verify(card.expanded);
        compare(opener.text, "Show less");
        tryVerify(() => card.height > collapsed);
        compare(body.text, payload().body);
        verify(card.held, "expanded content pauses expiry");
        keyClick(Qt.Key_Space);
        tryCompare(card, "height", collapsed);
    }
    function test_a_long_message_with_no_action_expands() {
        const value = payload();
        value.actions = [];
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: value
        });
        tryVerify(() => findChild(card, "notificationOpener").enabled);
        verify(waitForRendering(card));
        mouseClick(findChild(card, "notificationTitle"));
        verify(card.expanded);
    }
    // A press on the first card of an open stack closes the stack, so its text has a button.
    function test_the_first_card_of_an_open_stack_has_a_button_for_its_text() {
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: payload(),
            stackCount: 2,
            stackOpen: true
        });
        const toggle = findChild(card, "openNotification");
        tryVerify(() => toggle.visible);
        verify(waitForRendering(card));
        // The buttons take a press only while the pointer shows them.
        mouseMove(card, 5, 5);
        tryCompare(toggle.parent, "opacity", 1);
        mouseClick(toggle);
        verify(card.expanded);
    }
    // A card that hides its text closes, or no press could close its stack.
    function test_an_open_stack_closes_after_its_text_hides() {
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: payload(),
            stackCount: 2,
            stackOpen: true,
            expanded: true
        });
        let toggles = 0;
        card.stackToggled.connect(() => ++toggles);
        card.previews = false;
        verify(!card.expanded);
        findChild(card, "notificationOpener").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        compare(toggles, 1);
    }
    // The user must see that the text is longer, at each width and with a line break too.
    function test_a_closed_card_shows_that_its_text_is_cut() {
        const texts = ["Archive drive disconnected. Reconnect it to finish the backup that started at 14:02.", "Archive drive disconnected.\nReconnect it to finish the backup that started at 14:02."];
        for (const text of texts) {
            const card = createTemporaryObject(cardComponent, testCase, {
                notification: Object.assign(payload(), {
                    body: text
                })
            });
            const body = findChild(card, "notificationMessage");
            for (let width = 250; width <= 400; width += 10) {
                card.width = width;
                waitForRendering(card, 50);
                compare(body.lineCount, 1);
                verify(body.truncated, "cut at " + width);
                verify(body.contentWidth > body.width - 40, "the line is full at " + width);
            }
        }
    }
    // Only a card that opens shows the pointer.
    function test_theCardThatOpensShowsThePointer() {
        const short = Object.assign(payload(), {
            actions: [],
            body: "Short"
        });
        for (const [notification, opens] of [[payload(), true], [short, false]]) {
            const card = createTemporaryObject(cardComponent, testCase, {
                notification: notification
            });
            verify(waitForRendering(card));
            const cover = findChild(card, "notificationHover");
            tryCompare(findChild(card, "notificationOpener"), "enabled", opens);
            verify(cover.color.a === 0);
            mouseMove(card, card.width / 2, 20);
            if (opens)
                tryVerify(() => Qt.colorEqual(cover.color, Design.Theme.hover));
            wait(200);
            compare(cover.shown, opens);
            mouseMove(testCase, 495, 895);
            card.destroy();
        }
    }
    // A card with nothing more to show takes no focus.
    function test_a_short_card_does_not_open() {
        const value = payload();
        value.actions = [];
        value.body = "Short";
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: value
        });
        verify(waitForRendering(card));
        verify(!findChild(card, "notificationOpener").enabled);
        mouseClick(findChild(card, "notificationTitle"));
        verify(!card.expanded);
    }
    // The spaces of the card in the design: 12 px at the sides and after the icon, 10 px before the time.
    function test_the_spaces_of_the_design() {
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: Object.assign(payload(), {
                timestamp: new Date(Date.now() - 3600000)
            })
        });
        verify(waitForRendering(card));
        const at = name => findChild(card, name).mapToItem(card, 0, 0).x;
        const title = findChild(card, "notificationTitle");
        const badge = findChild(card, "notificationIcon").parent;
        compare(badge.mapToItem(card, 0, 0), Qt.point(12, 10));
        compare(at("notificationTitle"), 12 + 32 + 12);
        compare(at("notificationTime") + findChild(card, "notificationTime").width, card.width - 12);
        const trailing = findChild(card, "notificationTime").parent;
        compare(trailing.mapToItem(card, 0, 0).x - at("notificationTitle") - title.width, 10);
        compare(trailing.width, Math.max(22, findChild(card, "notificationTime").implicitWidth));
        const width = title.width;
        mouseMove(title, 5, 5);
        tryCompare(findChild(card, "dismissNotification").parent, "opacity", 1);
        compare(title.width, width, "the text keeps its width under the pointer");
    }
    // A finger gives no hover. The first tap shows the buttons, and only the
    // second one dismisses.
    function test_a_tap_on_the_time_dismisses_nothing() {
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: payload()
        });
        verify(waitForRendering(card));
        let dismissed = 0;
        card.dismissRequested.connect(() => ++dismissed);
        const button = findChild(card, "dismissNotification");
        const tap = () => {
            const touch = touchEvent(button);
            touch.press(1, button).commit();
            touch.release(1, button).commit();
        };
        tap();
        compare(dismissed, 0);
        tryCompare(button.parent, "opacity", 1);
        tap();
        compare(dismissed, 1);
    }
    function test_hidden_previews_remove_content_and_accessible_text() {
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: payload(),
            previews: false
        });
        compare(findChild(card, "notificationMessage").text, "");
        verify(!card.Accessible.name.includes("Private title"));
        verify(!findChild(card, "notificationReplyAction"));
        card.previews = true;
        compare(findChild(card, "notificationMessage").text, payload().body);
    }
    function test_a_hidden_card_is_as_high_as_each_other_card() {
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: payload()
        });
        const height = card.implicitHeight;
        card.previews = false;
        compare(card.implicitHeight, height);
    }
    function test_reply_draft_survives_payload_replacement() {
        const backend = createTemporaryObject(backendComponent, testCase);
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: payload(),
            backend: backend
        });
        findChild(card, "notificationReplyAction").clicked();
        const reply = findChild(card, "notificationReply");
        reply.text = "Keep my draft";
        const updated = payload();
        updated.body = "New content";
        card.notification = updated;
        compare(reply.text, "Keep my draft");
        verify(card.replying);
        reply.forceActiveFocus();
        tryCompare(reply, "activeFocus", true);
        findChild(card, "sendNotificationReply").clicked();
        compare(backend.replies, 1);
        compare(backend.lastReply, "Keep my draft");
        compare(reply.text, "");
        // A resident notification stays, so a later key must not go to the hidden field.
        verify(!reply.activeFocus);
        keyClick(Qt.Key_A);
        compare(reply.text, "");
    }
    function test_a_new_text_leaves_the_focus_on_an_action() {
        const message = (body, keys) => Object.assign(payload(), {
                body,
                actions: keys.map(key => ({
                            key,
                            label: key
                        }))
            });
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: message("One", ["open", "mute"]),
            expanded: true
        });
        const action = label => FocusChecks.itemsUnder(card, node => node.objectName === "notificationAction" && node.label === label)[0];
        const focused = action("mute");
        verify(focused.visible);
        focused.forceActiveFocus(Qt.TabFocusReason);
        verify(focused.activeFocus);
        card.notification = message("Two", ["open", "later", "mute"]);
        verify(focused.activeFocus);
        card.notification = message("Three", ["open", "later"]);
        verify(action("later").activeFocus);
        card.notification = Object.assign(message("Other", ["open", "later"]), {
            id: card.notification.id + 1
        });
        verify(!action("later").activeFocus, "a different message");
        card.notification = message("Three", ["open", "later"]);
        action("later").forceActiveFocus(Qt.TabFocusReason);
        card.notification = message("Four", []);
        verify(findChild(card, "notificationOpener").activeFocus, "no action is left");
    }
    function test_privacy_clears_an_open_reply() {
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: payload()
        });
        findChild(card, "notificationReplyAction").clicked();
        findChild(card, "notificationReply").text = "Private draft";
        findChild(card, "notificationReply").forceActiveFocus();
        card.previews = false;
        verify(!card.replying);
        verify(!findChild(card, "notificationReply").activeFocus);
        compare(findChild(card, "notificationReply").text, "");
    }

    function listed(over: var, properties: var): Item {
        return createTemporaryObject(cardComponent, testCase, Object.assign({
            "previews": true,
            "notification": Object.assign(payload(), over)
        }, properties ?? {}));
    }

    // Without an icon of the sender, the card has the bell, or the warning when it is critical.
    function test_theIconOfTheSender() {
        const glyph = over => findChild(listed(over), "notificationIcon").glyph;
        compare(glyph({
            "appIcon": "drive-harddisk"
        }), "disk");
        compare(glyph({
            "appIcon": ""
        }), "bell");
        compare(glyph({
            "appIcon": "",
            "urgency": 2
        }), "warning");
    }

    // The icon of a sender has the tone of the app, and a critical one is red.
    function test_theIconHasTheToneOfTheSender() {
        verify(!Qt.colorEqual(Design.Theme.purple, Design.Theme.accent));
        const icon = card => findChild(card, "notificationIcon").color;
        verify(Qt.colorEqual(icon(listed({}, {
            "tone": "purple"
        })), Design.Theme.purple));
        verify(Qt.colorEqual(icon(listed({})), Design.Theme.accent));
        verify(Qt.colorEqual(icon(listed({
            "urgency": 2
        }, {
            "tone": "purple"
        })), Design.Theme.danger));
    }

    function test_theTimeIsShort_data() {
        return [
            {
                "tag": "now",
                "minutes": 0.5,
                "text": "now"
            },
            {
                "tag": "one minute",
                "minutes": 1.5,
                "text": "1m"
            },
            {
                "tag": "59 minutes",
                "minutes": 59.5,
                "text": "59m"
            },
            {
                "tag": "one hour",
                "minutes": 60.5,
                "text": "1h"
            },
            {
                "tag": "23 hours",
                "minutes": 24 * 60 - 0.5,
                "text": "23h"
            },
            {
                "tag": "one day",
                "minutes": 24 * 60 + 0.5,
                "text": "1d"
            },
            {
                "tag": "nine days",
                "minutes": 9 * 24 * 60 + 0.5,
                "text": "9d"
            }
        ];
    }
    function test_theTimeIsShort(data) {
        const timestamp = new Date(Date.now() - data.minutes * 60000);
        const card = listed({
            "timestamp": timestamp
        });
        compare(findChild(card, "notificationTime").text, data.text);
        // A screen reader gets the date and the time.
        const full = timestamp.toLocaleString(Qt.locale(), Locale.ShortFormat);
        verify(card.Accessible.description.includes(full));
    }
    // A tooltip would cover what is above the card, and a press shows all of the text.
    function test_noTooltipOpensOverTheCard() {
        const card = listed({
            "timestamp": new Date(Date.now() - 3600000)
        });
        verify(waitForRendering(card));
        const popups = () => Array.from(testCase.Overlay.overlay.children).filter(item => item.visible).length;
        for (const name of ["notificationTitle", "notificationMessage", "notificationIcon"]) {
            mouseMove(findChild(card, name), 5, 5);
            tryCompare(findChild(card, "notificationHover"), "shown", true);
            wait(1000);
            compare(popups(), 0, name);
            mouseMove(testCase, testCase.width - 1, testCase.height - 1);
        }
        verify(findChild(card, "notificationMessage").truncated);
        compare(findChild(card, "notificationOpener").text, "Read full message");
    }
    // The clock of a hidden card stops, so the card reads it when it shows again.
    function test_theTimeIsRightWhenTheCardShowsAgain() {
        const card = listed({
            "timestamp": new Date(Date.now() - 3600000)
        });
        card.visible = false;
        card.now = Date.now() - 3600000;
        card.visible = true;
        tryCompare(findChild(card, "notificationTime"), "text", "1h");
    }

    // In the list, a critical card is as high as each other card, and it opens.
    function test_aCriticalCardOpensToItsFullText() {
        const plain = listed({});
        const card = listed({
            "urgency": 2
        });
        const body = findChild(card, "notificationMessage");
        tryVerify(() => body.truncated);
        verify(waitForRendering(card));
        compare(body.lineCount, 1);
        compare(card.implicitHeight, plain.implicitHeight);
        mouseClick(body);
        verify(card.expanded);
        tryVerify(() => !body.truncated && body.lineCount > 3);
        verify(findChild(card, "notificationReplyAction").visible);
    }
}
