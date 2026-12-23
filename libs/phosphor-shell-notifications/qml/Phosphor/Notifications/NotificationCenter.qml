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
    property bool unreadOnly: false
    property var expandedGroups: []
    property real railT: 0.8
    property bool inDrawer: false
    property bool previews: Appearance.notificationPreviews
    property bool byApp: Appearance.notificationGrouping === "app"
    // A change of the rules can change the tone of a sender.
    property int _rulesRevision: 0
    readonly property int total: backend ? backend.count : 0
    readonly property int unread: backend ? backend.unreadCount : 0
    readonly property bool available: backend ? backend.serverActive : false
    signal closeRequested
    implicitWidth: 344
    // The panel is as high as its content, up to the free height of the screen.
    implicitHeight: Math.min(root.maximumHeight, rulesLoader.item ? rulesLoader.item.implicitHeight : inboxView.implicitHeight + Design.Metrics.space8 + Design.Metrics.pad)
    property real maximumHeight: Math.max(180, Screen.height - Appearance.barOffset - Appearance.barHeight - 40)
    readonly property int popoutTopInset: Appearance.bottom ? 24 : Appearance.barOffset + Appearance.barHeight + 16
    focus: true
    Component.onCompleted: {
        sync();
        forceActiveFocus();
    }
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
    }
    onRulesModelChanged: {
        if (!rulesModel)
            showingRules = false;
    }
    onUnreadOnlyChanged: sync()
    onByAppChanged: sync()
    onExpandedGroupsChanged: sync()
    onBackendChanged: sync()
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
        const next = backend.presentation(unreadOnly, byApp, expandedGroups);
        let stack = [];
        for (let i = 0; i < next.length; ++i) {
            // The cards of an open stack are closer together than two stacks.
            const payload = next[i].payload;
            if (payload.groupIds)
                stack = expandedGroups.includes(payload.groupKey) ? payload.groupIds : [];
            const joined = !payload.groupIds && next[i].kind !== "section" && stack.includes(payload.id);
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
    }
    Connections {
        target: root.backend
        function onEntriesChanged() {
            root.sync();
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
        accented: true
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
        ListView {
            id: inbox
            objectName: "notificationHistory"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: rows.count > 0
            implicitHeight: contentHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: rows
            cacheBuffer: 1200
            ScrollBar.vertical: ScrollBar {
                width: 4
                policy: inbox.contentHeight > inbox.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            delegate: Item {
                id: row
                required property int index
                required property string kind
                required property var payload
                required property bool joined
                readonly property real gapAbove: index === 0 ? 0 : joined ? Design.Metrics.space6 : Design.Metrics.gap
                objectName: "notificationRow"
                width: inbox.width
                height: gapAbove + content.height
                Loader {
                    id: content
                    y: row.gapAbove
                    width: row.width
                    sourceComponent: row.kind === "section" ? sectionComponent : cardComponent
                }
                Component {
                    id: cardComponent
                    NotificationCard {
                        notification: row.payload
                        backend: root.backend
                        previews: root.previews
                        tone: root._toneOf(row.payload, root._rulesRevision)
                        width: row.width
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
                Component {
                    id: sectionComponent
                    NotificationLabel {
                        width: row.width
                        leftPadding: Design.Metrics.space4
                        text: row.payload.label
                        font.pixelSize: Math.round(Design.Metrics.textCaption * Appearance.textScale)
                    }
                }
            }
        }
        // Another program shows the notifications: the user must know.
        Design.InlineMessage {
            objectName: "notificationElsewhere"
            visible: root.backend !== null && !root.available
            Layout.fillWidth: true
            text: qsTr("Another program shows the notifications.")
        }
        Item {
            objectName: "notificationEmpty"
            visible: rows.count === 0 && (root.available || root.backend === null)
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: Design.Metrics.rowHeight
            Accessible.role: Accessible.StaticText
            Accessible.name: root.unreadOnly && root.total > 0 ? qsTr("No unread notifications") : qsTr("No notifications")
            Design.Icon {
                anchors.centerIn: parent
                name: quiet.checked ? "bellOff" : "bell"
                size: Design.Metrics.iconLarge
                color: Design.Theme.muted
                opacity: 0.5
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Design.Metrics.space4
            Design.IconButton {
                id: quiet
                objectName: "notificationDnd"
                checkable: true
                checked: root.backend ? root.backend.doNotDisturb : false
                enabled: root.available
                iconName: checked ? "bellOff" : "bell"
                color: checked ? Design.Theme.accent : hovered ? Design.Theme.text : Design.Theme.muted
                text: qsTr("Do not disturb")
                Accessible.role: Accessible.CheckBox
                Accessible.checkable: true
                Accessible.checked: checked
                onToggled: if (root.backend)
                    root.backend.doNotDisturb = checked
                PlainToolTip {
                    objectName: "notificationButtonTip"
                    shown: quiet.hovered
                    text: quiet.text
                }
            }
            Design.IconButton {
                id: rulesButton
                objectName: "notificationRulesButton"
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
            Design.IconButton {
                id: unreadFilter
                objectName: "notificationUnreadFilter"
                visible: root.total > 0
                checkable: true
                checked: root.unreadOnly
                iconName: "filter"
                color: checked ? Design.Theme.accent : hovered ? Design.Theme.text : Design.Theme.muted
                text: qsTr("Unread only")
                Accessible.role: Accessible.CheckBox
                Accessible.checkable: true
                Accessible.checked: checked
                onToggled: root.unreadOnly = checked
                PlainToolTip {
                    objectName: "notificationButtonTip"
                    shown: unreadFilter.hovered
                    text: unreadFilter.text
                }
            }
            Design.IconButton {
                id: markAllRead
                objectName: "notificationMarkAllRead"
                visible: root.unread > 0
                iconName: "check"
                text: qsTr("Mark all as read")
                onClicked: root.backend.markAllRead()
                PlainToolTip {
                    objectName: "notificationButtonTip"
                    shown: markAllRead.hovered
                    text: markAllRead.text
                }
            }
            Item {
                Layout.fillWidth: true
            }
            Design.PushButton {
                objectName: "notificationUndo"
                visible: root.backend ? root.backend.canUndo : false
                flat: true
                text: qsTr("Undo")
                font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                Accessible.name: qsTr("Undo clear")
                onClicked: root.backend.undoClear()
            }
            Design.PushButton {
                objectName: "notificationClearAll"
                visible: root.total > 0
                flat: true
                text: qsTr("Clear")
                font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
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
