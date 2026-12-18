// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import Phosphor.Design as Design

// Per-app notification rules editor. Opens as a sub-view inside
// NotificationCenter, or embeds in a settings page with `canGoBack: false`.
// Controls popup suppression (silent history-only delivery) and popup duration,
// matching the `ToastHost.rules.evaluate(toast)` contract.
FocusScope {
    id: root

    property var rulesModel: null
    property var backend: null
    property bool canGoBack: true
    // "list" shows the rules list and inline editor. "add" opens the app picker.
    property string mode: "list"
    // Canonical appId of the card with an open inline editor. Empty closes all cards.
    property string editing: ""
    property bool showSearch: false
    property alias filterQuery: filterField.text
    property alias addQuery: addField.text

    // Local fallback lists when used without a C++ rulesModel or backend.
    property var rules: []
    property var recentApps: []

    signal back
    signal ruleChanged(string appId, bool suppress, int timeout)
    signal ruleRemoved(string appId)
    signal ruleAdded(string appId)

    property int _modelRev: 0
    property int _historyRev: 0
    property list<string> _visibleKeys: []

    readonly property real _pad: Design.Metrics.pad
    readonly property real _topPad: Design.Metrics.space8
    readonly property real _inner: Math.max(0, width - 2 * _pad)

    readonly property var _activeRules: {
        void _modelRev;
        if (rulesModel && rulesModel.rules !== undefined)
            return rulesModel.rules;
        return rules || [];
    }

    readonly property var _sourceRecent: {
        void _modelRev;
        void _historyRev;
        const combined = [];
        const seen = Object.create(null);
        if (rulesModel && backend && typeof rulesModel.recentAppsFromModel === "function") {
            const fromHistory = rulesModel.recentAppsFromModel(backend);
            if (fromHistory && fromHistory.length > 0) {
                for (let i = 0; i < fromHistory.length; ++i) {
                    const entry = fromHistory[i];
                    if (!entry || typeof entry !== "object")
                        continue;
                    const key = _normKey(entry.appId || entry.app || "");
                    if (key !== "" && !seen[key]) {
                        seen[key] = true;
                        combined.push(entry);
                    }
                }
            }
        }
        const manual = recentApps || [];
        for (let i = 0; i < manual.length; ++i) {
            const entry = manual[i];
            if (!entry || typeof entry !== "object")
                continue;
            const key = _normKey(entry.appId || entry.app || "");
            if (key !== "" && !seen[key]) {
                seen[key] = true;
                combined.push(entry);
            }
        }
        return combined;
    }

    readonly property var _filteredRules: {
        const list = (_activeRules || []).filter(item => item && typeof item === "object");
        const term = filterQuery.trim().toLowerCase();
        if (term === "")
            return list;
        return list.filter(item => {
            const name = String(item.app || item.appName || "").toLowerCase();
            const id = String(item.appId || "").toLowerCase();
            return name.includes(term) || id.includes(term);
        });
    }

    readonly property var _availableRecent: {
        const list = (_activeRules || []).filter(item => item && typeof item === "object");
        const term = addQuery.trim().toLowerCase();
        return _sourceRecent.filter(candidate => {
            if (!candidate || typeof candidate !== "object")
                return false;
            const candId = _normKey(candidate.appId || candidate.app || "");
            const candApp = _normKey(candidate.app || candidate.appName || "");
            const exists = list.some(rule => {
                const rId = _normKey(rule.appId || rule.app || "");
                const rApp = _normKey(rule.app || rule.appName || "");
                return (candId !== "" && (rId === candId || rApp === candId)) || (candApp !== "" && (rId === candApp || rApp === candApp));
            });
            if (exists)
                return false;
            if (term === "")
                return true;
            const label = String(candidate.app || candidate.appName || "").toLowerCase();
            const id = String(candidate.appId || "").toLowerCase();
            return label.includes(term) || id.includes(term);
        });
    }

    readonly property bool _canAddCustom: {
        const trimmed = addQuery.trim();
        if (trimmed === "")
            return false;
        const key = _normKey(trimmed);
        if ((_activeRules || []).some(rule => rule && typeof rule === "object" && (_normKey(rule.appId || "") === key || _normKey(rule.app || rule.appName || "") === key)))
            return false;
        if (_availableRecent.some(item => item && typeof item === "object" && (_normKey(item.appId || "") === key || _normKey(item.app || item.appName || "") === key)))
            return false;
        return true;
    }

    function _normKey(raw: string): string {
        let key = String(raw || "").trim().toLowerCase();
        if (key.endsWith(".desktop") && key.length > 8)
            key = key.slice(0, -8);
        return key;
    }

    function _ruleKey(rule: var): string {
        if (!rule || typeof rule !== "object")
            return "";
        return String(rule.appId || rule.app || rule.appName || "");
    }

    function _ruleByKey(appId: string): var {
        const list = _activeRules || [];
        const target = _normKey(appId);
        if (target === "")
            return null;
        for (let i = 0; i < list.length; ++i) {
            const item = list[i];
            if (item && typeof item === "object" && _normKey(_ruleKey(item)) === target)
                return item;
        }
        return null;
    }

    function _syncVisibleKeys(): void {
        const list = _filteredRules;
        const next = [];
        for (let i = 0; i < list.length; ++i)
            next.push(_ruleKey(list[i]));
        if (next.length === _visibleKeys.length) {
            let same = true;
            for (let i = 0; i < next.length; ++i) {
                if (next[i] !== _visibleKeys[i]) {
                    same = false;
                    break;
                }
            }
            if (same)
                return;
        }
        _visibleKeys = next;
    }

    on_FilteredRulesChanged: _syncVisibleKeys()
    on_ActiveRulesChanged: {
        if ((_activeRules || []).length === 0 && filterQuery !== "")
            filterQuery = "";
        if (editing !== "" && _ruleByKey(editing) === null)
            editing = "";
    }
    onModeChanged: {
        if (mode !== "add") {
            addQuery = "";
            root.forceActiveFocus();
        }
    }
    Component.onCompleted: _syncVisibleKeys()

    function _toneColor(name: string): color {
        const c = Design.Theme[name];
        return c !== undefined ? c : Design.Theme.accent;
    }

    function _summary(rule: var): string {
        if (!rule || typeof rule !== "object")
            return "";
        if (rule.suppress)
            return qsTr("Silent · History only");
        if (rule.timeout === 0)
            return qsTr("Popup · Stay on screen");
        if (rule.timeout > 0)
            return qsTr("Popup · %1 s").arg(Math.round(rule.timeout / 1000));
        return qsTr("Default");
    }

    function _setRule(appId: string, suppress: bool, timeout: int): void {
        if (rulesModel && typeof rulesModel.updateRule === "function") {
            if (!rulesModel.updateRule(appId, suppress, timeout))
                return;
            root.ruleChanged(appId, suppress, timeout);
            return;
        }
        const key = _normKey(appId);
        const list = rules || [];
        const next = [];
        for (let i = 0; i < list.length; ++i) {
            const item = list[i];
            if (!item || typeof item !== "object")
                continue;
            if (_normKey(_ruleKey(item)) === key) {
                next.push({
                    "app": item.app || item.appName || appId,
                    "appName": item.appName || item.app || appId,
                    "appId": item.appId || appId,
                    "icon": item.icon || "bell",
                    "tone": item.tone || "blue",
                    "suppress": suppress,
                    "timeout": timeout
                });
            } else {
                next.push(item);
            }
        }
        rules = next;
        root.ruleChanged(appId, suppress, timeout);
    }

    function _removeRule(appId: string): void {
        const wasEditing = editing !== "" && _normKey(editing) === _normKey(appId);
        if (rulesModel && typeof rulesModel.removeRule === "function") {
            if (!rulesModel.removeRule(appId))
                return;
        } else {
            const key = _normKey(appId);
            rules = (rules || []).filter(item => item && typeof item === "object" && _normKey(_ruleKey(item)) !== key);
        }
        if (wasEditing) {
            if (editing !== "")
                editing = "";
            root.forceActiveFocus();
        }
        root.ruleRemoved(appId);
    }

    function _addRule(candidate: var): void {
        if (!candidate || typeof candidate !== "object")
            return;
        const appId = String(candidate.appId || candidate.app || candidate.appName || "").trim();
        if (appId === "")
            return;
        const appName = String(candidate.app || candidate.appName || appId).trim();
        const icon = String(candidate.icon || "");
        const tone = String(candidate.tone || "");
        if (rulesModel && typeof rulesModel.addRule === "function") {
            if (!rulesModel.addRule(appId, appName, false, -1, icon, tone))
                return;
            filterQuery = "";
            editing = appId;
            addQuery = "";
            mode = "list";
            root.ruleAdded(appId);
            return;
        }
        const key = _normKey(appId);
        const list = (rules || []).filter(item => item && typeof item === "object");
        if (list.some(item => _normKey(_ruleKey(item)) === key))
            return;
        const entry = {
            "app": appName,
            "appName": appName,
            "appId": appId,
            "icon": icon || "bell",
            "tone": tone || "blue",
            "suppress": false,
            "timeout": -1
        };
        rules = [entry].concat(list);
        filterQuery = "";
        editing = appId;
        addQuery = "";
        mode = "list";
        root.ruleAdded(appId);
    }

    function _addCustom(rawName: string): void {
        const trimmed = rawName.trim();
        if (trimmed === "")
            return;
        _addRule({
            "app": trimmed,
            "appId": trimmed,
            "icon": "",
            "tone": ""
        });
    }

    implicitWidth: 344
    implicitHeight: contentColumn.implicitHeight + _topPad + _pad

    Keys.onEscapePressed: event => {
        if (root.mode === "add") {
            root.mode = "list";
            event.accepted = true;
            return;
        }
        if (root.editing !== "") {
            root.editing = "";
            root.forceActiveFocus();
            event.accepted = true;
            return;
        }
        if (root.canGoBack) {
            root.back();
            event.accepted = true;
        }
    }

    Connections {
        target: root.rulesModel
        ignoreUnknownSignals: true

        function onRulesChanged(): void {
            root._modelRev += 1;
        }
    }

    Connections {
        target: root.backend
        ignoreUnknownSignals: true

        function onEntriesChanged(): void {
            root._historyRev += 1;
        }
        function onCountChanged(): void {
            root._historyRev += 1;
        }
    }

    Flickable {
        id: scroller

        anchors.fill: parent
        contentWidth: width
        contentHeight: contentColumn.implicitHeight + root._topPad + root._pad
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height

        ScrollBar.vertical: ScrollBar {
            policy: scroller.contentHeight > scroller.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }

        Column {
            id: contentColumn

            x: root._pad
            y: root._topPad
            width: root._inner
            spacing: Design.Metrics.gap

            // ─── Rules List View ─────────────────────────────────────────
            Column {
                id: listView

                objectName: "rulesListView"
                width: parent.width
                spacing: Design.Metrics.gap
                visible: root.mode === "list"

                Design.PanelHeader {
                    id: listHeader

                    objectName: "rulesPanelHeader"
                    width: parent.width
                    canGoBack: root.canGoBack
                    text: qsTr("Notification rules")
                    onBack: root.back()

                    Design.IconButton {
                        objectName: "addRuleButton"
                        visible: root._activeRules.length > 0
                        iconName: "plus"
                        text: qsTr("Add rule")
                        onClicked: {
                            root.editing = "";
                            root.addQuery = "";
                            root.mode = "add";
                        }
                    }
                }

                Design.SearchField {
                    id: filterField

                    objectName: "rulesFilterField"
                    width: parent.width
                    visible: root._activeRules.length > 0 && (root.showSearch || root._activeRules.length > 5 || text !== "")
                    placeholderText: qsTr("Filter apps")
                }

                Repeater {
                    id: rulesRepeater

                    objectName: "rulesRepeater"
                    model: root._visibleKeys

                    Rectangle {
                        id: card

                        required property string modelData
                        readonly property string ruleKey: modelData
                        readonly property var ruleData: root._ruleByKey(ruleKey)
                        readonly property bool suppressed: ruleData ? ruleData.suppress === true : false
                        readonly property int timeoutMs: ruleData && ruleData.timeout !== undefined ? Number(ruleData.timeout) : -1
                        readonly property string appLabel: ruleData ? String(ruleData.app || ruleData.appName || ruleKey) : ruleKey
                        readonly property string iconName: ruleData ? String(ruleData.icon || "bell") : "bell"
                        readonly property bool open: root._normKey(root.editing) === root._normKey(ruleKey) && root.editing !== ""
                        readonly property color toneColor: root._toneColor(ruleData ? String(ruleData.tone || "blue") : "blue")

                        objectName: "ruleCard"
                        width: listView.width
                        implicitHeight: cardColumn.implicitHeight + 2 * Design.Metrics.space10
                        radius: Design.Metrics.radiusCard
                        color: Design.Theme.card
                        border.width: open ? Design.Metrics.lineWidth : 0
                        border.color: Design.Theme.line

                        Column {
                            id: cardColumn

                            x: Design.Metrics.pad
                            y: Design.Metrics.space10
                            width: parent.width - 2 * Design.Metrics.pad
                            spacing: Design.Metrics.space10

                            Item {
                                id: cardHeader

                                width: parent.width
                                height: Math.max(Design.Metrics.listRowHeight - Design.Metrics.space8, textColumn.implicitHeight)

                                T.AbstractButton {
                                    id: rowButton

                                    objectName: "ruleRowButton"
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: root.editing = card.open ? "" : card.ruleKey

                                    Accessible.role: Accessible.Button
                                    Accessible.name: card.appLabel
                                    Accessible.description: card.open ? qsTr("Open") : qsTr("Closed")

                                    contentItem: Item {
                                        Rectangle {
                                            id: badge

                                            anchors.verticalCenter: parent.verticalCenter
                                            width: Design.Metrics.space32
                                            height: Design.Metrics.space32
                                            radius: Design.Metrics.radiusControl
                                            color: card.suppressed ? Design.Theme.track : Design.Theme.tint(card.toneColor, 0.18)

                                            Behavior on color {
                                                Design.Tint {}
                                            }

                                            Design.Icon {
                                                anchors.centerIn: parent
                                                name: Design.Icons.has(card.iconName) ? card.iconName : "bell"
                                                size: Design.Metrics.iconSize
                                                color: card.suppressed ? Design.Theme.muted : card.toneColor
                                            }
                                        }

                                        Column {
                                            id: textColumn

                                            anchors.left: badge.right
                                            anchors.leftMargin: Design.Metrics.space10
                                            anchors.right: parent.right
                                            anchors.rightMargin: popupSwitch.width + chevron.width + 2 * Design.Metrics.space8
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: Design.Metrics.space2

                                            Text {
                                                width: parent.width
                                                text: card.appLabel
                                                textFormat: Text.PlainText
                                                elide: Text.ElideRight
                                                color: Design.Theme.text
                                                font.family: Design.Metrics.fontUi
                                                font.pixelSize: Design.Metrics.textBody
                                                font.weight: Design.Metrics.weightStrong
                                            }

                                            Text {
                                                objectName: "ruleSummaryText"
                                                width: parent.width
                                                text: card.ruleData ? root._summary(card.ruleData) : ""
                                                textFormat: Text.PlainText
                                                elide: Text.ElideRight
                                                color: Design.Theme.muted
                                                font.family: Design.Metrics.fontUi
                                                font.pixelSize: Design.Metrics.textLabel
                                                font.weight: Design.Metrics.weightBody
                                            }
                                        }

                                        Design.Icon {
                                            id: chevron

                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            name: "chevronRight"
                                            size: Design.Metrics.iconSmall
                                            color: rowButton.hovered ? Design.Theme.text : Design.Theme.muted
                                            rotation: card.open ? 90 : 0

                                            Behavior on rotation {
                                                Design.SnapSpring {}
                                            }
                                        }
                                    }

                                    background: Rectangle {
                                        anchors.fill: parent
                                        anchors.margins: -Design.Metrics.space4
                                        radius: Design.Metrics.radiusControl
                                        color: rowButton.hovered ? Design.Theme.hover : "transparent"

                                        Behavior on color {
                                            Design.Tint {}
                                        }

                                        Design.FocusRing {
                                            target: rowButton
                                            around: parent.radius
                                        }
                                    }
                                }

                                T.Switch {
                                    id: popupSwitch

                                    objectName: "rulePopupSwitch"
                                    anchors.right: parent.right
                                    anchors.rightMargin: Design.Metrics.iconSmall + Design.Metrics.space8
                                    anchors.verticalCenter: parent.verticalCenter
                                    implicitWidth: 44
                                    implicitHeight: 26
                                    padding: 0
                                    hoverEnabled: true
                                    onToggled: root._setRule(card.ruleKey, !checked, card.timeoutMs)

                                    Accessible.name: qsTr("%1 popups").arg(card.appLabel)

                                    Binding {
                                        target: popupSwitch
                                        property: "checked"
                                        value: !card.suppressed
                                        restoreMode: Binding.RestoreNone
                                    }

                                    indicator: Rectangle {
                                        implicitWidth: 44
                                        implicitHeight: 26
                                        radius: 13
                                        opacity: popupSwitch.enabled ? 1 : Design.Theme.disabled
                                        color: popupSwitch.checked ? Design.Theme.accent : Design.Theme.track

                                        Behavior on color {
                                            Design.Tint {}
                                        }

                                        Rectangle {
                                            x: 3 + (popupSwitch.checked ? 18 - (popupSwitch.down ? 7 : 0) : 0)
                                            y: 3
                                            width: popupSwitch.down ? 27 : 20
                                            height: 20
                                            radius: 10
                                            color: popupSwitch.checked ? Design.Theme.ink : Design.Theme.muted

                                            Behavior on x {
                                                Design.SnapSpring {}
                                            }
                                            Behavior on width {
                                                Design.SnapSpring {}
                                            }
                                            Behavior on color {
                                                Design.Tint {}
                                            }
                                        }

                                        Design.FocusRing {
                                            target: popupSwitch
                                            around: 13
                                        }
                                    }
                                }
                            }

                            Loader {
                                id: editorLoader

                                objectName: "ruleEditorLoader"
                                width: parent.width
                                active: card.open
                                visible: active

                                sourceComponent: Column {
                                    width: cardColumn.width
                                    spacing: Design.Metrics.space10

                                    Rectangle {
                                        width: parent.width
                                        height: Design.Metrics.lineWidth
                                        color: Design.Theme.line
                                    }

                                    Column {
                                        width: parent.width
                                        spacing: Design.Metrics.space6

                                        Text {
                                            width: parent.width
                                            text: qsTr("Delivery")
                                            textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                            color: Design.Theme.muted
                                            font.family: Design.Metrics.fontUi
                                            font.pixelSize: Design.Metrics.textLabel
                                            font.weight: Design.Metrics.weightBody
                                        }

                                        Design.Segmented {
                                            id: deliverySegmented

                                            objectName: "ruleDeliverySegmented"
                                            label: qsTr("Delivery")
                                            options: [
                                                {
                                                    "value": false,
                                                    "text": qsTr("Show popup")
                                                },
                                                {
                                                    "value": true,
                                                    "text": qsTr("Silent (history only)")
                                                }
                                            ]
                                            onPicked: value => root._setRule(card.ruleKey, value === true, card.timeoutMs)

                                            Binding {
                                                target: deliverySegmented
                                                property: "value"
                                                value: card.suppressed
                                                restoreMode: Binding.RestoreNone
                                            }
                                        }
                                    }

                                    Column {
                                        objectName: "ruleDurationSection"
                                        width: parent.width
                                        spacing: Design.Metrics.space6
                                        enabled: !card.suppressed
                                        opacity: enabled ? 1 : Design.Theme.disabled

                                        Behavior on opacity {
                                            Design.Fade {}
                                        }

                                        Text {
                                            width: parent.width
                                            text: qsTr("Duration")
                                            textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                            color: Design.Theme.muted
                                            font.family: Design.Metrics.fontUi
                                            font.pixelSize: Design.Metrics.textLabel
                                            font.weight: Design.Metrics.weightBody
                                        }

                                        Design.Segmented {
                                            id: durationSegmented

                                            objectName: "ruleDurationSegmented"
                                            enabled: !card.suppressed
                                            label: qsTr("Duration")
                                            options: [
                                                {
                                                    "value": -1,
                                                    "text": qsTr("Default")
                                                },
                                                {
                                                    "value": 3000,
                                                    "text": qsTr("3 s")
                                                },
                                                {
                                                    "value": 5000,
                                                    "text": qsTr("5 s")
                                                },
                                                {
                                                    "value": 10000,
                                                    "text": qsTr("10 s")
                                                },
                                                {
                                                    "value": 0,
                                                    "text": qsTr("Stay")
                                                }
                                            ]
                                            onPicked: value => root._setRule(card.ruleKey, card.suppressed, Number(value))

                                            Binding {
                                                target: durationSegmented
                                                property: "value"
                                                value: card.timeoutMs
                                                restoreMode: Binding.RestoreNone
                                            }
                                        }
                                    }

                                    Item {
                                        width: parent.width
                                        height: Math.max(removeButton.implicitHeight, doneButton.implicitHeight)

                                        Design.PushButton {
                                            id: removeButton

                                            objectName: "removeRuleButton"
                                            anchors.left: parent.left
                                            anchors.verticalCenter: parent.verticalCenter
                                            flat: true
                                            text: qsTr("Remove rule")
                                            onClicked: root._removeRule(card.ruleKey)
                                        }

                                        Design.PushButton {
                                            id: doneButton

                                            objectName: "doneRuleButton"
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            highlighted: true
                                            text: qsTr("Done")
                                            onClicked: {
                                                root.editing = "";
                                                root.forceActiveFocus();
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Empty list: a calm bell icon and the one action that adds a rule.
                Column {
                    objectName: "rulesEmptyState"
                    width: parent.width
                    topPadding: Design.Metrics.space16
                    bottomPadding: Design.Metrics.space16
                    spacing: Design.Metrics.space12
                    visible: root._activeRules.length === 0

                    Design.Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: "bell"
                        size: Design.Metrics.iconLarge
                        color: Design.Theme.muted
                        opacity: 0.5
                    }

                    Design.PushButton {
                        objectName: "emptyAddRuleButton"
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Add rule")
                        onClicked: {
                            root.addQuery = "";
                            root.mode = "add";
                        }
                    }
                }

                // Filter found no matching rules.
                Item {
                    objectName: "rulesFilterEmptyState"
                    width: parent.width
                    height: Design.Metrics.rowHeight + Design.Metrics.space16
                    visible: root._activeRules.length > 0 && root._filteredRules.length === 0

                    Design.Icon {
                        anchors.centerIn: parent
                        name: "search"
                        size: Design.Metrics.iconLarge
                        color: Design.Theme.muted
                        opacity: 0.5
                    }
                }
            }

            // ─── Add Rule View ───────────────────────────────────────────
            Column {
                id: addView

                objectName: "rulesAddView"
                width: parent.width
                spacing: Design.Metrics.gap
                visible: root.mode === "add"

                Design.PanelHeader {
                    width: parent.width
                    canGoBack: true
                    text: qsTr("Add rule")
                    onBack: root.mode = "list"
                }

                Design.SearchField {
                    id: addField

                    objectName: "addRuleSearchField"
                    width: parent.width
                    placeholderText: qsTr("App name or desktop ID")
                    onAccepted: {
                        if (root._canAddCustom)
                            root._addCustom(text);
                        else if (root._availableRecent.length > 0)
                            root._addRule(root._availableRecent[0]);
                    }
                }

                // One-click card for a typed app name or desktop ID.
                Rectangle {
                    objectName: "customRuleCard"
                    width: parent.width
                    implicitHeight: customRow.implicitHeight + 2 * Design.Metrics.space10
                    radius: Design.Metrics.radiusCard
                    color: Design.Theme.card
                    visible: root._canAddCustom

                    Item {
                        id: customRow

                        x: Design.Metrics.pad
                        y: Design.Metrics.space10
                        width: parent.width - 2 * Design.Metrics.pad
                        implicitHeight: Math.max(Design.Metrics.space32, customAddButton.implicitHeight)

                        Rectangle {
                            id: customBadge

                            anchors.verticalCenter: parent.verticalCenter
                            width: Design.Metrics.space32
                            height: Design.Metrics.space32
                            radius: Design.Metrics.radiusControl
                            color: Design.Theme.tint(Design.Theme.accent, 0.18)

                            Design.Icon {
                                anchors.centerIn: parent
                                name: "bell"
                                size: Design.Metrics.iconSize
                                color: Design.Theme.accent
                            }
                        }

                        Text {
                            anchors.left: customBadge.right
                            anchors.leftMargin: Design.Metrics.space10
                            anchors.right: customAddButton.left
                            anchors.rightMargin: Design.Metrics.space8
                            anchors.verticalCenter: parent.verticalCenter
                            text: root.addQuery.trim()
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: Design.Theme.text
                            font.family: Design.Metrics.fontUi
                            font.pixelSize: Design.Metrics.textBody
                            font.weight: Design.Metrics.weightStrong
                        }

                        Design.PushButton {
                            id: customAddButton

                            objectName: "addCustomRuleButton"
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            highlighted: true
                            text: qsTr("Add")
                            onClicked: root._addCustom(root.addQuery)
                        }
                    }
                }

                Text {
                    x: Design.Metrics.padRow
                    width: Math.max(0, parent.width - 2 * Design.Metrics.padRow)
                    visible: root._availableRecent.length > 0
                    text: qsTr("Recent apps")
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Design.Theme.muted
                    font.family: Design.Metrics.fontUi
                    font.pixelSize: Design.Metrics.textCaption
                    font.weight: Design.Metrics.weightBody
                }

                Column {
                    width: parent.width
                    spacing: Design.Metrics.space2
                    visible: root._availableRecent.length > 0

                    Repeater {
                        id: recentRepeater

                        objectName: "recentAppsRepeater"
                        model: root._availableRecent

                        T.AbstractButton {
                            id: candidateRow

                            required property var modelData
                            readonly property string appLabel: modelData ? String(modelData.app || modelData.appName || modelData.appId || "") : ""
                            readonly property string iconName: modelData ? String(modelData.icon || "bell") : "bell"
                            readonly property color toneColor: root._toneColor(modelData ? String(modelData.tone || "blue") : "blue")

                            objectName: "recentAppRow"
                            width: addView.width
                            implicitHeight: Design.Metrics.listRowHeight
                            hoverEnabled: true
                            onClicked: if (modelData)
                                root._addRule(modelData)

                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Add %1").arg(candidateRow.appLabel)

                            contentItem: Item {
                                Rectangle {
                                    id: candidateBadge

                                    x: Design.Metrics.padRow
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Design.Metrics.targetMin
                                    height: Design.Metrics.targetMin
                                    radius: Design.Metrics.radiusInner
                                    color: Design.Theme.tint(candidateRow.toneColor, 0.18)

                                    Design.Icon {
                                        anchors.centerIn: parent
                                        name: Design.Icons.has(candidateRow.iconName) ? candidateRow.iconName : "bell"
                                        size: Design.Metrics.iconSmall
                                        color: candidateRow.toneColor
                                    }
                                }

                                Text {
                                    anchors.left: candidateBadge.right
                                    anchors.leftMargin: Design.Metrics.space10
                                    anchors.right: addGlyph.left
                                    anchors.rightMargin: Design.Metrics.space8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: candidateRow.appLabel
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: Design.Theme.text
                                    font.family: Design.Metrics.fontUi
                                    font.pixelSize: Design.Metrics.textRow
                                    font.weight: Design.Metrics.weightBody
                                }

                                Design.Icon {
                                    id: addGlyph

                                    anchors.right: parent.right
                                    anchors.rightMargin: Design.Metrics.padRow
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "plus"
                                    size: Design.Metrics.iconSmall
                                    color: candidateRow.hovered ? Design.Theme.text : Design.Theme.muted
                                }
                            }

                            background: Rectangle {
                                radius: Design.Metrics.radiusControl
                                color: candidateRow.hovered ? Design.Theme.hover : "transparent"

                                Behavior on color {
                                    Design.Tint {}
                                }

                                Design.FocusRing {
                                    target: candidateRow
                                    around: parent.radius
                                }
                            }
                        }
                    }
                }

                Item {
                    objectName: "addEmptyState"
                    width: parent.width
                    height: Design.Metrics.rowHeight + Design.Metrics.space16
                    visible: root._availableRecent.length === 0 && !root._canAddCustom

                    Design.Icon {
                        anchors.centerIn: parent
                        name: "check"
                        size: Design.Metrics.iconLarge
                        color: Design.Theme.muted
                        opacity: 0.5
                    }
                }
            }
        }
    }
}
