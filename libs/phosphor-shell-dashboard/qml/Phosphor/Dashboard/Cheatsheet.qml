// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQuick.Templates as T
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
    // False leaves the action of the overview out, for a compositor that has none.
    property bool overviewAvailable: true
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
    readonly property string currentScope: {
        if (!map)
            return "general";
        let candidate = "";
        const descScope = String(map.modeDescriptor?.shortcutScope ?? "");
        if (descScope !== "")
            candidate = descScope;
        else if (typeof map.modeId === "string")
            candidate = map.modeId;
        else if (mode === 0)
            candidate = "snapping";
        else if (mode === 1)
            candidate = "tiling";
        else if (mode === 2)
            candidate = "scrolling";
        const resolved = reference.canonicalScope(candidate);
        if (resolved !== "" && reference.sections.some(section => section.id === resolved))
            return resolved;
        return "general";
    }
    readonly property bool placementScope: scope !== "" && scope !== "general" && scope !== "shell"
    readonly property bool unavailable: !catalogAvailable || catalogError.length > 0
    readonly property bool fullScreen: true
    readonly property bool searching: filter.trim().length > 0
    readonly property int actionCount: reference.count
    readonly property var groups: reference.groups
    property real progress: 0
    // See Design.Theme.disabledOpacity().
    readonly property bool dimsContent: !open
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
        overviewAvailable: root.overviewAvailable
        availableModes: root.map && root.map.availableModes ? root.map.availableModes : []
        modesKnown: root.map ? root.map.modesKnown === true : false
        // A search looks in all the modes.
        everywhere: root.searching
        scope: root.scope
        query: root.filter
        assignedOnly: root.assignedOnly
        layoutsAvailable: root.layoutsAvailable
        onScopeChanged: if (root.scope !== scope)
            root.scope = scope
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
        filter = "";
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
                viewport.contentY = Math.max(0, Math.min(viewport.contentHeight + viewport.bottomMargin - viewport.height, point.y + item.height - viewport.height + 8));
        }
    }
    Rectangle {
        objectName: "shortcutShade"
        anchors.fill: parent
        color: Design.Theme.shade
        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }
    Item {
        id: sheet
        objectName: "shortcutSheet"
        readonly property real radius: Appearance.radius
        readonly property real scaling: Math.max(1, Design.Metrics.textScale)
        readonly property real pad: Design.Metrics.padCard
        readonly property real sidebarWidth: 168 * scaling
        readonly property real listWidth: 480 * scaling
        // With no room for the two parts side by side, the modes are a row above the search field.
        readonly property bool narrow: root.width - 2 * pad < sidebarWidth + listWidth + Design.Metrics.gapSection + 2 * pad
        readonly property real maximumHeight: Math.max(1, Math.min(544 * scaling, root.height - 2 * pad))
        readonly property real contentHeight: main.y + searchGround.height + main.spacing + viewport.contentHeight + pad
        width: Math.max(1, Math.min(root.width - 2 * pad, narrow ? listWidth + 2 * pad : sidebarWidth + listWidth + Design.Metrics.gapSection + 2 * pad))
        // The sheet is as high as its content. Its top stays, so that a search does not move the field.
        height: Math.min(maximumHeight, Math.max(contentHeight, narrow ? 0 : sidebar.implicitHeight + 2 * pad))
        x: Math.round((root.width - width) / 2)
        y: Math.round((root.height - maximumHeight) / 2)
        ShellSurface {
            id: ground
            objectName: "shortcutGround"
            property bool shaderAnchor: true
            // The shade separates the sheet from the desktop. The light shadow would glow on a dark window.
            shadowed: false
            anchors.fill: parent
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
        ShortcutSidebar {
            id: sidebar
            x: sheet.pad
            y: sheet.pad
            width: sheet.narrow ? sheet.width - 2 * x : sheet.sidebarWidth
            height: sheet.narrow ? implicitHeight : sheet.height - 2 * y
            sections: reference.sections
            scope: root.searching ? "" : root.scope
            currentMode: root.currentScope !== "general" && root.currentScope !== "shell" ? root.currentScope : ""
            horizontal: sheet.narrow
            assignedOnly: root.assignedOnly
            onChosen: scope => root.selectScope(scope)
            onAssignedOnlyToggled: only => root.assignedOnly = only
        }
        ColumnLayout {
            id: main
            x: sheet.narrow ? sheet.pad : sheet.pad + sheet.sidebarWidth + Design.Metrics.gapSection
            y: sheet.narrow ? sheet.pad + sidebar.height + Design.Metrics.gapLoose : sheet.pad
            width: sheet.width - x - sheet.pad
            // The list ends at the line of the sheet.
            height: sheet.height - y - Design.Metrics.lineWidth
            spacing: Design.Metrics.gapLoose
            Rectangle {
                id: searchGround
                objectName: "shortcutSearchGround"
                Layout.fillWidth: true
                implicitHeight: Math.max(Design.Metrics.fieldHeight, search.implicitHeight + 8)
                color: search.enabled && search.hovered ? Design.Theme.track : Design.Theme.field
                border.width: search.activeFocus ? 1.5 : 0
                border.color: Design.Theme.focus
                radius: Design.Metrics.radiusControl + 2
                Behavior on color {
                    Design.Tint {}
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Design.Metrics.space12
                    anchors.rightMargin: Design.Metrics.space6
                    spacing: Design.Metrics.iconGap
                    Design.Icon {
                        name: "search"
                        color: search.activeFocus ? Design.Theme.text : Design.Theme.muted
                    }
                    Basic.TextField {
                        id: search
                        objectName: "shortcutSearch"
                        Layout.fillWidth: true
                        leftPadding: 0
                        text: root.filter
                        onTextEdited: {
                            root.filter = text;
                            viewport.contentY = 0;
                        }
                        placeholderText: qsTr("Search")
                        placeholderTextColor: Design.Theme.muted
                        color: Design.Theme.text
                        selectionColor: Design.Theme.tint(Design.Theme.accent, 0.45)
                        selectedTextColor: Design.Theme.text
                        font.family: Design.Metrics.fontUi
                        font.pixelSize: Design.Metrics.textRow
                        font.weight: Design.Metrics.weightBody
                        background: null
                        selectByMouse: true
                        Accessible.name: qsTr("Search shortcuts")
                        // The menu of the design, not the one of the Basic style.
                        T.ContextMenu.menu: null
                        T.ContextMenu.onRequested: position => searchMenu.open(position)
                        Keys.onEscapePressed: root.handleEscape()
                        Design.FieldMenu {
                            id: searchMenu
                            editor: search
                        }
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
            Flickable {
                id: viewport
                objectName: "shortcutViewport"
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: content.implicitHeight
                // The list goes to the edge of the sheet, with the same space below its last row.
                bottomMargin: sheet.pad - Design.Metrics.lineWidth
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Basic.ScrollBar.vertical: Basic.ScrollBar {
                    parent: sheet
                    x: sheet.width - (sheet.pad + width) / 2
                    y: main.y + viewport.y
                    height: viewport.height - sheet.pad
                    width: 5
                }
                Column {
                    id: content
                    width: viewport.width
                    Column {
                        id: groupList
                        width: parent.width
                        spacing: Design.Metrics.gapLoose
                        visible: !root.unavailable && !root.catalogLoading && reference.count > 0
                        Repeater {
                            model: groupList.visible ? reference.groups : []
                            delegate: ShortcutGroup {
                                required property var modelData
                                width: groupList.width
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
                        Design.PushButton {
                            objectName: "shortcutRecover"
                            // The search field has its own button that removes the text.
                            visible: !root.catalogLoading && (root.unavailable || !root.filter.length && root.assignedOnly)
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: root.unavailable ? qsTr("Try again") : qsTr("Show unassigned actions")
                            font.pixelSize: Design.Metrics.textBody
                            onClicked: {
                                if (root.unavailable)
                                    root.retryRequested();
                                else
                                    root.assignedOnly = false;
                                root.focusSearch();
                            }
                        }
                    }
                }
            }
        }
    }
}
