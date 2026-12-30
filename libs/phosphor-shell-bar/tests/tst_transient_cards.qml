// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The two transient cards of the drawer: a new notification, and the small
// display for a level, a state, a power profile or a track.

import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design

TestCase {
    id: testCase

    name: "TransientCards"
    when: windowShown
    width: 400
    height: 400
    visible: true

    Component {
        id: toastComponent

        ToastDrawerCard {
            height: implicitHeight
        }
    }

    Component {
        id: osdComponent

        OsdDrawerPanel {}
    }

    SignalSpy {
        id: fullSpy

        signalName: "fullMessageRequested"
    }

    SignalSpy {
        id: actionSpy

        signalName: "actionRequested"
    }

    SignalSpy {
        id: inboxSpy

        signalName: "openInboxRequested"
    }

    function toast(notification: var, values: var): var {
        const item = createTemporaryObject(toastComponent, testCase, Object.assign({
            "notification": Object.assign({
                "id": 7,
                "summary": "Backup",
                "body": "Done"
            }, notification)
        }, values ?? {}));
        verify(item);
        actionSpy.target = item;
        inboxSpy.target = item;
        actionSpy.clear();
        inboxSpy.clear();
        waitForRendering(item);
        return item;
    }

    readonly property var _view: ({
            "key": "view",
            "label": "View backup"
        })

    // A file loads at once. Qt loads a data: URL in a thread, and does not delete it when the card goes at that time.
    readonly property string _picture: Qt.resolvedUrl("square.svg")

    // As in the notification center: small beside the text, and large above the buttons.
    function test_the_popup_shows_the_picture_of_the_notification() {
        const closed = toast({
            "imageSource": testCase._picture
        });
        const shown = item => {
            const shot = grabImage(item);
            for (let y = 0; y < item.height; y += 4)
                for (let x = 0; x < item.width; x += 4)
                    if (Qt.colorEqual(shot.pixel(x, y), "#ff0000"))
                        return true;
            return false;
        };
        tryVerify(() => shown(closed), 5000, "the popup shows the picture");
        // The next popup is at the same place, and an image has all items there.
        closed.visible = false;
        const plain = toast({});
        compare(closed.implicitHeight, plain.implicitHeight, "a small picture does not make the popup higher");
        verify(!shown(plain), "a popup with no picture");
        plain.visible = false;

        const open = toast({
            "imageSource": testCase._picture,
            "actions": [testCase._view]
        });
        tryVerify(() => shown(open), 5000, "the popup with buttons shows the picture");
        const buttons = toast({
            "actions": [testCase._view]
        });
        verify(open.implicitHeight > buttons.implicitHeight + 100, "the picture above the buttons is large");
        buttons.visible = false;
        actionSpy.target = open;
        const button = findChild(open, "toastAction-view");
        verify(button.visible);
        mouseClick(button);
        compare(actionSpy.count, 1);

        open.visible = false;

        // An open popup follows its notification and the setting for previews.
        const live = toast({});
        const withPicture = {
            "id": 7,
            "summary": "Backup",
            "imageSource": testCase._picture
        };
        live.notification = withPicture;
        tryVerify(() => shown(live), 5000, "the popup shows a picture that comes later");
        live.notification = null;
        tryVerify(() => !shown(live), 5000, "no notification has no picture");
        live.notification = withPicture;
        tryVerify(() => shown(live));
        live.hidePreview = true;
        tryVerify(() => !shown(live), 5000, "a hidden preview also hides the picture");
    }

    function test_a_message_of_the_system_has_three_lines() {
        const long = {
            "body": "appearance.json, line 4: a comma is missing after the value. ".repeat(6)
        };
        const low = toast({}).implicitHeight;
        // Nothing that an app sends gives it the lines.
        const app = toast(Object.assign({
            "fromSystem": true,
            "appName": "Phosphor"
        }, long));
        compare(app.implicitHeight, low, "a popup of an app has one line");
        const system = toast(long, {
            "fromSystem": true
        });
        const text = findChild(system, "notificationBody");
        compare(text.lineCount, 3);
        verify(text.truncated, "a longer text ends with an ellipsis");
        verify(system.implicitHeight > low);
        compare(findChild(app, "notificationBody").lineCount, 1);
        compare(toast({}, {
            "fromSystem": true
        }).implicitHeight, low, "a short text keeps the height");
        compare(toast(long, {
            "fromSystem": true,
            "hidePreview": true
        }).implicitHeight, low, "a hidden preview keeps the height");
    }

    function test_the_rest_of_a_message_has_a_button_data() {
        const long = "appearance.json, line 4: a comma is missing after the value. ".repeat(6);
        return [
            {
                "tag": "cut",
                "body": long,
                "shown": true
            },
            {
                "tag": "whole",
                "body": "idle.json: the file is empty.",
                "shown": false
            },
            {
                "tag": "of an app",
                "body": long,
                "app": true,
                "shown": false
            },
            {
                "tag": "hidden preview",
                "body": long,
                "hidden": true,
                "shown": false
            },
            {
                "tag": "with actions",
                "body": long,
                "actions": true,
                "shown": true
            },
            {
                "tag": "four lines with actions",
                "body": "appearance.json, line 4: a comma is missing after the value. ".repeat(4),
                "actions": true,
                "shown": false
            },
            {
                "tag": "cut title",
                "summary": "Mistake in a settings file ".repeat(6),
                "body": "idle.json: the file is empty.",
                "shown": true
            },
            {
                "tag": "whole with actions",
                "body": "idle.json: the file is empty.",
                "actions": true,
                "shown": false
            }
        ];
    }

    function test_the_rest_of_a_message_has_a_button(data) {
        const item = toast({
            "id": 7,
            "summary": data.summary ?? "Mistake in a settings file",
            "body": data.body,
            "actions": data.actions ? [testCase._view] : []
        }, {
            "fromSystem": !data.app,
            "hidePreview": data.hidden === true
        });
        const button = findChild(item, "toastFullMessage");
        tryCompare(button, "visible", data.shown);
        if (!data.shown)
            return;
        verify(item.implicitHeight >= button.mapToItem(item, 0, button.height).y);
        fullSpy.clear();
        fullSpy.target = item;
        mouseClick(button);
        compare(fullSpy.count, 1);
        compare(fullSpy.signalArguments[0][0], 7);
        // A card that is not as wide as the text of the button cuts the button.
        const wide = button.width;
        item.width = Math.round(wide * 0.8);
        tryVerify(() => button.width < wide);
        verify(button.mapToItem(item, button.width, 0).x <= item.width);
    }

    function test_an_action_is_sent_data() {
        return [
            {
                "tag": "normal",
                "urgency": 1
            },
            {
                "tag": "critical",
                "urgency": 2
            }
        ];
    }

    function test_an_action_is_sent(data) {
        const item = toast({
            "urgency": data.urgency,
            "actions": [testCase._view]
        });
        const button = findChild(item, "toastAction-view");
        verify(button);
        verify(button.visible);
        compare(button.text, "View backup");
        mouseClick(button);
        compare(actionSpy.count, 1);
        compare(actionSpy.signalArguments[0][0], 7);
        compare(actionSpy.signalArguments[0][1], "view");
        compare(inboxSpy.count, 0);
    }

    function test_the_distances_around_the_buttons_data() {
        return [
            {
                "tag": "of an app",
                "actions": [testCase._view],
                "button": "toastAction-view"
            },
            {
                "tag": "full message",
                "fromSystem": true,
                "button": "toastFullMessage"
            }
        ];
    }

    // The card of the design has these distances: 8 px above the buttons, 6 px below them to its edge, and 8 px from
    // there to the line of the time.
    function test_the_distances_around_the_buttons(data) {
        const item = toast({
            "body": "appearance.json, line 4: a comma is missing after the value. ".repeat(6),
            "actions": data.actions ?? []
        }, {
            "fromSystem": data.fromSystem === true,
            "timeoutProgress": 0.5
        });
        const button = findChild(item, data.button);
        tryCompare(button, "visible", true);
        const body = findChild(item, "notificationBody");
        const line = findChild(item, "toastTime");
        const top = button.mapToItem(item, 0, 0).y;
        fuzzyCompare(top - body.mapToItem(item, 0, body.height).y, 8, 0.01);
        fuzzyCompare(line.mapToItem(item, 0, 0).y - top - button.height, 14, 0.01);
        // The space beside the buttons belongs to the card, and a press on the card opens the notification center.
        mouseClick(item, button.mapToItem(item, button.width, 0).x + 20, top + button.height / 2);
        compare(inboxSpy.count, 1);
    }

    function test_long_actions_stay_in_the_card() {
        const item = toast({
            "actions": [1, 2, 3, 4].map(index => ({
                        "key": "a" + index,
                        "label": "A long name of action " + index
                    }))
        });
        for (let index = 1; index <= 4; ++index) {
            const button = findChild(item, "toastAction-a" + index);
            const at = button.mapToItem(item, 0, 0);
            verify(at.x >= 0 && at.x + button.width <= item.width, "action " + index + " is in the card");
            verify(at.y + button.height <= item.implicitHeight, "action " + index + " is above the edge");
        }
    }

    function test_an_ampersand_shows() {
        const item = toast({
            "actions": [
                {
                    "key": "save",
                    "label": "Save & close"
                }
            ]
        });
        compare(findChild(item, "toastAction-save").text, "Save && close");
        compare(findChild(item, "toastAction-save").Accessible.name, "Save & close");
    }

    function test_a_reply_opens_the_inbox() {
        const item = toast({
            "actions": [
                {
                    "key": "inline-reply",
                    "label": ""
                }
            ]
        });
        mouseClick(findChild(item, "toastAction-inline-reply"));
        compare(actionSpy.count, 0);
        compare(inboxSpy.count, 1);
    }

    function test_a_hidden_preview_hides_the_actions() {
        const item = toast({
            "actions": [testCase._view]
        }, {
            "hidePreview": true
        });
        compare(findChild(item, "toastAction-view"), null);
        verify(!findChild(item, "toastActions").visible);
    }

    function test_the_line_shows_the_time_that_is_left() {
        const item = toast({}, {
            "timeoutProgress": 1
        });
        const line = findChild(item, "toastTimeLeft");
        const full = line.width;
        const height = item.implicitHeight;
        item.timeoutProgress = 0.5;
        fuzzyCompare(line.width, full / 2, 0.5);
        const color = String(line.color);
        const name = findChild(item, "toastTime").Accessible.name;
        item.paused = true;
        verify(String(line.color) !== color, "the color shows that the time stops");
        verify(findChild(item, "toastTime").Accessible.name !== name, "a screen reader gets it too");
        compare(item.implicitHeight, height);
        item.timeoutProgress = -1;
        verify(!findChild(item, "toastTime").visible);
    }

    function test_the_pointer_sets_hovered() {
        const item = toast({});
        mouseMove(item, item.width / 2, 20);
        tryCompare(item, "hovered", true);
        mouseMove(testCase, 390, 390);
        tryCompare(item, "hovered", false);
    }

    function test_the_icon_of_the_app_shows() {
        const icon = findChild(toast({
            "appIcon": "org.example.Backup"
        }), "toastAppIcon");
        compare(icon.source, "org.example.Backup");
        // A word in the name of the app selects no icon.
        const none = findChild(toast({
            "appName": "Screenshot"
        }), "toastAppIcon");
        compare(none.source, "");
        compare(none.glyph, "bell");
        compare(findChild(toast({
            "urgency": 2
        }), "toastAppIcon").glyph, "warning");
        // The icon has the size of the design, in the middle of the plate of 32 px.
        const disk = toast({
            "appIcon": "drive-harddisk"
        });
        const tile = findChild(disk, "toastAppIcon");
        compare(tile.glyph, "disk");
        compare(tile.width, Design.Metrics.iconSize);
        compare(tile.mapToItem(disk, tile.width / 2, tile.height / 2), Qt.point(Design.Metrics.pad + 18, Design.Metrics.space8 + 22));
    }

    function test_osd_data() {
        return [
            {
                "tag": "volume",
                "props": {
                    "kind": "volume",
                    "value": 62
                },
                "level": true,
                "accessible": "Volume, 62"
            },
            {
                "tag": "muted volume",
                "props": {
                    "kind": "volume"
                },
                "level": true,
                "accessible": "Volume, off"
            },
            {
                "tag": "brightness at 0",
                "props": {
                    "kind": "brightness"
                },
                "level": true,
                "accessible": "Brightness, 0"
            },
            {
                "tag": "keyboard",
                "props": {
                    "kind": "keyboard",
                    "value": 50
                },
                "level": true,
                "accessible": "Keyboard light, 50"
            },
            {
                "tag": "profile",
                "props": {
                    "kind": "profile",
                    "profile": "performance",
                    "text": "Performance"
                },
                "level": false,
                "chip": "Performance",
                "width": 280
            },
            {
                "tag": "track",
                "props": {
                    "kind": "track",
                    "text": "Halcyon",
                    "subtext": "Orbital"
                },
                "level": false,
                "name": "Halcyon",
                "subtext": "Orbital",
                "width": 280
            },
            {
                "tag": "microphone level",
                "props": {
                    "kind": "micLevel",
                    "value": 64
                },
                "level": true,
                "accessible": "Microphone, 64"
            },
            {
                "tag": "microphone on",
                "props": {
                    "kind": "mic",
                    "active": true
                },
                "level": false,
                "accessible": "Microphone, on",
                "width": 240
            },
            {
                "tag": "microphone off",
                "props": {
                    "kind": "mic"
                },
                "level": false,
                "accessible": "Microphone, off",
                "width": 240
            }
        ];
    }

    function test_osd(data) {
        const item = createTemporaryObject(osdComponent, testCase, data.props);
        verify(item);
        compare(findChild(item, "osdMeter").visible, data.level);
        compare(findChild(item, "osdChip").visible, data.chip !== undefined);
        if (data.level) {
            compare(findChild(item, "osdNumber").Accessible.name, data.accessible);
            return;
        }
        if (data.chip)
            compare(findChild(item, "osdChip").text, data.chip);
        if (data.name)
            compare(findChild(item, "osdName").text, data.name);
        if (data.accessible)
            compare(findChild(item, "osdName").Accessible.name, data.accessible);
        compare(findChild(item, "osdSubtext").visible, data.subtext !== undefined);
        compare(item.implicitWidth, data.width);
    }

    function test_a_very_long_text_keeps_the_buttons() {
        const item = toast({
            "body": "An error dump with many words. ".repeat(200),
            "actions": [testCase._view]
        });
        verify(item.implicitHeight < 300, "the card is " + item.implicitHeight + " px high");
        verify(item._body.startsWith("An error dump") && item._body.endsWith("…"));
        for (const count of [40, 200]) {
            const lines = toast({
                "body": "line\n".repeat(count),
                "actions": [testCase._view]
            });
            verify(lines.implicitHeight < 300, "the card is " + lines.implicitHeight + " px high");
        }
        const emoji = toast({
            "body": "a" + "😀".repeat(400),
            "actions": [testCase._view]
        });
        compare(emoji._body, "a" + "😀".repeat(139) + "…");
    }

    function test_a_text_has_its_own_icon_data(): var {
        return [
            {
                "tag": "a name of the design",
                "icon": "camera",
                "shown": "camera"
            },
            {
                "tag": "a name of a service",
                "icon": "audio-headphones",
                "shown": "headphones"
            },
            {
                "tag": "a warning",
                "icon": "dialog-warning-symbolic",
                "shown": "warning"
            },
            {
                "tag": "a microphone is no phone",
                "icon": "audio-input-microphone",
                "shown": "microphone"
            },
            {
                "tag": "an update is no pda",
                "icon": "software-update-available",
                "shown": "info"
            },
            {
                "tag": "a pda",
                "icon": "pda",
                "shown": "phone"
            },
            {
                "tag": "an unknown name",
                "icon": "nothing-like-this",
                "shown": "info"
            },
            {
                "tag": "a name of each object",
                "icon": "toString",
                "shown": "info"
            },
            {
                "tag": "no name",
                "icon": "",
                "shown": "info"
            }
        ];
    }

    function test_a_text_has_its_own_icon(data: var): void {
        const item = createTemporaryObject(osdComponent, testCase, {
            "kind": "text",
            "icon": data.icon,
            "text": "Screenshot saved"
        });
        compare(findChild(item, "osdIcon").name, data.shown);
        compare(findChild(item, "osdName").text, "Screenshot saved");
        verify(!findChild(item, "osdSubtext").visible);
        verify(findChild(item, "osdName").visible);
        verify(!findChild(item, "osdNumber").visible);
    }

    function test_a_text_is_one_line(): void {
        const item = createTemporaryObject(osdComponent, testCase, {
            "kind": "text",
            "text": "Saved"
        });
        const height = item.implicitHeight;
        item.text = "\n Saved\n2 files\n";
        compare(findChild(item, "osdName").text, "Saved 2 files");
        compare(item.implicitHeight, height);
        verify(!findChild(item, "osdName").truncated);
        item.text = "The second monitor shows the same picture as the first one";
        verify(findChild(item, "osdName").truncated);
        compare(item.implicitHeight, height);
        compare(item.implicitWidth, 280);
    }

    // No word tells on and off, so the color of the icon must.
    function test_the_icon_shows_on_and_off() {
        const item = createTemporaryObject(osdComponent, testCase, {
            "kind": "mic"
        });
        const off = String(findChild(item, "osdIcon").color);
        item.active = true;
        verify(String(findChild(item, "osdIcon").color) !== off);
    }

    function test_the_level_of_a_microphone_that_is_off_is_quiet() {
        const item = createTemporaryObject(osdComponent, testCase, {
            "kind": "micLevel",
            "value": 64
        });
        const icon = findChild(item, "osdIcon");
        compare(icon.name, "microphone");
        compare(findChild(item, "osdNumber").text, "64");
        verify(Qt.colorEqual(icon.color, Design.Theme.text));
        item.value = 0;
        compare(icon.name, "micOff");
        verify(Qt.colorEqual(icon.color, Design.Theme.muted));
        verify(Qt.colorEqual(findChild(item, "osdNumber").color, Design.Theme.muted));
        compare(findChild(item, "osdNumber").text, "0");
        compare(findChild(item, "osdMeter").value, 0);
    }

    // Only a sound has a mute state. A brightness of 0 is a level.
    function test_a_muted_volume_has_the_muted_color() {
        verify(!Qt.colorEqual(Design.Theme.muted, Design.Theme.text), "the two colors differ");
        const item = createTemporaryObject(osdComponent, testCase, {
            "kind": "volume",
            "value": 40
        });
        const icon = findChild(item, "osdIcon");
        const number = findChild(item, "osdNumber");
        verify(Qt.colorEqual(icon.color, Design.Theme.text));
        verify(Qt.colorEqual(number.color, Design.Theme.text));
        item.value = 0;
        verify(Qt.colorEqual(icon.color, Design.Theme.muted), "the icon of a muted volume");
        verify(Qt.colorEqual(number.color, Design.Theme.muted), "the number of a muted volume");
        item.kind = "brightness";
        verify(Qt.colorEqual(icon.color, Design.Theme.text), "the icon of the lowest brightness");
        verify(Qt.colorEqual(number.color, Design.Theme.text), "the number of the lowest brightness");
    }

    function test_a_card_with_buttons_shows_the_full_text() {
        const body = "Connect a charger or switch to the profile that uses less power.";
        const plain = toast({
            "body": body
        });
        const decision = toast({
            "body": body,
            "actions": [testCase._view]
        });
        const actions = findChild(decision, "toastActions");
        verify(decision.implicitHeight - actions.height > plain.implicitHeight + 10, "the text has more than one line");
    }
}
