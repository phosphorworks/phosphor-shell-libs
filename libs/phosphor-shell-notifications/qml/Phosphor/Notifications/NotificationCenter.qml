// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

FocusScope {
    id: root
    property var backend: null
    property var rulesModel: null
    property bool showingRules: false
    property var expandedGroups: []
    // The notification that opens with the center, with the keyboard on it. 0 opens none.
    property int openId: 0
    // The same, until its card exists.
    property int _toOpen: 0
    property real railT: 0.8
    property bool inDrawer: false
    property bool previews: Appearance.notificationPreviews
    property bool byApp: Appearance.notificationGrouping === "app"
    // A change of the rules can change the tone of a sender.
    property int _rulesRevision: 0
    readonly property int total: backend ? backend.count : 0
    // Another program has the notifications of the desktop.
    readonly property bool elsewhere: backend !== null && !backend.serverActive
    // When do not disturb ends, or no text.
    readonly property string _quietEnd: {
        const until = backend?.doNotDisturbUntil;
        return until && !isNaN(until.getTime()) ? Qt.formatTime(until, "HH:mm") : "";
    }
    signal closeRequested
    implicitWidth: 344
    // The panel is as high as its content, up to the free height of the screen.
    implicitHeight: Math.min(root.maximumHeight, rulesLoader.item ? rulesLoader.item.implicitHeight : inboxView.implicitHeight + Design.Metrics.space8 + Design.Metrics.pad)
    property real maximumHeight: Math.max(180, Screen.height - Appearance.barOffset - Appearance.barHeight - 40)
    readonly property int popoutTopInset: Appearance.bottom ? 24 : Appearance.barOffset + Appearance.barHeight + 16
    focus: true
    Component.onCompleted: {
        _complete = true;
        sync();
        _markSeen();
        forceActiveFocus();
        _openMessage();
    }
    onOpenIdChanged: if (_complete)
        _openMessage()
    Keys.onEscapePressed: event => {
        if (root.showingRules) {
            root.showingRules = false;
            root.forceActiveFocus();
            event.accepted = true;
            return;
        }
        closeRequested();
        event.accepted = true;
    }
    onVisibleChanged: {
        if (!visible)
            showingRules = false;
        _markSeen();
    }
    onShowingRulesChanged: _markSeen()
    onElsewhereChanged: _markSeen()
    onRulesModelChanged: {
        if (!rulesModel)
            showingRules = false;
    }
    onByAppChanged: sync()
    onExpandedGroupsChanged: sync()
    // Hidden previews hide each text, also the ones that no card shows now.
    onPreviewsChanged: if (!previews) {
        _forgetReplies();
        Qt.callLater(sync);
    }
    onBackendChanged: {
        // The messages of the new backend are different ones, and none of them must take a key of the text.
        if (inbox.activeFocus && inbox.focused instanceof TextInput) {
            inbox.focus = false;
            root.forceActiveFocus();
        }
        _forgetReplies();
        sync();
        _markSeen();
        if (_toOpen !== 0)
            _openMessage();
    }
    // A notification has no read state of its own. The user sees them all here, so
    // the mark of the bell goes away.
    // Before the end of the creation, a hidden center is still visible.
    property bool _complete: false
    function _markSeen(): void {
        if (_complete && visible && !showingRules && backend && backend.serverActive && backend.unreadCount > 0)
            backend.markAllRead();
    }
    function _openMessage(): void {
        _toOpen = openId;
        if (openId === 0)
            return;
        // The message can be below the top of its stack.
        for (let i = 0; i < rows.count; ++i) {
            const payload = rows.get(i).payload;
            if (payload.groupIds && payload.groupIds.length > 1 && payload.groupIds.includes(openId) && !expandedGroups.includes(payload.groupKey)) {
                expandedGroups = expandedGroups.concat([payload.groupKey]);
                break;
            }
        }
        Qt.callLater(_openCard);
    }
    function _openCard(): void {
        if (_toOpen === 0 || !backend)
            return;
        for (let i = 0; i < rows.count; ++i) {
            if (rows.get(i).payload.id !== _toOpen)
                continue;
            inbox.positionViewAtIndex(i, ListView.Contain);
            const item = inbox.itemAtIndex(i);
            if (!item)
                return;
            _toOpen = 0;
            inbox.revealNext();
            item.card.open();
            return;
        }
        // The message is gone.
        _toOpen = 0;
    }
    // The rules know the tone of each app, for this list and for their own page.
    function _toneOf(payload: var, revision: int): string {
        return rulesModel ? rulesModel.toneFor(payload) : "";
    }
    Connections {
        target: root.rulesModel
        function onRulesChanged() {
            ++root._rulesRevision;
        }
    }
    function sync() {
        if (!backend)
            return;
        const next = _aroundReplies(backend.presentation(false, byApp, expandedGroups));
        const held = _heldFocus();
        let stack = [];
        for (let i = 0; i < next.length; ++i) {
            // The cards of an open stack are closer together than two stacks.
            const payload = next[i].payload;
            if (payload.groupIds)
                stack = expandedGroups.includes(payload.groupKey) ? payload.groupIds : [];
            const joined = !payload.groupIds && stack.includes(payload.id);
            let existing = i;
            while (existing < rows.count && rows.get(existing).key !== next[i].key)
                ++existing;
            if (existing === rows.count)
                rows.insert(i, Object.assign({}, next[i], {
                    "joined": joined
                }));
            else {
                if (existing !== i)
                    rows.move(existing, i, 1);
                rows.setProperty(i, "payload", payload);
                rows.setProperty(i, "joined", joined);
            }
        }
        if (rows.count > next.length)
            rows.remove(next.length, rows.count - next.length);
        _passFocus(held);
    }
    // The replies that the user did not send, by the ID of the message: `text`, and `open` for a field that shows. The
    // list can release a card at any time, and the text must not go with it.
    property var _replies: ({})
    function _keepReply(id: int, open: bool, text: string): void {
        const wasOpen = _replies[id]?.open ?? false;
        if (wasOpen && !open)
            _closeReplies([id]);
        if (open || text !== "")
            _replies[id] = {
                "open": open,
                "text": text,
                "pausedBy": _replies[id]?.pausedBy ?? null
            };
        else
            delete _replies[id];
        if (open && !wasOpen) {
            _replies[id].pausedBy = backend;
            backend?.setExpiryPaused(id, true, "reply");
        }
        // The card gets its usual place back. The card can still handle the key that closed the field.
        if (wasOpen && !open)
            Qt.callLater(sync);
    }
    // The message of an open reply does not expire, also while the list has released its card. So this pause is not the
    // one of the card.
    function _closeReplies(ids: var): void {
        for (const id of ids) {
            if (!_replies[id]?.open)
                continue;
            _replies[id].open = false;
            _replies[id].pausedBy?.setExpiryPaused(id, false, "reply");
            _replies[id].pausedBy = null;
        }
    }
    function _forgetReplies(): void {
        const ids = Object.keys(_replies).map(Number);
        _closeCards(ids);
        for (let at = 0; at < rows.count; ++at) {
            const card = inbox.itemAtIndex(at)?.card;
            if (card && ids.includes(rows.get(at).payload.id))
                card.replyText = "";
        }
        _replies = {};
    }
    Component.onDestruction: _closeReplies(Object.keys(_replies).map(Number))
    // A closed stack shows a closed card.
    function _closeCards(ids: var): void {
        _closeReplies(ids);
        for (let at = 0; at < rows.count; ++at) {
            const card = inbox.itemAtIndex(at)?.card;
            if (!card || !ids.includes(rows.get(at).payload.id))
                continue;
            card.closeReply();
            card.expanded = false;
        }
    }
    function _hasOpenReply(row: var): bool {
        return !!row.payload.live && (_replies[row.payload.id]?.open ?? false);
    }
    // The rows of the backend, in an order that leaves each card with an open reply in its place: no stack takes it in,
    // and no new card comes above it.
    function _aroundReplies(next: var): var {
        // A message that is gone has no reply.
        const ids = [].concat(...next.map(row => _idsOf(row.payload)));
        for (const id of Object.keys(_replies)) {
            if (ids.includes(Number(id)))
                continue;
            _closeReplies([Number(id)]);
            delete _replies[id];
        }
        const open = Object.keys(_replies).filter(id => _replies[id].open).map(Number);
        if (open.length === 0)
            return next;
        // A closed stack has only its first message, so the backend must also give the others.
        const opened = next.filter(row => row.payload.groupIds && !expandedGroups.includes(row.payload.groupKey) && open.some(id => row.payload.groupIds.includes(id))).map(row => row.payload.groupKey);
        const all = opened.length > 0 ? backend.presentation(false, byApp, expandedGroups.concat(opened)) : next;
        const stacks = [];
        for (let at = 0; at < all.length; ++at) {
            const group = all[at].payload.groupIds;
            const key = all[at].payload.groupKey;
            if (!group || !expandedGroups.concat(opened).includes(key)) {
                stacks.push([all[at]]);
                continue;
            }
            const cards = [all[at]];
            while (at + 1 < all.length && group.includes(all[at + 1].payload.id))
                cards.push(all[++at]);
            if (opened.includes(key)) {
                // The replies are cards of their own next to the closed stack.
                const own = cards.slice(1).filter(_hasOpenReply);
                stacks.push(...own.map(row => [row]));
                stacks.push(_stackOf(cards.filter(row => !own.includes(row)), key).slice(0, 1));
            } else {
                stacks.push(_stackOf(_belowReplies(cards, row => [row], row => [row.payload.id]), key));
            }
        }
        return [].concat(..._belowReplies(stacks, stack => stack, stack => [].concat(...stack.map(row => _idsOf(row.payload)))));
    }
    // The first card of a stack knows the others.
    function _stackOf(cards: var, key: string): var {
        return cards.map((row, at) => {
            const payload = Object.assign({}, row.payload);
            delete payload.groupKey;
            delete payload.groupIds;
            if (at === 0 && cards.length > 1) {
                payload.groupKey = key;
                payload.groupIds = cards.map(other => other.payload.id);
            }
            return Object.assign({}, row, {
                "payload": payload
            });
        });
    }
    // Sorts the items so that what was not above an open reply before does not come above it now. `idsOf` gives the
    // messages that tell the place of an item before.
    function _belowReplies(items: var, cardsOf: var, idsOf: var): var {
        const places = {};
        for (let at = 0; at < rows.count; ++at) {
            for (const id of _idsAt(at))
                places[id] = places[id] ?? at;
        }
        // A card of an open stack has a place of its own.
        for (let at = 0; at < rows.count; ++at)
            places[rows.get(at).payload.id] = at;
        const known = items.map((item, at) => ({
                    "item": item,
                    "at": at,
                    "place": Math.min(...idsOf(item).map(id => places[id] ?? Infinity)),
                    "open": cardsOf(item).some(_hasOpenReply)
                }));
        const replies = known.filter(entry => entry.open).map(entry => entry.place);
        // A reply is after the items above it, and before the items below it and the new ones.
        const rank = entry => 2 * replies.filter(place => entry.open ? place < entry.place : place <= entry.place).length + (entry.open ? 1 : 0);
        // sort() of QML does not keep the order of equal items.
        return known.sort((a, b) => rank(a) - rank(b) || a.at - b.at).map(entry => entry.item);
    }
    // The place of the keyboard in the list, or null.
    function _heldFocus(): var {
        const item = inbox.focused;
        if (!item || !inbox.activeFocus)
            return null;
        // The list can still have the places from before an earlier change.
        inbox.forceLayout();
        for (let i = 0; i < rows.count; ++i) {
            const row = inbox.itemAtIndex(i);
            let parent = item;
            while (parent && parent !== row)
                parent = parent.parent;
            if (!row || !parent)
                continue;
            const keys = _keys();
            return {
                "item": item,
                "key": keys[i],
                "ids": _idsAt(i),
                "after": keys.slice(i + 1),
                "index": i,
                "onDismiss": item === row.card.dismissButton,
                // The user writes, and a card must take no key of the text.
                "writes": item instanceof TextInput,
                "reason": item.visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason
            };
        }
        return null;
    }
    function _keys(): var {
        return Array.from({
            length: rows.count
        }, (_, at) => rows.get(at).key);
    }
    // An item in the card, and not the card itself.
    function _isInCard(item: Item, card: Item): bool {
        let parent = item ? item.parent : null;
        while (parent && parent !== card)
            parent = parent.parent;
        return parent !== null;
    }
    // The messages of a card: the ones of the stack, or its own.
    function _idsAt(at: int): var {
        return _idsOf(rows.get(at).payload);
    }
    function _idsOf(payload: var): var {
        return payload.groupIds ? Array.from(payload.groupIds) : [payload.id];
    }
    // When the card with the keyboard goes away, the card that now shows its message gets the keyboard, then the next
    // one, then the last one. The keyboard goes to the same button there. A card without it does not get the keyboard:
    // the next key of the user must not dismiss a message.
    function _passFocus(held: var): void {
        if (!held)
            return;
        inbox.forceLayout();
        const keys = _keys();
        let place = keys.indexOf(held.key);
        // The card is still there, and it can have a new button with the focus. The list releases a card that moves far away.
        if (place >= 0 && (inbox.focused === held.item || _isInCard(inbox.focused, inbox.itemAtIndex(place)?.card)))
            return;
        if (place < 0)
            place = keys.findIndex((_, at) => _idsAt(at).some(id => held.ids.includes(id)));
        if (place < 0)
            place = keys.indexOf(held.after.find(key => keys.includes(key)));
        if (place < 0)
            place = Math.min(held.index, keys.length - 1);
        if (place >= 0 && !held.writes) {
            // The list does not move under the pointer.
            if (held.reason === Qt.TabFocusReason && !inbox.itemAtIndex(place))
                inbox.positionViewAtIndex(place, ListView.Contain);
            const card = inbox.itemAtIndex(place)?.card;
            const button = held.onDismiss ? card?.dismissButton : card?.openerButton;
            if (button?.enabled) {
                button.forceActiveFocus(held.reason);
                return;
            }
        }
        // The list is a scope and would keep the focus.
        inbox.focus = false;
        root.forceActiveFocus();
    }
    Connections {
        target: root.backend
        function onEntriesChanged() {
            root.sync();
            root._markSeen();
        }
    }
    Timer {
        interval: 60000
        repeat: true
        running: root.visible
        onTriggered: root.sync()
    }
    ListModel {
        id: rows
        dynamicRoles: true
    }
    ShellSurface {
        anchors.fill: parent
        visible: !root.inDrawer
        railT: root.railT
    }
    ColumnLayout {
        id: inboxView
        objectName: "notificationInboxView"
        x: Design.Metrics.pad
        y: Design.Metrics.space8
        width: parent.width - 2 * x
        height: parent.height - y - Design.Metrics.pad
        visible: !root.showingRules
        spacing: Design.Metrics.gap
        // The user must know why no card came.
        Design.InlineMessage {
            objectName: "notificationQuiet"
            visible: root.backend !== null && root.backend.doNotDisturb && !root.elsewhere
            Layout.fillWidth: true
            text: root._quietEnd !== "" ? qsTr("Do not disturb is on until %1.").arg(root._quietEnd) : qsTr("Do not disturb is on.")
            font.pixelSize: Design.Metrics.textBody
            Design.PushButton {
                id: quietOff
                objectName: "notificationQuietOff"
                text: qsTr("Turn off")
                font.pixelSize: Design.Metrics.textBody
                Accessible.name: qsTr("Turn off do not disturb")
                onClicked: {
                    // The button goes away with the message, and the scope would give the focus back to it.
                    quietOff.focus = false;
                    root.forceActiveFocus();
                    root.backend.doNotDisturb = false;
                }
            }
        }
        ListView {
            id: inbox
            objectName: "notificationHistory"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: rows.count > 0 && !root.elsewhere
            // The focus ring of a card is outside the card, and the list cuts what is outside the list.
            readonly property real ringRoom: Design.Metrics.focusOffset
            Layout.margins: -ringRoom
            topMargin: ringRoom
            bottomMargin: ringRoom
            implicitHeight: contentHeight + 2 * ringRoom
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            // The list follows the keyboard. It stays under a press of the pointer,
            // or the button that the user presses would move away.
            readonly property Item focused: Window.activeFocusItem
            property bool _focusMoved: false
            // The next item with the focus shows, also when the keyboard did not move the focus to it.
            property bool _revealNext: false
            function revealNext(): void {
                _revealNext = true;
                _focusMoved = true;
                Window.window?.update();
            }
            onFocusedChanged: {
                _focusMoved = true;
                Window.window?.update();
            }
            // The field for a reply gets the focus before its card is higher. This
            // signal comes when the items of the frame have their places.
            Connections {
                target: inbox.Window.window
                enabled: inbox._focusMoved
                function onAfterAnimating(): void {
                    inbox._focusMoved = false;
                    const item = inbox.focused;
                    if (item && (inbox._revealNext || item.visualFocus === true || item.focusReason === Qt.TabFocusReason || item.focusReason === Qt.BacktabFocusReason))
                        inbox._reveal();
                    inbox._revealNext = false;
                }
            }
            // The user sees the text that they write, also when new cards moved the field.
            Connections {
                target: inbox.focused
                ignoreUnknownSignals: true
                function onTextEdited(): void {
                    inbox._reveal();
                }
            }
            function _reveal(): void {
                const item = focused;
                let parent = item ? item.parent : null;
                while (parent && parent !== contentItem)
                    parent = parent.parent;
                if (!parent)
                    return;
                const top = item.mapToItem(contentItem, 0, 0).y - ringRoom;
                const bottom = top + item.height + 2 * ringRoom;
                let y = contentY;
                if (top < y || bottom - top > height)
                    y = top;
                else if (bottom > y + height)
                    y = bottom - height;
                contentY = Math.max(originY - topMargin, Math.min(y, originY + contentHeight + bottomMargin - height));
            }
            model: rows
            // The list gives the focus to its current row at each change of the rows, and the cards have the focus here.
            currentIndex: -1
            keyNavigationEnabled: false
            cacheBuffer: 1200
            ScrollBar.vertical: ScrollBar {
                width: 4
                policy: inbox.contentHeight + 2 * inbox.ringRoom > inbox.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            delegate: Item {
                id: row
                required property int index
                required property var payload
                required property bool joined
                readonly property alias card: content
                // The backend that got the pause of this card, also after the center has a new one.
                property var pausedBy: null
                // One holder key for every center: a shell shows
                // one at a time.
                function pause(paused: bool): void {
                    pausedBy?.setExpiryPaused(payload.id, false, "center");
                    pausedBy = paused ? root.backend : null;
                    pausedBy?.setExpiryPaused(payload.id, true, "center");
                }
                Connections {
                    target: root
                    function onBackendChanged(): void {
                        row.pause(content.held);
                    }
                }
                Component.onCompleted: {
                    const reply = root._replies[payload.id];
                    if (reply) {
                        content.replying = reply.open && !!payload.live;
                        content.replyText = reply.text;
                    }
                    if (root._toOpen !== 0 && payload.id === root._toOpen)
                        Qt.callLater(root._openCard);
                }
                readonly property real gapAbove: index === 0 ? 0 : joined ? Design.Metrics.space6 : Design.Metrics.gap
                objectName: "notificationRow"
                width: inbox.width
                height: gapAbove + content.height
                NotificationCard {
                    id: content
                    x: inbox.ringRoom
                    y: row.gapAbove
                    notification: row.payload
                    backend: root.backend
                    previews: root.previews
                    tone: root._toneOf(row.payload, root._rulesRevision)
                    width: row.width - 2 * inbox.ringRoom
                    stackCount: row.payload.groupIds ? row.payload.groupIds.length : 1
                    stackOpen: root.expandedGroups.includes(row.payload.groupKey)
                    onReplyingChanged: root._keepReply(row.payload.id, replying, replyText)
                    onReplyTextChanged: root._keepReply(row.payload.id, replying, replyText)
                    onStackToggled: {
                        if (stackOpen)
                            root._closeCards(row.payload.groupIds);
                        const key = row.payload.groupKey;
                        root.expandedGroups = stackOpen ? root.expandedGroups.filter(value => value !== key) : root.expandedGroups.concat([key]);
                    }
                    onDismissRequested: stacked ? root.backend.clearGroup(row.payload.groupIds) : root.backend.dismiss(row.payload.id)
                    onPauseRequested: paused => row.pause(paused)
                }
            }
        }
        // The user must know why the list is not here.
        Design.InlineMessage {
            objectName: "notificationElsewhere"
            visible: root.elsewhere
            Layout.fillWidth: true
            text: qsTr("A different app shows the notifications.")
        }
        Item {
            objectName: "notificationEmpty"
            visible: rows.count === 0 && !root.elsewhere
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: Design.Metrics.rowHeight + Design.Metrics.space16
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("No notifications")
            Design.Icon {
                anchors.centerIn: parent
                name: root.backend && root.backend.doNotDisturb ? "bellOff" : "bell"
                size: Design.Metrics.iconLarge
                color: Design.Theme.muted
                opacity: 0.5
            }
        }
        Item {
            Layout.fillWidth: true
            visible: !root.elsewhere && (root.rulesModel !== null || root.total > 0 || (root.backend !== null && root.backend.canUndo))
            implicitHeight: Math.max(rulesButton.implicitHeight, clear.implicitHeight)
            // Nothing else in the shell opens the rules.
            Design.IconButton {
                id: rulesButton
                objectName: "notificationRulesButton"
                anchors.verticalCenter: parent.verticalCenter
                visible: root.rulesModel !== null
                iconName: "tune"
                text: qsTr("Notification rules")
                onClicked: root.showingRules = true
                PlainToolTip {
                    objectName: "notificationButtonTip"
                    shown: rulesButton.hovered
                    text: rulesButton.text
                }
            }
            Design.PushButton {
                id: undo
                objectName: "notificationUndo"
                anchors.centerIn: parent
                visible: root.backend ? root.backend.canUndo : false
                flat: true
                text: qsTr("Undo")
                font.pixelSize: Design.Metrics.textBody
                Accessible.name: qsTr("Undo clear")
                onClicked: root.backend.undoClear()
            }
            Design.PushButton {
                id: clear
                objectName: "notificationClearAll"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: root.total > 0
                flat: true
                text: qsTr("Clear")
                font.pixelSize: Design.Metrics.textBody
                Accessible.name: qsTr("Clear all notifications")
                onClicked: root.backend.clear()
            }
        }
    }
    Loader {
        id: rulesLoader
        objectName: "notificationRulesLoader"
        anchors.fill: parent
        active: root.rulesModel !== null && root.showingRules
        visible: active
        sourceComponent: NotificationRulesPanel {
            objectName: "notificationRulesPanel"
            rulesModel: root.rulesModel
            backend: root.backend
            canGoBack: true
            onBack: {
                root.showingRules = false;
                root.forceActiveFocus();
            }
        }
        onLoaded: Qt.callLater(() => {
            if (rulesLoader && rulesLoader.item)
                rulesLoader.item.forceActiveFocus();
        })
    }
}
