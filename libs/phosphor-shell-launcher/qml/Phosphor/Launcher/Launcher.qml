// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

FocusScope {
    id: root
    required property var results
    property var map: null
    property var catalog: null
    property QtObject emojiProvider: results && results.emojiProvider ? results.emojiProvider : null
    // The shell shows files on a desktop. Without it, the menu of an app has no entry for the desktop.
    property bool hasDesktop: false
    // The apps that are on the desktop, as the ids of the results.
    property list<string> desktopApps: []
    property Component decoration: null
    property bool inDrawer: false
    property bool wide: false
    property string initialFilter: ""
    property string initialQuery: ""
    property string initialCategory: "recent"
    property int openRevision: 0
    property int emojiCopyCloseDelay: 450
    property bool _initialized: false
    Component.onCompleted: _initialized = true
    onOpenRevisionChanged: if (_initialized)
        Qt.callLater(reset)
    onVisibleChanged: if (!visible) {
        emojiCloseTimer.stop();
        appMenu.leave();
    }
    readonly property bool colonQuery: field.text.trim().startsWith(":")
    readonly property bool emojiMode: emojiProvider !== null && (results.providerFilter === "emoji" || colonQuery)
    readonly property bool stageHome: wide && catalog !== null && !emojiMode && field.text.length === 0 && results.providerFilter === ""
    readonly property real panelPadding: Design.Metrics.pad
    // A search or a filter that finds nothing.
    readonly property bool noMatch: list.count === 0 && (field.text.trim().length > 0 || results.providerFilter !== "")
    readonly property int maximumRows: 6
    readonly property real listHeight: list.count > 0 ? Design.Metrics.gap + Math.min(maximumRows, list.count) * Design.Metrics.listRowHeight : noMatch ? Design.Metrics.gap + Design.Metrics.rowHeight : 0
    readonly property int popoutTopInset: 145
    readonly property alias queryText: field.text
    property int selectedApp: -1
    readonly property var workspaceWindows: map ? map.windows : []
    signal activated
    signal dismissed
    signal addToDesktopRequested(appId: string)
    signal removeFromDesktopRequested(appId: string)
    signal emojiCopied(string glyph, string name)
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    implicitWidth: Math.min(wide ? 1100 : 430, Screen.width - 44)
    implicitHeight: Math.min(Screen.height - 80, emojiMode ? (wide ? 480 : 490) : (wide ? 420 : head.implicitHeight + 2 * panelPadding + listHeight))
    Binding {
        target: root.results
        property: "active"
        value: root.visible
        restoreMode: Binding.RestoreNone
    }
    Timer {
        id: emojiCloseTimer
        repeat: false
        interval: Math.max(0, root.emojiCopyCloseDelay)
        onTriggered: root.activated()
    }
    function reset(): void {
        emojiCloseTimer.stop();
        appMenu.close();
        fieldMenu.close();
        field.text = initialQuery;
        results.query = initialQuery;
        results.providerFilter = initialFilter;
        list.currentIndex = 0;
        recent.currentIndex = 0;
        selectedApp = -1;
        emojiGrid.selectCategory(initialCategory.length > 0 ? initialCategory : "recent");
        field.forceActiveFocus();
    }
    function activateCurrent(alternate: bool): void {
        if (emojiMode) {
            emojiGrid.activateCurrent(alternate);
            return;
        }
        if (stageHome) {
            if (selectedApp >= 0) {
                const app = catalog.pinnedApplications[selectedApp];
                if (app && catalog.launchPinned(app.id))
                    root.activated();
            } else if (recent.currentIndex >= 0 && recent.currentIndex < workspaceWindows.length) {
                map.activateNavigationWindow(workspaceWindows[recent.currentIndex].windowId);
                root.activated();
            }
            return;
        }
        if (list.currentIndex < 0 || list.currentIndex >= list.count)
            return;
        const row = list.currentIndex;
        const repeatable = alternate && results.alternateIsRepeatable(row);
        if (results.activate(row, alternate) && !repeatable)
            root.activated();
    }
    function moveSelection(delta: int): void {
        if (emojiMode) {
            emojiCloseTimer.stop();
            emojiGrid.moveVertical(delta);
            return;
        }
        if (stageHome) {
            selectedApp = -1;
            recent.currentIndex = Math.max(0, Math.min(recent.count - 1, recent.currentIndex + delta));
        } else
            list.currentIndex = Math.max(0, Math.min(list.count - 1, list.currentIndex + delta));
    }
    function filter(id: string): void {
        emojiCloseTimer.stop();
        if (id !== "emoji" && colonQuery) {
            const stripped = field.text.trim().replace(/^:+/, "").trim();
            field.text = stripped;
        }
        results.providerFilter = id;
        list.currentIndex = 0;
        selectedApp = -1;
        if (id === "emoji") {
            emojiGrid.currentIndex = 0;
            emojiGrid.copied = false;
        }
        field.forceActiveFocus();
    }
    function cycleFilter(delta: int): void {
        emojiCloseTimer.stop();
        if (!catalog) {
            results.cycleProviderFilter(delta);
            if (results.providerFilter !== "emoji" && colonQuery)
                field.text = field.text.trim().replace(/^:+/, "").trim();
            return;
        }
        const filters = emojiProvider !== null ? ["", "apps", "windows", "emoji"] : ["", "apps", "windows"];
        const current = emojiMode ? "emoji" : results.providerFilter;
        filter(filters[(filters.indexOf(current) + delta + filters.length) % filters.length]);
    }
    ShellSurface {
        id: ground
        property bool shaderAnchor: true
        visible: !root.inDrawer
        anchors.fill: parent
    }
    DecorationSlot {
        anchors.fill: parent
        visible: !root.inDrawer
        component: root.decoration
        contentItem: ground
        surfacePath: "shell.phosphor.popout"
        focused: root.activeFocus
        layeredStages: true
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.panelPadding
        spacing: Design.Metrics.gap
        ColumnLayout {
            id: head
            Layout.fillWidth: true
            spacing: Design.Metrics.gap
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Design.Metrics.fieldHeight
                objectName: "launcherSearch"
                radius: Design.Metrics.radiusControl + 2
                color: searchPointer.hovered ? Design.Theme.track : Design.Theme.field
                Behavior on color {
                    Design.Tint {}
                }
                HoverHandler {
                    id: searchPointer
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Design.Metrics.space12
                    anchors.rightMargin: Design.Metrics.space12
                    spacing: Design.Metrics.iconGap
                    Design.Icon {
                        name: "search"
                        color: Design.Theme.muted
                    }
                    TextInput {
                        id: field
                        objectName: "launcherSearchField"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        verticalAlignment: TextInput.AlignVCenter
                        color: Design.Theme.text
                        selectionColor: Design.Theme.tint(Design.Theme.accent, 0.45)
                        selectedTextColor: Design.Theme.text
                        font.family: Design.Metrics.fontUi
                        font.pixelSize: Design.Metrics.textRow
                        font.weight: Design.Metrics.weightBody
                        focus: true
                        selectByMouse: true
                        clip: true
                        Accessible.name: root.emojiMode ? qsTr("Search emoji") : qsTr("Search apps, windows and actions")
                        T.ContextMenu.onRequested: position => {
                            emojiCloseTimer.stop();
                            fieldMenu.open(position);
                        }
                        Design.FieldMenu {
                            id: fieldMenu
                            editor: field
                        }
                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            visible: !field.text.length
                            text: root.emojiMode ? qsTr("Search emoji") : qsTr("Search")
                            color: Design.Theme.muted
                            font: field.font
                            elide: Text.ElideRight
                        }
                        onTextChanged: {
                            emojiCloseTimer.stop();
                            root.results.query = text;
                            list.currentIndex = 0;
                        }
                        Keys.onPressed: event => {
                            if (root.emojiMode && event.key === Qt.Key_T && (event.modifiers & Qt.AltModifier) !== 0) {
                                emojiCloseTimer.stop();
                                emojiGrid.cycleTone();
                                event.accepted = true;
                            }
                        }
                        Keys.onUpPressed: event => {
                            root.moveSelection(-1);
                            event.accepted = true;
                        }
                        Keys.onDownPressed: event => {
                            root.moveSelection(1);
                            event.accepted = true;
                        }
                        Keys.onLeftPressed: event => {
                            if (root.emojiMode && emojiGrid.totalItems > 0) {
                                emojiCloseTimer.stop();
                                emojiGrid.moveHorizontal(-1);
                                event.accepted = true;
                            } else if (root.stageHome && root.catalog.pinnedApplications.length) {
                                root.selectedApp = root.selectedApp < 0 ? root.catalog.pinnedApplications.length - 1 : Math.max(0, root.selectedApp - 1);
                                event.accepted = true;
                            } else
                                event.accepted = false;
                        }
                        Keys.onRightPressed: event => {
                            if (root.emojiMode && emojiGrid.totalItems > 0) {
                                emojiCloseTimer.stop();
                                emojiGrid.moveHorizontal(1);
                                event.accepted = true;
                            } else if (root.stageHome && root.selectedApp >= 0) {
                                root.selectedApp = root.selectedApp + 1 < root.catalog.pinnedApplications.length ? root.selectedApp + 1 : -1;
                                event.accepted = true;
                            } else
                                event.accepted = false;
                        }
                        Keys.onReturnPressed: event => {
                            root.activateCurrent((event.modifiers & Qt.AltModifier) !== 0);
                            event.accepted = true;
                        }
                        Keys.onEnterPressed: event => {
                            root.activateCurrent((event.modifiers & Qt.AltModifier) !== 0);
                            event.accepted = true;
                        }
                        Keys.onTabPressed: event => {
                            root.cycleFilter(1);
                            event.accepted = true;
                        }
                        Keys.onBacktabPressed: event => {
                            root.cycleFilter(-1);
                            event.accepted = true;
                        }
                        Keys.onEscapePressed: event => {
                            emojiCloseTimer.stop();
                            if (root.emojiMode && field.text.length > 0) {
                                field.text = "";
                                emojiGrid.copied = false;
                            } else {
                                root.dismissed();
                            }
                            event.accepted = true;
                        }
                    }
                    Design.IconButton {
                        objectName: "launcherClear"
                        Layout.rightMargin: -Design.Metrics.space6
                        visible: field.length > 0
                        focusPolicy: Qt.NoFocus
                        iconName: "close"
                        text: qsTr("Clear")
                        onClicked: {
                            field.clear();
                            field.forceActiveFocus();
                        }
                    }
                }
            }
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: Design.Metrics.controlHeight
                Rectangle {
                    anchors.fill: parent
                    radius: Design.Metrics.radiusControl
                    color: Design.Theme.track
                }
                Design.StretchIndicator {
                    anchors.fill: parent
                    inset: Design.Metrics.space2
                    radius: Math.max(0, Design.Metrics.radiusControl - Design.Metrics.space2)
                    target: pills.current
                }
                Row {
                    id: pills
                    objectName: "providerPills"
                    property Item current: null
                    readonly property real pillWidth: width / (filters.count + 1)
                    x: Design.Metrics.space2
                    y: Design.Metrics.space2
                    width: parent.width - 2 * Design.Metrics.space2
                    height: parent.height - 2 * Design.Metrics.space2
                    ProviderLabel {
                        text: qsTr("All")
                        selected: !root.emojiMode && root.results.providerFilter === ""
                        onClicked: root.filter("")
                    }
                    Repeater {
                        id: filters
                        model: {
                            if (!root.catalog)
                                return root.results.providers;
                            const items = [
                                {
                                    id: "apps",
                                    name: qsTr("Apps")
                                },
                                {
                                    id: "windows",
                                    name: qsTr("Windows")
                                }
                            ];
                            if (root.emojiProvider !== null) {
                                items.push({
                                    id: "emoji",
                                    name: qsTr("Emoji")
                                });
                            }
                            return items;
                        }
                        ProviderLabel {
                            required property var modelData
                            text: modelData.name
                            selected: root.emojiMode ? modelData.id === "emoji" : root.results.providerFilter === modelData.id
                            onClicked: root.filter(modelData.id)
                        }
                    }
                }
            }
        }
        LauncherEmojiGrid {
            id: emojiGrid
            objectName: "emojiGrid"
            visible: root.emojiMode
            Layout.fillWidth: true
            Layout.fillHeight: true
            provider: root.emojiProvider
            query: field.text
            onEmojiActivated: (glyph, name, keepOpen) => {
                root.emojiCopied(glyph, name);
                if (!keepOpen && root.emojiCopyCloseDelay > 0)
                    emojiCloseTimer.restart();
            }
        }
        RowLayout {
            id: homeColumns
            visible: root.stageHome
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 24
            spacing: 32
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                Layout.horizontalStretchFactor: 3
                Layout.alignment: Qt.AlignTop
                spacing: 16
                Eyebrow {
                    text: qsTr("PINNED APPLICATIONS")
                }
                Flickable {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 120
                    clip: true
                    contentWidth: width
                    contentHeight: appGrid.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    GridLayout {
                        id: appGrid
                        width: parent.width
                        columns: width < 360 ? 2 : 4
                        columnSpacing: 10
                        rowSpacing: 10
                        KeyedRepeater {
                            id: pinned
                            entries: root.catalog ? root.catalog.pinnedApplications : []
                            fallback: field
                            AbstractButton {
                                id: appTile
                                Keys.forwardTo: Design.HeldKeys
                                required property string key
                                required property int index
                                readonly property var modelData: pinned.entryOf(key)
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                implicitHeight: 100
                                Accessible.name: modelData.name
                                background: Rectangle {
                                    color: Design.Theme.card
                                    radius: Design.Metrics.radiusCard
                                    border.width: 1
                                    border.color: root.selectedApp === appTile.index ? Design.Theme.accent : "transparent"
                                    HoverCover {
                                        radius: parent.radius
                                        shown: appTile.enabled && appTile.hovered && root.selectedApp !== appTile.index
                                    }
                                }
                                contentItem: ColumnLayout {
                                    spacing: 12
                                    Item {
                                        Layout.fillHeight: true
                                    }
                                    LauncherAppIcon {
                                        objectName: "pinnedAppTileIcon"
                                        Layout.alignment: Qt.AlignHCenter
                                        implicitWidth: 26
                                        implicitHeight: 26
                                        iconName: appTile.modelData.iconName || ""
                                        isWindow: false
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 8
                                        Layout.rightMargin: 8
                                        horizontalAlignment: Text.AlignHCenter
                                        text: appTile.modelData.name
                                        color: Design.Theme.text
                                        font.family: Design.Metrics.fontUi
                                        font.pixelSize: Design.Metrics.textLabel
                                        font.weight: Design.Metrics.weightBody
                                        elide: Text.ElideRight
                                    }
                                    Item {
                                        Layout.fillHeight: true
                                    }
                                }
                                onClicked: {
                                    if (root.catalog.launchPinned(modelData.id))
                                        root.activated();
                                }
                                TapHandler {
                                    acceptedButtons: Qt.RightButton
                                    onTapped: point => appMenu.openFor(appTile, point.position, appTile.modelData.id)
                                }
                            }
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillHeight: true
                implicitWidth: 1
                color: Design.Theme.line
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                Layout.horizontalStretchFactor: 2
                Layout.leftMargin: -6
                spacing: 16
                Eyebrow {
                    text: qsTr("ON THIS WORKSPACE")
                }
                ListView {
                    id: recent
                    objectName: "workspaceResults"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    model: root.workspaceWindows
                    clip: true
                    currentIndex: 0
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    delegate: LauncherResultRow {
                        required property var modelData
                        width: ListView.view.width
                        current: ListView.isCurrentItem && root.selectedApp < 0
                        title: modelData.title || modelData.appId
                        subtitle: {
                            const name = (modelData.appId || "").split(".").pop();
                            return name.charAt(0).toUpperCase() + name.slice(1);
                        }
                        providerId: "windows"
                        iconName: {
                            const raw = String(modelData.appId || "");
                            return raw.indexOf("/") >= 0 || raw.indexOf("\\") >= 0 ? "" : raw;
                        }
                        primaryActionLabel: qsTr("Open")
                        alternateActionLabel: ""
                        hasAlternateAction: false
                        onClicked: {
                            recent.currentIndex = index;
                            root.selectedApp = -1;
                            root.activateCurrent(false);
                        }
                    }
                    Text {
                        visible: recent.count === 0
                        width: parent.width
                        text: qsTr("No open windows")
                        color: Design.Theme.muted
                        font.family: Tokens.font_family_ui
                        font.pixelSize: Design.Metrics.textLabel
                        font.weight: Design.Metrics.weightBody
                    }
                }
            }
        }
        ListView {
            id: list
            objectName: "resultList"
            visible: !root.stageHome && !root.emojiMode
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: root.results
            currentIndex: 0
            clip: true
            spacing: 0
            keyNavigationEnabled: false
            boundsBehavior: Flickable.StopAtBounds
            highlightFollowsCurrentItem: true
            ScrollBar.vertical: ScrollBar {}
            delegate: LauncherResultRow {
                id: resultRow
                required providerId
                required providerName
                required resultId
                width: ListView.view.width
                current: ListView.isCurrentItem
                onMenuRequested: position => {
                    if (root.catalog !== null && resultRow.providerId === "apps")
                        appMenu.openFor(resultRow, position, resultRow.resultId);
                }
                onClicked: {
                    list.currentIndex = resultRow.index;
                    root.activateCurrent(false);
                }
            }
            onCountChanged: if (currentIndex < 0 || currentIndex >= count)
                currentIndex = 0
            Design.Icon {
                objectName: "launcherNoMatch"
                visible: root.noMatch
                anchors.centerIn: parent
                name: "search"
                size: Design.Metrics.iconLarge
                color: Design.Theme.muted
                opacity: 0.5
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("No results for %1").arg(root.results.query)
            }
        }
    }
    // The menu of an app, in a result or in a tile. It stays inside the panel.
    Design.ContextMenu {
        id: appMenu
        objectName: "launcherAppMenu"
        property string appId: ""
        anchors.fill: parent
        boundsMargin: root.panelPadding
        accessibleName: qsTr("App menu")
        function openFor(source: Item, position: point, id: string): void {
            appId = id;
            const at = source.mapToItem(appMenu, position);
            const entries = [
                {
                    id: "pin",
                    icon: "pin",
                    label: root.catalog.isPinned(id) ? qsTr("Unpin from launcher") : qsTr("Pin to launcher")
                }
            ];
            if (root.hasDesktop) {
                const isThere = root.desktopApps.includes(id);
                entries.push({
                    id: isThere ? "removeDesktop" : "addDesktop",
                    icon: isThere ? "close" : "plus",
                    label: isThere ? qsTr("Remove from desktop") : qsTr("Add to desktop")
                });
            }
            open(at.x, at.y, entries);
        }
        // The request is the one that the user read, also when the desktop changed since then.
        onTriggered: entry => {
            if (entry === "addDesktop")
                root.addToDesktopRequested(appId);
            else if (entry === "removeDesktop")
                root.removeFromDesktopRequested(appId);
            else
                root.catalog.togglePinned(appId);
        }
        // Closes the menu and takes no focus from another surface. The search has the focus when the launcher gets it back.
        function leave(): void {
            if (!shown)
                return;
            shown = false;
            field.focus = true;
        }
        onActiveFocusChanged: if (!activeFocus) {
            if (root.activeFocus)
                shown = false;
            else
                leave();
        }
        Keys.onTabPressed: close()
        Keys.onBacktabPressed: close()
        onClosed: field.forceActiveFocus()
    }
    component ProviderLabel: AbstractButton {
        id: providerLabel
        Keys.forwardTo: Design.HeldKeys
        property bool selected: false
        implicitHeight: pills.height
        implicitWidth: pills.pillWidth
        Accessible.selected: selected
        onSelectedChanged: {
            if (selected)
                pills.current = providerLabel;
            else if (pills.current === providerLabel)
                pills.current = null;
        }
        Component.onCompleted: if (selected)
            pills.current = providerLabel
        background: Item {
            // The selected label has the accent already.
            HoverCover {
                objectName: "providerHover"
                radius: Math.max(0, Design.Metrics.radiusControl - Design.Metrics.space2)
                shown: providerLabel.enabled && providerLabel.hovered && !providerLabel.selected
            }
            FocusRing {
                objectName: "provider-focus-ring"
                control: providerLabel
                controlRadius: Design.Metrics.radiusInner
            }
        }
        contentItem: Text {
            text: providerLabel.text
            color: providerLabel.selected ? Design.Theme.ink : providerLabel.hovered ? Design.Theme.text : Design.Theme.muted
            font.family: Design.Metrics.fontUi
            font.pixelSize: Design.Metrics.textLabel
            font.weight: Design.Metrics.weightStrong
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }
    component Eyebrow: Text {
        color: Design.Theme.muted
        font.family: Design.Metrics.fontUi
        font.pixelSize: Design.Metrics.textLabel
        font.weight: Design.Metrics.weightBody
        font.letterSpacing: 1
    }
}
