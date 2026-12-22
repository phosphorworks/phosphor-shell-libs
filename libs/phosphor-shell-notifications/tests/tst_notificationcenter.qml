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
        id: centerComp

        NotificationCenter {
            width: 444
            height: 680
        }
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
