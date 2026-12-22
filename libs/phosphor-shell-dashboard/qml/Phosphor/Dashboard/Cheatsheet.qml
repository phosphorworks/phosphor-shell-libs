// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

FocusScope {
    id: root
    objectName: "shortcutReference"
    property string screenName: ""
    property var map: null
    property var catalog: []
    property var shellBindings: ({})
    property bool catalogAvailable: true
    property bool catalogLoading: false
    property string catalogError: ""
    property bool layoutsAvailable: true
    property Component decoration: null
    property var surfaceEffects: null
    readonly property rect materialRect: Qt.rect(sheet.x, sheet.y, sheet.width, sheet.height)
    readonly property real materialRadius: sheet.radius
    readonly property bool materialBlurred: visible && Window.window && Window.window.visible && Appearance.settings.material !== "solid"
    function applyMaterial(): void {
        if (!surfaceEffects || !root.Window.window)
            return;
        const region = materialBlurred ? root.mapToItem(null, materialRect.x, materialRect.y, materialRect.width, materialRect.height) : Qt.rect(0, 0, 0, 0);
        surfaceEffects.setBlurBehind(root, region, Qt.rect(0, 0, 0, 0), materialRadius);
    }
    onMaterialRectChanged: Qt.callLater(applyMaterial)
    onMaterialRadiusChanged: Qt.callLater(applyMaterial)
    onMaterialBlurredChanged: Qt.callLater(applyMaterial)
    onSurfaceEffectsChanged: Qt.callLater(applyMaterial)
    onParentChanged: Qt.callLater(applyMaterial)
    onXChanged: Qt.callLater(applyMaterial)
    onYChanged: Qt.callLater(applyMaterial)
    Window.onWindowChanged: Qt.callLater(applyMaterial)
    property bool open: false
    property string filter: ""
    property string scope: "tiling"
    property bool assignedOnly: false
    property bool scopeChosen: false
    property var expandedRows: ({})
    readonly property int mode: map ? map.mode : -1
    readonly property int currentDesktop: map ? map.currentDesktop : -1
    readonly property string currentScope: mode === 0 ? "snapping" : mode === 1 ? "tiling" : mode === 2 ? "scrolling" : "general"
    readonly property bool placementScope: ["tiling", "snapping", "scrolling"].includes(scope)
    readonly property bool unavailable: !catalogAvailable || catalogError.length > 0
    readonly property bool fullScreen: true
    readonly property int actionCount: reference.count
    readonly property var groups: reference.groups
    property real progress: 0
    property bool wasOpened: false
    signal closeRequested
    signal released
    signal retryRequested
    implicitWidth: 1440
    implicitHeight: 900
    visible: open || progress > 0
    enabled: open
    opacity: progress
    focus: true
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Keyboard shortcuts")

    ShortcutReferenceModel {
        id: reference
        rows: root.catalog
        shellBindings: root.shellBindings || ({})
        scope: root.scope
        query: root.filter
        assignedOnly: root.assignedOnly
        layoutsAvailable: root.layoutsAvailable
    }
    function focusSearch(): void {
        search.forceActiveFocus(Qt.OtherFocusReason);
    }
    function activate(): void {
        wasOpened = true;
        scopeChosen = false;
        filter = "";
        scope = currentScope;
        progress = 1;
        Qt.callLater(focusSearch);
    }
    function handleEscape(): void {
        if (filter.length) {
            filter = "";
            focusSearch();
        } else
            closeRequested();
    }
    function selectScope(value): void {
        scopeChosen = true;
        scope = value;
        viewport.contentY = 0;
    }
    function toggleRow(id): void {
        const next = Object.assign({}, expandedRows);
        next[id] = !next[id];
        expandedRows = next;
    }
    function cycleFocus(backward): void {
        let next = root.Window.window?.activeFocusItem || root;
        for (let i = 0; i < 1000; ++i) {
            next = next.nextItemInFocusChain(!backward);
            let parent = next;
            while (parent && parent !== root)
                parent = parent.parent;
            if (parent === root && next !== root && next.visible && next.enabled && next.activeFocusOnTab) {
                next.forceActiveFocus(backward ? Qt.BacktabFocusReason : Qt.TabFocusReason);
                return;
            }
        }
    }
    onOpenChanged: {
        if (open)
            activate();
        else
            progress = 0;
    }
    onCurrentScopeChanged: if (open && !scopeChosen)
        scope = currentScope
    Component.onCompleted: if (open)
        activate()
    onProgressChanged: if (!open && wasOpened && progress === 0) {
        wasOpened = false;
        released();
    }
    Behavior on progress {
        NumberAnimation {
            duration: Appearance.motion ? (root.open ? 180 : 140) : 0
            easing.type: Easing.OutCubic
        }
    }
    Keys.onEscapePressed: handleEscape()
    Keys.onTabPressed: event => cycleFocus(!!(event.modifiers & Qt.ShiftModifier))
    Keys.onBacktabPressed: cycleFocus(true)
    Shortcut {
        sequence: "Tab"
        enabled: root.open
        onActivated: root.cycleFocus(false)
    }
    Shortcut {
        sequence: "Shift+Tab"
        enabled: root.open
        onActivated: root.cycleFocus(true)
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: root.open
        onActivated: {
            root.focusSearch();
            search.selectAll();
        }
    }
    Connections {
        target: root.Window.window
        function onActiveFocusItemChanged() {
            const item = root.Window.window.activeFocusItem;
            let parent = item;
            while (parent && parent !== viewport.contentItem)
                parent = parent.parent;
            if (!parent || !item)
                return;
            const point = item.mapToItem(viewport.contentItem, 0, 0);
            if (point.y < viewport.contentY)
                viewport.contentY = Math.max(0, point.y - 8);
            else if (point.y + item.height > viewport.contentY + viewport.height)
                viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height, point.y + item.height - viewport.height + 8));
        }
    }
    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(Appearance.recess, .48)
        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }
    Item {
        id: sheet
        objectName: "shortcutSheet"
        readonly property real radius: Appearance.radius
        readonly property bool narrow: width < 650
        readonly property bool shortScreen: height < 600
        readonly property int sidebarWidth: width < 1050 ? 180 : 218
        readonly property real inset: width < 1050 ? 20 : 28
        width: Math.max(1, Math.min(1180, root.width - Math.min(68, root.width * .08)))
        height: Math.max(1, Math.min(724, root.height - (root.height < 650 ? 76 : 128)))
        x: (root.width - width) / 2
        y: Math.min(root.height - height - 16, (root.height - height) / 2 + (root.height < 650 ? 0 : 22))
        ShellSurface {
            id: ground
            property bool shaderAnchor: true
            anchors.fill: parent
            accented: true
        }
        DecorationSlot {
            anchors.fill: parent
            component: root.decoration
            contentItem: ground
            surfacePath: "shell.phosphor.cheatsheet"
            focused: root.activeFocus
            layeredStages: true
        }
        MouseArea {
            anchors.fill: parent
        }
        Rectangle {
            x: 1
            y: 1
            width: sheet.narrow ? sheet.width - 2 : sheet.sidebarWidth
            height: sheet.narrow ? 61 : sheet.height - 2
            // One shape. A second one over it would make a darker band.
            objectName: "shortcutSidebarGround"
            color: Qt.alpha(Appearance.recess, .3)
            topLeftRadius: sheet.radius - 1
            topRightRadius: sheet.narrow ? sheet.radius - 1 : 0
            bottomLeftRadius: sheet.narrow ? 0 : sheet.radius - 1
        }
        ShortcutSidebar {
            id: sidebar
            width: sheet.narrow ? sheet.width : sheet.sidebarWidth
            height: sheet.narrow ? 62 : sheet.height
            scope: root.scope
            currentMode: root.currentScope
            horizontal: sheet.narrow
            onChosen: scope => root.selectScope(scope)
        }
        ColumnLayout {
            id: main
            x: sheet.narrow ? 0 : sheet.sidebarWidth + 1
            y: sheet.narrow ? 63 : 0
            width: sheet.width - x
            height: sheet.height - y
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: sheet.inset
                Layout.rightMargin: sheet.inset
                Layout.topMargin: sheet.shortScreen ? 14 : sheet.inset
                spacing: Design.Metrics.space8
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: Math.max(Design.Metrics.fieldHeight, search.implicitHeight + 8)
                    color: Design.Theme.field
                    border.width: search.activeFocus ? 2 : 0
                    border.color: Design.Theme.accent
                    radius: Design.Metrics.radiusControl + 2
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 10
                        spacing: 10
                        Design.Icon {
                            name: "search"
                            color: search.activeFocus ? Design.Theme.text : Design.Theme.muted
                        }
                        Basic.TextField {
                            id: search
                            objectName: "shortcutSearch"
                            Layout.fillWidth: true
                            text: root.filter
                            onTextEdited: {
                                root.filter = text;
                                viewport.contentY = 0;
                            }
                            placeholderText: qsTr("Search")
                            placeholderTextColor: Design.Theme.muted
                            color: Design.Theme.text
                            font.family: Design.Metrics.fontUi
                            font.pixelSize: Design.Metrics.textRow * Appearance.textScale
                            background: null
                            selectByMouse: true
                            Accessible.name: qsTr("Search shortcuts")
                            Keys.onEscapePressed: root.handleEscape()
                        }
                        Design.IconButton {
                            visible: root.filter.length > 0
                            objectName: "shortcutClearSearch"
                            iconName: "close"
                            text: qsTr("Clear shortcut search")
                            onClicked: {
                                root.filter = "";
                                root.focusSearch();
                            }
                        }
                    }
                }
                Design.IconButton {
                    objectName: "shortcutClose"
                    iconName: "close"
                    text: qsTr("Close shortcut reference")
                    onClicked: root.closeRequested()
                }
            }
            Item {
                Layout.fillWidth: true
                implicitHeight: assigned.implicitHeight
                Layout.leftMargin: sheet.inset
                Layout.rightMargin: sheet.inset
                Layout.topMargin: Design.Metrics.space8
                Layout.bottomMargin: Design.Metrics.space8
                Basic.CheckBox {
                    id: assigned
                    anchors.right: parent.right
                    objectName: "shortcutAssignedOnly"
                    text: qsTr("Assigned only")
                    checked: root.assignedOnly
                    onToggled: root.assignedOnly = checked
                    font.family: Tokens.font_family_ui
                    font.pixelSize: 10 * Appearance.textScale
                    palette.windowText: Appearance.muted
                    palette.highlight: Design.Theme.accent
                    implicitHeight: Math.max(30, contentItem.implicitHeight + 8)
                    indicator: Rectangle {
                        x: assigned.leftPadding
                        y: (assigned.height - height) / 2
                        implicitWidth: 13 * Appearance.textScale
                        implicitHeight: implicitWidth
                        radius: 4
                        color: assigned.checked ? Design.Theme.accent : Design.Theme.field
                        FocusRing {
                            controlRadius: parent.radius
                            control: assigned
                        }
                        ShellIcon {
                            anchors.fill: parent
                            anchors.margins: 1
                            source: "checkmark"
                            color: Design.Theme.ink
                            visible: assigned.checked
                        }
                    }
                    contentItem: ShortcutText {
                        leftPadding: assigned.indicator.width + assigned.spacing
                        text: assigned.text
                        size: 10
                        muted: true
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
            Flickable {
                id: viewport
                objectName: "shortcutViewport"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: sheet.inset
                Layout.rightMargin: sheet.inset
                contentWidth: width
                contentHeight: content.implicitHeight + sheet.inset
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Basic.ScrollBar.vertical: Basic.ScrollBar {
                    width: 5
                }
                Column {
                    id: content
                    width: viewport.width
                    spacing: 23
                    GridLayout {
                        id: grid
                        width: parent.width
                        visible: !root.unavailable && !root.catalogLoading && reference.count > 0
                        columns: sheet.width < 1050 ? 1 : 2
                        columnSpacing: 26
                        rowSpacing: 22
                        Repeater {
                            model: grid.visible ? reference.groups : []
                            delegate: ShortcutGroup {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.preferredWidth: (grid.width - (grid.columns - 1) * grid.columnSpacing) / grid.columns
                                Layout.alignment: Qt.AlignTop
                                group: modelData
                                expandedRows: root.expandedRows
                                onExpansionToggled: id => root.toggleRow(id)
                            }
                        }
                    }
                    Column {
                        visible: root.unavailable || root.catalogLoading || reference.count === 0
                        width: parent.width
                        spacing: 16
                        topPadding: 28
                        Design.Spinner {
                            objectName: "shortcutLoading"
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: root.catalogLoading
                            size: Design.Metrics.iconLarge
                            Accessible.role: Accessible.StaticText
                            Accessible.name: emptyTitle.text
                        }
                        Design.Icon {
                            objectName: "shortcutEmpty"
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: !root.catalogLoading
                            name: root.unavailable ? "keyboard" : "search"
                            size: Design.Metrics.iconLarge
                            color: Design.Theme.muted
                            opacity: 0.5
                            Accessible.role: Accessible.StaticText
                            Accessible.name: emptyTitle.text
                        }
                        ShortcutText {
                            // Only an error needs the words on the screen.
                            id: emptyTitle
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            size: Design.Metrics.textRow
                            visible: root.unavailable && !root.catalogLoading
                            objectName: "shortcutEmptyTitle"
                            text: root.catalogLoading ? qsTr("Loading your shortcuts…") : root.unavailable ? qsTr("Shortcuts aren’t available yet.") : root.filter.length ? qsTr("No matching shortcuts.") : root.assignedOnly ? qsTr("No assigned shortcuts here.") : qsTr("No shortcuts in this section.")
                        }
                        ShortcutText {
                            width: Math.min(parent.width, 360)
                            anchors.horizontalCenter: parent.horizontalCenter
                            horizontalAlignment: Text.AlignHCenter
                            visible: root.unavailable && !root.catalogLoading
                            muted: true
                            text: qsTr("The shortcut service couldn’t be reached. Try reconnecting to load your bindings.")
                        }
                        ShellButton {
                            objectName: "shortcutRecover"
                            visible: !root.catalogLoading && (root.unavailable || root.filter.length || root.assignedOnly)
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: root.unavailable ? qsTr("Try again") : root.filter.length ? qsTr("Clear search") : qsTr("Show unassigned actions")
                            outlined: true
                            implicitHeight: 36
                            onClicked: {
                                if (root.unavailable)
                                    root.retryRequested();
                                else if (root.filter.length)
                                    root.filter = "";
                                else
                                    root.assignedOnly = false;
                                root.focusSearch();
                            }
                        }
                        ShellButton {
                            visible: !root.unavailable && !root.catalogLoading && root.filter.length && root.scope !== "all"
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: qsTr("Search all shortcuts")
                            flat: true
                            onClicked: root.selectScope("all")
                        }
                    }
                }
            }
        }
    }
}
