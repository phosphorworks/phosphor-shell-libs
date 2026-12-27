// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Registry-backed quick settings: tiles, levels, the track that plays and the
// battery. Each tile that has a page opens it in place of the main page.

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

FocusScope {
    id: root

    // Tile source: an object with createTile(id, parent) -> Item.
    property var provider: null
    // Tile ids to materialize, in display order. The shell feeds this from
    // the registry (and, later, from the user's tile arrangement); a test
    // passes a literal list.
    property list<string> tileIds: []
    // The tiles whose setting the host changes, for example "network". Such a tile asks with tileChangeRequested()
    // and writes nothing itself.
    property list<string> hostTileIds: []
    // Full detail surfaces are supplied by the shell, keeping this module
    // independent of the bar's service-bound panels.
    property var detailPanels: ({})
    readonly property alias detailPanelId: priv.detailPanelId
    // Detail view currently open, or "" for the grid. Read-only for
    // consumers; drive it through openDetail() / closeDetail().
    readonly property alias detailTileId: priv.detailTileId
    // The bar fallback caches this surface after closing the pane. Release
    // detail tasks even when the host hides us instead of destroying us.
    onVisibleChanged: {
        if (!visible && priv.completed)
            root.closeDetail();
    }

    // Anchors, positioners and layouts mirror under a right-to-left locale,
    // but only when this is set; QML does not infer it from the application
    // layout direction. Inherited so the tiles and the detail panel follow.
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    // Emitted when a tile is materialized or refused, so the shell can log
    // an unavailable service without this component knowing what logging
    // is. `created` false means the provider returned null.
    signal tileResolved(string tileId, bool created)
    signal tileChangeRequested(string tileId, bool enable)
    // Emitted as a detail view opens and after it closes.
    /// A card asked for a full view that lives outside this surface (a bar
    /// panel). Carries the bar-widget id, for the host to open.
    signal panelRequested(string panelId)
    signal closeRequested
    signal focusToggled
    signal awakeToggled
    signal nightLightToggled
    signal darkModeToggled
    signal airplaneToggled
    property bool focusEnabled: false
    property bool focusAvailable: true
    // When do not disturb ends. An invalid date is no end.
    property date focusUntil
    // Keep awake: the session does not lock, turn the screen off or sleep by itself. Its tile shows when the host has
    // the page "awake" in `detailPanels`.
    property bool awakeEnabled: false
    property date awakeUntil
    property bool nightLightEnabled: false
    property bool nightLightAvailable: false
    property bool darkModeEnabled: false
    property bool airplaneEnabled: false
    property bool airplaneAvailable: true
    // The profile that is active: "power-saver", "balanced" or "performance".
    property string powerProfile: ""
    property bool powerAvailable: true
    // A computer with no battery has no battery row. `batterySummary` is the
    // level and `batteryTime` is the time that is left.
    property bool batteryAvailable: false
    property bool batteryCharging: false
    property string batterySummary: ""
    property string batteryTime: ""
    // The state of a tile as text, for its tooltip and for a screen reader.
    property string nightLightSummary: nightLightEnabled ? i18n("On") : i18n("Off")
    property string darkModeSummary: darkModeEnabled ? i18n("On") : i18n("Off")
    property string airplaneSummary: airplaneEnabled ? i18n("On") : i18n("Off")
    property string wallpaperSummary: ""
    // Why the host did not do what a tile asked for. The host sets the text and takes it away again. It shows at the
    // end where the panel grows, so that nothing moves under the pointer.
    property string refusal: ""
    onRefusalChanged: {
        scroller.waitsForRefusal = root.refusal !== "";
        Qt.callLater(scroller.showRefusal);
    }
    // The panel keeps its place at the bar, so with a bar at the bottom it grows at its top.
    property bool growsUp: Appearance.settings.edge === "bottom"
    component Refusal: PanelMessage {
        property bool isHere: false
        Layout.fillWidth: true
        kind: "error"
        text: isHere ? root.refusal : ""
    }
    readonly property var serviceItems: [
        {
            id: "focus",
            title: i18n("Do not disturb"),
            value: root._endText(root.focusAvailable && root.focusEnabled, root.focusUntil),
            summary: root.focusEnabled ? i18n("On") : i18n("Off"),
            icon: "moon",
            selected: root.focusEnabled,
            available: root.focusAvailable,
            // With no effect, it has no times to offer.
            page: root.focusAvailable && root.detailPanels["focus"] ? "focus" : "",
            toggle: root.focusToggled
        },
        {
            id: "awake",
            title: i18n("Keep awake"),
            value: root._endText(root.awakeEnabled, root.awakeUntil),
            summary: root.awakeEnabled ? i18n("On") : i18n("Off"),
            icon: "cup",
            selected: root.awakeEnabled,
            available: true,
            page: "awake",
            toggle: root.awakeToggled
        },
        {
            id: "nightlight",
            title: i18n("Night light"),
            summary: root.nightLightSummary,
            icon: "bulb",
            selected: root.nightLightEnabled,
            available: root.nightLightAvailable,
            page: "nightlight",
            toggle: root.nightLightToggled
        },
        {
            id: "darkmode",
            title: i18n("Dark mode"),
            summary: root.darkModeSummary,
            icon: "contrast",
            selected: root.darkModeEnabled,
            available: true,
            page: "darkmode",
            toggle: root.darkModeToggled
        },
        {
            id: "airplane",
            title: i18n("Airplane mode"),
            summary: root.airplaneSummary,
            icon: "airplane",
            selected: root.airplaneEnabled,
            available: root.airplaneAvailable,
            page: "airplane",
            toggle: root.airplaneToggled
        },
        {
            id: "power",
            title: i18n("Power mode"),
            value: !root.powerAvailable ? "" : root.powerProfile === "power-saver" ? i18n("Power saver") : root.powerProfile === "performance" ? i18n("Performance") : root.powerProfile === "balanced" ? i18n("Balanced") : "",
            icon: root.powerProfile === "power-saver" ? "leaf" : root.powerProfile === "performance" ? "bolt" : "tune",
            // "Balanced" is the normal state, so it does not light the tile.
            selected: root.powerProfile === "power-saver" || root.powerProfile === "performance",
            available: root.powerAvailable,
            page: "power"
        },
        {
            id: "wallpaper",
            title: i18n("Wallpaper"),
            summary: root.wallpaperSummary,
            icon: "image",
            selected: false,
            available: true,
            page: "wallpaper"
        }
    ].filter(service => service.id !== "awake" || root.detailPanels["awake"])
    // What a tile shows in place of its name while its setting has an end.
    function _endText(enabled: bool, until: date): string {
        return enabled && !isNaN(until.getTime()) ? i18n("Until %1").arg(Qt.formatTime(until, "HH:mm")) : "";
    }
    function activateService(service: var): void {
        if (service.toggle)
            service.toggle();
        else
            root.requestPage(service.page);
    }
    // Opens a page here, or asks the host for a panel that is not here.
    function requestPage(panelId: string): void {
        if (!root.openPanel(panelId))
            root.panelRequested(panelId);
    }

    signal detailOpened(string tileId)
    signal detailClosed(string tileId)

    /// The surface's width. Fixed rather than derived from the tiles,
    /// because the tiles divide whatever width they are given and would
    /// otherwise collapse to their text. The pages have the same width, so the
    /// panel only changes its height.
    property real panelWidth: 400
    readonly property bool _onMain: priv.detailTileId === "" && priv.detailPanelId === ""
    readonly property int _pad: Design.Metrics.pad

    implicitWidth: root.panelWidth
    // A page has its own height. The main page scrolls when the output is
    // shorter than its preferred size.
    implicitHeight: detailLoader.active ? (detailLoader.status === Loader.Ready ? detailLoader.item.implicitHeight : 480) : (root._onMain ? main.implicitHeight : Math.max(main.implicitHeight, detail.implicitHeight)) + 2 * root._pad

    /// Where this surface sits along the screen, 0..1, for the stroke and
    /// the top band. Set by the host from the chip that opened it.
    property real railT: 0.5
    property bool inDrawer: false
    property Component decoration: null

    ShellSurface {
        id: ground
        visible: !root.inDrawer
        property bool shaderAnchor: true
        anchors.fill: parent
        railT: root.railT
    }
    DecorationSlot {
        visible: !root.inDrawer
        anchors.fill: parent
        component: root.decoration
        contentItem: ground
        surfacePath: "shell.phosphor.popout"
        layeredStages: true
    }
    property var mediaPlayer: null

    QtObject {
        id: priv

        property string detailTileId: ""
        property string detailPanelId: ""
        property Item returnFocus: null
        // The reason of the focus that goes back: Tab when the keyboard had
        // it, so that the control shows its ring again.
        property int returnReason: Qt.OtherFocusReason
        // Rebuilds are suppressed until construction finishes. Setting
        // `provider` and `tileIds` as initial properties fires both change
        // handlers during initialization, and Component.onCompleted then
        // fires a third time, so an unguarded rebuild built every tile
        // twice over. Deliberately NOT coalesced through Qt.callLater:
        // rebuilding synchronously keeps the tile set observable on the
        // line that changed it, which both the host and these tests rely
        // on. Rebuilds are user-scale events, not per-frame ones.
        property bool completed: false
        // Materialized tiles by id, so a rebuild can destroy exactly what
        // it created. The provider owns construction; we own teardown,
        // matching the IControlCenterTileFactory lifetime contract
        // (parent owns, factory does not retain).
        property var tiles: ({})
    }

    // Open the detail view for `tileId`. Returns false when the tile has
    // no materialized instance (an unavailable tile cannot be drilled
    // into).
    // The tile currently drilled into, or null. The detail panel reads its
    // title and content from here, so a tile owns what its detail view
    // contains without knowing how the panel presents it.
    readonly property var _detailTile: priv.detailTileId !== "" ? (priv.tiles[priv.detailTileId] ?? null) : null

    function openDetail(tileId) {
        if (!tileId || priv.tiles[tileId] === undefined)
            return false;
        if (priv.detailTileId === tileId)
            return true;
        // Announce the outgoing view before the incoming one so a listener
        // never sees two detail views open at once.
        if (priv.detailTileId !== "" || priv.detailPanelId !== "")
            root.closeDetail();
        root._rememberFocus();
        priv.detailTileId = tileId;
        const panelId = priv.tiles[tileId].detailPanelId ?? "";
        priv.detailPanelId = root.detailPanels[panelId] ? panelId : "";
        root.detailOpened(tileId);
        return true;
    }

    // Service pages do not need a registry tile. Keep the original overview
    // control as the return target when one service page opens another.
    function openPanel(panelId) {
        if (!panelId || !root.detailPanels[panelId])
            return false;
        if (priv.detailPanelId === panelId)
            return true;
        const previous = priv.detailTileId || priv.detailPanelId;
        if (previous !== "")
            root.detailClosed(previous);
        else
            root._rememberFocus();
        priv.detailTileId = "";
        priv.detailPanelId = panelId;
        root.detailOpened(panelId);
        return true;
    }

    // The focus goes back to the control of the main page that has it now, with
    // its own reason: a control that the pointer pressed shows no ring.
    function _rememberFocus(): void {
        priv.returnFocus = root._focusInGrid();
        priv.returnReason = root._reasonOf(priv.returnFocus);
    }

    // The control of the grid that has the active focus, or null.
    function _focusInGrid(): Item {
        const focused = root.Window.activeFocusItem;
        for (let item = focused; item; item = item.parent) {
            if (item === scroller)
                return focused;
        }
        return null;
    }

    // The reason that gives the focus back to `item` as it is now. Each
    // control of the grid is a Control, which knows the reason of its focus.
    function _reasonOf(item: Item): int {
        return item && item.visualFocus === true ? Qt.TabFocusReason : Qt.OtherFocusReason;
    }

    // Close the detail view and return to the grid. Safe to call when
    // nothing is open. `reason` tells how the user closed it:
    // Qt.TabFocusReason for a key, Qt.OtherFocusReason for the pointer. The
    // focus goes back with it, so a ring shows only after a key. Without a
    // reason, the focus goes back as it was before the detail view opened.
    function closeDetail(reason) {
        if (priv.detailTileId === "" && priv.detailPanelId === "")
            return;
        const closing = priv.detailTileId || priv.detailPanelId;
        const returnFocus = priv.returnFocus;
        const returnReason = reason ?? priv.returnReason;
        priv.detailTileId = "";
        priv.detailPanelId = "";
        priv.returnFocus = null;
        root.detailClosed(closing);
        // The control keeps the place of the keyboard after any close. It
        // shows its ring only when the reason is a key.
        if (root.visible && returnFocus)
            returnFocus.forceActiveFocus(returnReason);
    }

    // Rebuild every tile from the current provider + tileIds. Called
    // automatically when either changes.
    function rebuild() {
        // A detail view belongs to a tile instance that is about to be
        // destroyed, so it cannot survive the rebuild.
        root.closeDetail();

        for (const id in priv.tiles) {
            const existing = priv.tiles[id];
            if (existing) {
                // Taken out of the LAYOUT before being destroyed. destroy()
                // is deferred to the event loop while the replacements below
                // are created synchronously, so both generations sat in the
                // grid together for a frame and the whole thing visibly
                // reflowed. Hiding and unmanaging the old one first means the
                // deferred delete is invisible.
                existing.visible = false;
                existing.parent = null;
                existing.destroy();
            }
        }
        priv.tiles = ({});

        if (!root.provider)
            return;
        // Duck-type the seam before using it, the way Slot does
        // for its own provider seam. Without this a provider object that
        // does not implement the contract throws inside the loop below,
        // after priv.tiles has already been emptied, leaving an empty grid
        // and a half-fired tileResolved stream with nothing logged.
        if (typeof root.provider.createTile !== "function") {
            console.warn("ControlCenter: provider does not implement createTile(id, parent); no tiles built");
            return;
        }

        const built = ({});
        for (let i = 0; i < root.tileIds.length; ++i) {
            const id = root.tileIds[i];
            const item = root.provider.createTile(id, grid);
            if (item) {
                built[id] = item;
                // Each tile fills one column in its connection or levels group.
                item.Layout.fillWidth = true;
                // NOT fillHeight: a card keeps its own height. Stretching
                // them to fill was what turned a five-control panel into
                // five 230 px slabs.
                item.Layout.fillHeight = false;
                item.Layout.columnSpan = 1;
                item.Layout.preferredWidth = 1;
                if (item.changeRequested !== undefined) {
                    item.isHostSwitched = Qt.binding(() => root.hostTileIds.includes(id));
                    item.changeRequested.connect(enable => root.tileChangeRequested(id, enable));
                }
                // The tile chrome carries no id of its own; bind the
                // detail request here so Tile.qml stays a pure view.
                if (item.detailRequested !== undefined) {
                    // A card that names a bar panel hands the request out
                    // rather than opening the in-surface detail view: the
                    // panel already exists and is what the matching chip
                    // opens, so drilling in here and pressing the chip land
                    // in the same place.
                    const panelId = item.detailPanelId === undefined ? "" : item.detailPanelId;
                    item.detailRequested.connect(function () {
                        if (panelId !== "" && !root.detailPanels[panelId])
                            root.panelRequested(panelId);
                        else
                            root.openDetail(id);
                    });
                }
            }
            // Truthiness, not a null comparison: a factory that falls off
            // the end returns undefined, which `!== null` would report as
            // created while nothing was built.
            root.tileResolved(id, !!item);
        }
        priv.tiles = built;
        for (const id in built)
            built[id].parent = built[id].controlGroup === "levels" ? levels : grid;
    }

    onProviderChanged: {
        if (priv.completed)
            root.rebuild();
    }
    onTileIdsChanged: {
        if (priv.completed)
            root.rebuild();
    }
    Component.onCompleted: {
        priv.completed = true;
        root.rebuild();
    }

    // The main page waits at the left while a page is open, and a page comes in
    // from the right.
    Flickable {
        id: scroller
        objectName: "control-center-scroller"
        width: parent.width
        height: parent.height
        x: root._onMain ? 0 : -Design.Metrics.space48
        opacity: root._onMain ? 1 : 0
        contentWidth: width
        contentHeight: main.implicitHeight + 2 * root._pad
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height + 1
        visible: root._onMain
        // On a screen with no room for the whole panel, the message can be out of the view.
        // It comes into view one time, and then the user can scroll away.
        property bool waitsForRefusal: false
        function showRefusal(): void {
            const message = root.growsUp ? refusalAbove : refusalBelow;
            // The layout makes room for the message later than its text changes.
            const next = Array.from(main.visibleChildren).find(item => item !== message && item.height > 0);
            const isPlaced = root.growsUp ? !next || next.y >= message.y + message.height : message.y + message.height === main.implicitHeight;
            const hasRoom = message.height > 0 && message.height === message.implicitHeight && isPlaced;
            if (!scroller.waitsForRefusal || !hasRoom)
                return;
            scroller.waitsForRefusal = false;
            if (scroller.interactive)
                scroller.contentY = root.growsUp ? 0 : scroller.contentHeight - scroller.height;
        }
        Behavior on x {
            enabled: root._onMain
            Design.FlowSpring {}
        }
        Behavior on opacity {
            enabled: root._onMain
            Design.Fade {}
        }
        // The bar is in the margin of the panel, so it covers no tile.
        Basic.ScrollBar.vertical: Basic.ScrollBar {
            width: root._pad - Design.Metrics.space2
            padding: Design.Metrics.space2
            policy: scroller.interactive ? Basic.ScrollBar.AlwaysOn : Basic.ScrollBar.AlwaysOff
        }
        ColumnLayout {
            id: main
            objectName: "control-center-main"
            x: root._pad
            y: root._pad
            width: Math.max(0, scroller.width - 2 * root._pad)
            spacing: Design.Metrics.gap
            onImplicitHeightChanged: Qt.callLater(scroller.showRefusal)
            Refusal {
                id: refusalAbove
                objectName: "quickSettingsRefusalAbove"
                isHere: root.growsUp
            }
            // The tiles of the registry, then the settings of the shell.
            GridLayout {
                id: grid
                objectName: "connectionsGrid"
                Layout.fillWidth: true
                visible: children.length > 0
                columns: 2
                uniformCellWidths: true
                columnSpacing: Design.Metrics.gap
                rowSpacing: Design.Metrics.gap
            }
            GridLayout {
                objectName: "servicesGrid"
                Layout.fillWidth: true
                columns: 2
                uniformCellWidths: true
                columnSpacing: Design.Metrics.gap
                rowSpacing: Design.Metrics.gap
                Repeater {
                    id: services

                    // The number only: a new state must not make the tiles again.
                    model: root.serviceItems.length
                    delegate: Tile {
                        required property int index
                        readonly property var service: root.serviceItems[index]
                        objectName: "quickSettings-" + service.id
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        // A last tile with no pair fills its row.
                        Layout.columnSpan: index === services.count - 1 && index % 2 === 0 ? 2 : 1
                        label: service.title
                        value: service.value ?? ""
                        sublabel: service.summary ?? ""
                        iconName: service.icon
                        active: service.selected
                        available: service.available
                        detailPanelId: service.page
                        opensDetails: !service.toggle
                        onToggled: root.activateService(service)
                        onDetailRequested: root.requestPage(service.page)
                    }
                }
            }
            TrackCard {
                objectName: "quickSettingsTrack"
                Layout.fillWidth: true
                player: root.mediaPlayer
            }
            ColumnLayout {
                id: levels
                objectName: "levelsGrid"
                Layout.fillWidth: true
                visible: children.length > 0
                spacing: Design.Metrics.gap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Design.Metrics.space4
                Design.ListRow {
                    objectName: "quickSettingsBattery"
                    Layout.fillWidth: true
                    visible: root.batteryAvailable
                    icon: root.batteryCharging ? "batteryCharging" : "battery"
                    text: root.batterySummary
                    value: root.batteryTime
                    onClicked: root.requestPage("battery")
                    // The row says its text only.
                    Component.onCompleted: {
                        const button = children[0];
                        button.Accessible.name = i18n("Battery");
                        button.Accessible.description = Qt.binding(() => [root.batterySummary, root.batteryCharging ? i18n("Charging") : "", root.batteryTime].filter(part => part !== "").join(", "));
                    }
                }
                // With no battery the row has only the settings, so they get a
                // name.
                Design.ListRow {
                    objectName: "quickSettingsAppearanceRow"
                    Layout.fillWidth: true
                    visible: !root.batteryAvailable
                    icon: "tune"
                    text: i18n("Appearance")
                    onClicked: root.panelRequested("appearance")
                }
                Design.IconButton {
                    objectName: "quickSettingsAppearance"
                    visible: root.batteryAvailable
                    iconName: "tune"
                    text: i18n("Appearance")
                    onClicked: root.panelRequested("appearance")
                }
            }
            Refusal {
                id: refusalBelow
                objectName: "quickSettingsRefusal"
                isHere: !root.growsUp
            }
        }
    }

    DetailPanel {
        id: detail

        anchors.fill: parent
        anchors.margins: root._pad
        tileId: priv.detailTileId
        open: priv.detailTileId !== "" && priv.detailPanelId === ""
        // Fed from the tile being drilled into. Without these the panel
        // opened blank and untitled over a hidden grid, which is a dead end
        // the user has to back out of.
        title: root._detailTile ? (root._detailTile.detailTitle ?? "") : ""
        contentComponent: root._detailTile ? (root._detailTile.detailContent ?? null) : null
        onDismissed: reason => root.closeDetail(reason)
    }

    Loader {
        id: detailLoader
        objectName: "quickDetailLoader"
        width: parent.width
        height: parent.height
        active: priv.detailPanelId !== ""
        x: active ? 0 : Design.Metrics.space48
        opacity: active ? 1 : 0
        Behavior on x {
            enabled: detailLoader.active
            Design.FlowSpring {}
        }
        Behavior on opacity {
            enabled: detailLoader.active
            Design.Fade {}
        }
        sourceComponent: root.detailPanels[priv.detailPanelId] ?? null
        onLoaded: {
            item.embedded = true;
            item.railT = Qt.binding(() => root.railT);
            item.forceActiveFocus();
        }
    }
    Connections {
        target: detailLoader.status === Loader.Ready ? detailLoader.item : null
        ignoreUnknownSignals: true
        function onBackRequested(): void {
            // A page that gives the reason of its back request gives the
            // focus back with it. Otherwise the focus goes back as it was.
            root.closeDetail(detailLoader.item.backReason);
        }
        function onCloseRequested(): void {
            root.closeDetail();
            root.closeRequested();
        }
        function onPanelRequested(panelId: string): void {
            if (!root.openPanel(panelId))
                root.panelRequested(panelId);
        }
    }
}
