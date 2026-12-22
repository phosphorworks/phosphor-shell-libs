// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The two transient cards of the drawer: a new notification, and the small
// display for a level, a state, a power profile or a track.

import QtQuick
import QtTest
import Phosphor.Bar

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
        verify(!findChild(item, "toastPaused").visible);
        item.paused = true;
        verify(findChild(item, "toastPaused").visible);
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
        verify(icon.visible);
        compare(icon.source, "org.example.Backup");
        // A word in the name of the app selects no icon.
        verify(!findChild(toast({
            "appName": "Screenshot"
        }), "toastAppIcon").visible);
    }

    function test_osd_data() {
        return [
            {
                "tag": "volume",
                "props": {
                    "kind": "volume",
                    "value": 62
                },
                "level": true
            },
            {
                "tag": "keyboard",
                "props": {
                    "kind": "keyboard",
                    "value": 50
                },
                "level": true
            },
            {
                "tag": "profile",
                "props": {
                    "kind": "profile",
                    "profile": "performance",
                    "text": "Performance",
                    "subtext": "Plugged in"
                },
                "level": false,
                "chip": "Performance",
                "subtext": "Plugged in"
            },
            {
                "tag": "track",
                "props": {
                    "kind": "track",
                    "text": "Halcyon",
                    "subtext": "Orbital"
                },
                "level": false,
                "chip": "Playing",
                "name": "Halcyon",
                "subtext": "Orbital"
            }
        ];
    }

    function test_osd(data) {
        const item = createTemporaryObject(osdComponent, testCase, data.props);
        verify(item);
        compare(findChild(item, "osdMeter").visible, data.level);
        compare(findChild(item, "osdChip").visible, !data.level);
        if (data.level)
            return;
        compare(findChild(item, "osdChip").text, data.chip);
        if (data.name)
            compare(findChild(item, "osdName").text, data.name);
        compare(findChild(item, "osdSubtext").text, data.subtext);
        verify(findChild(item, "osdSubtext").visible);
        compare(item.implicitWidth, 280);
    }
}
