// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The expiry pause that NotificationCenter asks the backend for carries a
// holder key of its own, so that the center does not end the pause of another
// surface when it lets go.

import QtQuick
import QtTest
import Phosphor.Notifications

TestCase {
    id: testCase

    name: "PauseHolders"
    when: windowShown
    width: 480
    height: 760
    visible: true

    Component {
        id: backendComp

        QtObject {
            property var pauses: []
            property int count: 1
            property int unreadCount: 1
            property bool serverActive: true
            property bool doNotDisturb: false
            property bool canUndo: false
            signal entriesChanged

            function setExpiryPaused(id, paused, holder) {
                pauses = pauses.concat([
                    {
                        "id": id,
                        "paused": paused,
                        "holder": holder
                    }
                ]);
            }
            function markAllRead() {
                unreadCount = 0;
            }
            function dismissPopup(id) {
            }
            function dismiss(id) {
            }
            function presentation(unreadOnly, byApp, expandedGroups) {
                return [
                    {
                        "key": "n:7",
                        "kind": "notification",
                        "payload": {
                            "id": 7,
                            "appName": "Mail",
                            "summary": "Center card",
                            "body": "",
                            "live": true,
                            "actions": []
                        }
                    }
                ];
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

    // The first item under @p item, a delegate included, that has every
    // property and signal in @p members.
    function findWith(item, members) {
        if (!item)
            return null;
        if (members.every(m => item[m] !== undefined))
            return item;
        const lists = [item.children];
        if (item.contentItem)
            lists.push(item.contentItem.children);
        for (const list of lists) {
            for (let i = 0; i < list.length; ++i) {
                const found = findWith(list[i], members);
                if (found)
                    return found;
            }
        }
        return null;
    }

    function test_center_card_pauses_as_the_center_holder() {
        const backend = createTemporaryObject(backendComp, testCase);
        const center = createTemporaryObject(centerComp, testCase, {
            "backend": backend
        });
        let card = null;
        tryVerify(() => {
            card = findWith(center, ["pauseRequested", "dismissRequested", "notification"]);
            return card !== null;
        }, 2000, "the center card exists");
        card.pauseRequested(true);
        compare(backend.pauses.length, 1);
        compare(backend.pauses[0].id, 7);
        compare(backend.pauses[0].paused, true);
        compare(backend.pauses[0].holder, "center");
    }
}
