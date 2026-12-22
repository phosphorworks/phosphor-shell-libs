// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import QtTest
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

            signal entriesChanged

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

    // The line for the earlier notifications of a group shows their
    // number, and a screen reader gets the whole sentence.
    function test_the_earlier_line_shows_a_number() {
        const backend = createTemporaryObject(backendComp, testCase, {
            "count": 4,
            "rows": [
                {
                    "kind": "earlier",
                    "key": "earlier:builder",
                    "payload": {
                        "groupKey": "builder",
                        "count": 4
                    }
                }
            ]
        });
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        tryVerify(() => findChild(center, "notificationEarlier") !== null);
        const button = findChild(center, "notificationEarlier");
        compare(button.text, "3");
        compare(button.Accessible.name, "Earlier notifications: 3");
        mouseClick(button);
        compare(center.expandedGroups, ["builder"]);
        compare(button.Accessible.name, "Show fewer notifications");
    }
}
