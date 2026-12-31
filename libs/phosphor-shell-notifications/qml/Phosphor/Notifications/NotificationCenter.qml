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
    onBackendChanged: {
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
        const next = backend.presentation(false, byApp, expandedGroups);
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
        const payload = rows.get(at).payload;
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
                Component.onCompleted: if (root._toOpen !== 0 && row.payload.id === root._toOpen)
                    Qt.callLater(root._openCard)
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
                    onStackToggled: {
                        // A closed stack shows a closed card.
                        if (stackOpen) {
                            closeReply();
                            expanded = false;
                        }
                        const key = row.payload.groupKey;
                        root.expandedGroups = stackOpen ? root.expandedGroups.filter(value => value !== key) : root.expandedGroups.concat([key]);
                    }
                    onDismissRequested: stacked ? root.backend.clearGroup(row.payload.groupIds) : root.backend.dismiss(row.payload.id)
                    // One holder key for every center: a shell shows
                    // one at a time.
                    onPauseRequested: paused => root.backend.setExpiryPaused(row.payload.id, paused, "center")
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
