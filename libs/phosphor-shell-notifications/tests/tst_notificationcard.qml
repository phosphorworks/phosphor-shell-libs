// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Design as Design
import Phosphor.Notifications

TestCase {
    id: testCase
    name: "NotificationCard"
    when: windowShown
    width: 500
    height: 900
    visible: true
    Component {
        id: cardComponent
        NotificationCard {
            width: 396
            height: implicitHeight
            arrival: true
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
            unread: true,
            actions: [
                {
                    key: "inline-reply",
                    label: "Reply"
                }
            ]
        };
    }
    // The height of an open picture has a limit. The round corners are the
    // corners of the picture, also when it is not as wide as the card.
    function test_theRoundCornersFitATallPicture() {
        const card = createTemporaryObject(cardComponent, testCase, {
            "expanded": true,
            "notification": Object.assign(payload(), {
                "actions": [],
                "imageSource": "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='200' height='800'%3E%3Crect width='200' height='800' fill='%23f00'/%3E%3C/svg%3E"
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
            "arrival": false,
            "previews": true,
            "notification": notification
        });
        const pictured = createTemporaryObject(cardComponent, testCase, {
            "arrival": false,
            "previews": true,
            "notification": Object.assign({
                "imageSource": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=="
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
        const toggle = findChild(card, "expandNotification");
        tryVerify(() => body.truncated && toggle.visible);
        verify(waitForRendering(card));
        const collapsed = card.height;
        toggle.clicked();
        verify(card.expanded);
        tryVerify(() => card.height > collapsed);
        compare(body.text, payload().body);
        verify(card.held, "expanded content pauses expiry");
        toggle.clicked();
        tryCompare(card, "height", collapsed);
    }
    function test_a_long_message_with_no_action_expands() {
        const value = payload();
        value.actions = [];
        const card = createTemporaryObject(cardComponent, testCase, {
            notification: value
        });
        const toggle = findChild(card, "expandNotification");
        tryVerify(() => toggle.visible);
        verify(waitForRendering(card));
        mouseClick(toggle);
        verify(card.expanded);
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
            "arrival": false,
            "previews": true,
            "notification": Object.assign(payload(), over)
        }, properties ?? {}));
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
                "text": "Now"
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
        // The date and the time stay in the tooltip and for a screen reader.
        const full = timestamp.toLocaleString(Qt.locale(), Locale.ShortFormat);
        compare(findChild(card, "notificationTimeTip").text, full);
        verify(card.Accessible.description.includes(full));
    }
    function test_theTooltipOfTheTimeOpens() {
        const card = listed({
            "timestamp": new Date(Date.now() - 3600000)
        });
        verify(waitForRendering(card));
        const title = findChild(card, "notificationTitle");
        const tip = findChild(card, "notificationTimeTip");
        verify(!tip.visible);
        mouseMove(title, 5, 5);
        tryVerify(() => tip.visible);
        compare(tip.contentItem.font.weight, Design.Metrics.weightBody);
        mouseMove(testCase, testCase.width - 1, testCase.height - 1);
        tryVerify(() => !tip.visible);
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
    function test_aCriticalArrivalShowsMore() {
        const card = createTemporaryObject(cardComponent, testCase, {
            "previews": true,
            "notification": Object.assign(payload(), {
                "urgency": 2
            })
        });
        tryCompare(findChild(card, "notificationMessage"), "lineCount", 3);
        verify(findChild(card, "notificationReplyAction").visible);
    }
}
