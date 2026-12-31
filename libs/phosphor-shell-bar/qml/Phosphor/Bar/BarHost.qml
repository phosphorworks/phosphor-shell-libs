// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Floating bar and unified one-drawer host built on Phosphor.Design ShellBody.
//
// Every bar-anchored panel (quick settings, calendar, media, tray, system
// stats, notifications, power, launcher, overflow widgets and placement map)
// opens inside this single ShellBody drawer. Switching from one chip to another
// moves and resizes the same drawer smoothly without closing or creating
// another Wayland surface.
//
// The transient panels (the OSD and the arrival toast) use the same drawer.
// While the band is covered, they show on a surface of their own instead,
// TransientSurface, and the bar does not change.

import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets
import Phosphor.Shell
import Phosphor.Shell as Shell

PanelWindow {
    id: panel

    focus: true
    edge: Appearance.bottom ? PanelWindow.Bottom : PanelWindow.Top
    panelLayer: PanelWindow.LayerTop
    // The band rests on the Top layer, under fullscreen windows. A drawer that
    // the user opened is one shape with the band, so the surface moves to the
    // Overlay layer while such a drawer is open or still closing. It keeps its
    // exclusive zone, so no window moves. A transient panel never raises the
    // band: over a fullscreen window it shows alone, on its own surface.
    raised: panel._bodyKind === 2 || (panel._userBodyLast && panel._bodyKind === 0 && shellBody.drawerHeight > 0.5)
    // Reserve the floating band and its inset, keeping tiled windows clear.
    thickness: Tokens.bar_thickness
    alignment: PanelWindow.Fill
    keyboardFocus: {
        if (panel.mapPaneOpen || panel._overflowOpen)
            return PanelWindow.Exclusive;
        // Each change of this value goes to the compositor at once. Read the
        // spec itself: the properties made from it change one after the other,
        // and an OSD would take the keyboard for a moment.
        const spec = panel.drawerSpec;
        const id = spec ? String(spec.id || "") : panel.drawerId;
        const content = spec ? spec.content : panel.drawerContent;
        if (id === "" || !content)
            return PanelWindow.None;
        if (spec ? spec.keyboard ?? true : panel.drawerKeyboard)
            return PanelWindow.Exclusive;
        if (spec ? (spec.interactive ?? true) && (spec.dismissOnOutsideClick ?? true) : panel.drawerInteractive && panel.drawerDismissOnOutsideClick)
            return PanelWindow.OnDemand;
        return PanelWindow.None;
    }

    // ─── Unified One-Drawer API ─────────────────────────────────────────
    // Preferred atomic update surface:
    //   { id, anchor, content, props, interactive, keyboard, dismissOnOutsideClick, transient, revision }
    // `transient` marks a panel that comes and goes with no action of the user:
    // an OSD or an arrival toast.
    // Updating drawerSpec swaps id, content, and props in one pass so
    // chip-to-chip switches instantiate the new panel exactly once.
    property var drawerSpec: null

    property bool drawerFused: Appearance.drawerFused
    property string drawerId: ""
    property string drawerAnchor: ""
    property Component drawerContent: null
    property var drawerProps: ({})
    property bool drawerInteractive: true
    property bool drawerKeyboard: true
    property bool drawerDismissOnOutsideClick: true
    property bool drawerTransient: false
    property int drawerRevision: 0

    readonly property string _effDrawerId: panel.drawerSpec ? String(panel.drawerSpec.id || "") : panel.drawerId
    readonly property string _effDrawerAnchor: panel.drawerSpec ? String(panel.drawerSpec.anchor || panel.drawerSpec.id || "") : panel.drawerAnchor
    readonly property Component _effDrawerContent: panel.drawerSpec ? (panel.drawerSpec.content ?? null) : panel.drawerContent
    readonly property var _effDrawerProps: panel.drawerSpec ? (panel.drawerSpec.props ?? ({})) : panel.drawerProps
    readonly property bool _effDrawerInteractive: panel.drawerSpec ? (panel.drawerSpec.interactive !== undefined ? panel.drawerSpec.interactive : true) : panel.drawerInteractive
    readonly property bool _effDrawerKeyboard: panel.drawerSpec ? (panel.drawerSpec.keyboard !== undefined ? panel.drawerSpec.keyboard : true) : panel.drawerKeyboard
    readonly property bool _effDrawerDismissOnOutsideClick: panel.drawerSpec ? (panel.drawerSpec.dismissOnOutsideClick !== undefined ? panel.drawerSpec.dismissOnOutsideClick : true) : panel.drawerDismissOnOutsideClick

    // ─── Transient panels ───────────────────────────────────────────────
    // The TransientSurface of this output. It sets this property itself. With
    // no such surface, the drawer of the bar shows the transient panels.
    property PanelWindow transientSurface: null
    // A window covers the band now, for example a fullscreen window. A host
    // sets it. The bar then leaves the whole transient panel to its surface.
    property bool covered: false
    // A transient panel is open on its own surface.
    readonly property bool transientApart: panel._bodyKind === 1 && panel._apartReady
    readonly property bool _apartReady: panel.transientSurface !== null && panel.covered
    onTransientApartChanged: panel._syncMountedDrawer()
    readonly property bool transientInteractive: panel._effDrawerInteractive
    // The drawer, for TransientSurface: the rectangle at the end of the motion,
    // the chip and the content size.
    readonly property rect drawerRect: panel._drawerScreenRect
    readonly property Item drawerSourceItem: panel._drawerSourceItem
    readonly property real drawerContentWidth: panel._drawerContentWidth
    readonly property real drawerContentHeight: panel._drawerContentHeight

    signal drawerCloseRequested
    signal hiddenWidgetActivated(string widgetId)

    readonly property bool narrow: panel.width > 0 && panel.width < 760

    // ─── Legacy Pane API (kept for compatibility and tests) ─────────────
    property Component paneContent: null
    property bool paneOpen: false
    property bool paneExternal: false
    property string paneAnchor: "controlcenter"
    property int paneWidth: 380
    property int paneDepth: 460

    // ─── The map pane (the bar's own) ───────────────────────────────────
    signal overviewRequested
    // False hides the button of the overview, for a compositor that has none.
    property bool overviewAvailable: true
    property bool mapPaneOpen: false
    function closeMapPane(restoreFocus: bool): void {
        const windows = panel.placementMap ? (panel.placementMap.windows ?? []) : [];
        const previous = windows.find(window => window.focused);
        panel.mapPaneOpen = false;
        if (restoreFocus && previous)
            panel.placementMap.activateNavigationWindow(previous.windowId);
    }

    property bool _overflowOpen: false
    // The region whose hidden widgets the overflow menu shows.
    property BarRegion _overflowRegion: rightSlot

    function _toggleOverflow(region: BarRegion): void {
        if (panel._overflowOpen && panel._overflowRegion === region) {
            panel._overflowOpen = false;
            return;
        }
        if (panel._effDrawerId !== "")
            panel.drawerCloseRequested();
        if (panel.mapPaneOpen)
            panel.mapPaneOpen = false;
        panel._overflowRegion = region;
        panel._overflowOpen = true;
    }

    function _closeEmptyOverflow(region: BarRegion): void {
        if (panel._overflowRegion === region && region.menuIds.length === 0)
            panel._overflowOpen = false;
    }

    // The chip that a drawer of a widget opens from: the cell of the widget, or
    // the More chip of its region while the widget does not fit.
    function _sourceFor(id: string): Item {
        const region = panel._hidingRegion(id);
        return region ? region.moreChip : panel._cellFor(id);
    }

    // The region that hides this widget, or null.
    function _hidingRegion(id: string): BarRegion {
        for (const region of [leftSlot, centerSlot, rightSlot]) {
            if (region.menuIds.includes(id))
                return region;
        }
        return null;
    }

    function _activateHidden(id: string, pointer: bool): void {
        panel._overflowOpen = false;
        panel.hiddenWidgetActivated(id);
        // The map pane has the workspaces too.
        if (id === "placementmap" || id === "workspaces") {
            panel._openMap(false);
            return;
        }
        // The widget of this bar, not the first one with this id: another
        // screen can have the same widget.
        const widget = panel._cellFor(id)?.widget;
        if (typeof widget?.activated !== "function")
            return;
        if (widget.pointerRelayed !== undefined)
            widget.pointerRelayed = pointer;
        // The panel of the tray or of the status chip shows a focus ring after a key.
        if (widget.openReason !== undefined)
            widget.openReason = pointer ? Qt.OtherFocusReason : Qt.TabFocusReason;
        widget.activated();
        if (widget.pointerRelayed !== undefined)
            widget.pointerRelayed = false;
    }

    function _openMap(menu: bool): void {
        if (panel.paneOpen)
            return;
        if (panel.mapPaneOpen && !menu) {
            panel.closeMapPane(true);
            return;
        }
        if (panel._effDrawerId !== "")
            panel.drawerCloseRequested();
        panel._overflowOpen = false;
        panel.mapPaneMenuFocused = menu;
        panel.mapPaneOpen = true;
    }
    // True while a body that the bar owns shows: the overflow menu or the map.
    // A new drawer closes it.
    readonly property bool ownBodyOpen: panel._overflowOpen || panel.mapPaneOpen

    function closeAnyDrawer(): void {
        if (panel._overflowOpen)
            panel._overflowOpen = false;
        if (panel.mapPaneOpen)
            panel.closeMapPane(false);
        if (panel._effDrawerId !== "")
            panel.drawerCloseRequested();
    }

    function _focusDrawer(): void {
        if (panel.keyboardFocus === PanelWindow.None)
            return;
        if (panel._hasDrawer && panel._mountedDrawerItem && panel._effDrawerKeyboard) {
            panel._mountedDrawerItem.forceActiveFocus();
        } else if (panel._overflowOpen || panel.mapPaneOpen) {
            panel.forceActiveFocus();
        }
    }

    Connections {
        target: panel.Window.window
        function onActiveChanged(): void {
            if (!panel.Window.window)
                return;
            if (panel.Window.window.active) {
                if (panel._shellBodyOpen)
                    Qt.callLater(panel._focusDrawer);
                return;
            }
            if (panel.mapPaneOpen)
                panel.mapPaneOpen = false;
            if (panel._overflowOpen)
                panel._overflowOpen = false;
            if (panel._hasDrawer && panel._effDrawerDismissOnOutsideClick)
                panel.drawerCloseRequested();
        }
    }

    property bool mapPaneMenuFocused: false
    property int mapPaneWidth: 640
    readonly property rect mapBlurRect: panel._bodyOpenHere ? panel._drawerScreenRect : Qt.rect(0, 0, 0, 0)

    readonly property bool _hasDrawer: panel._effDrawerId !== "" && panel._effDrawerContent !== null
    // The drawer closes with an animation. The menu of a text field in it closes at once.
    on_HasDrawerChanged: if (!panel._hasDrawer && panel._mountedDrawerItem)
        Design.TextMenus.closeIn(panel._mountedDrawerItem)
    readonly property bool _paneOpenEff: panel.paneOpen || panel.mapPaneOpen
    readonly property bool _paneExternalEff: panel.mapPaneOpen ? false : panel.paneExternal
    readonly property string _paneAnchorEff: panel.mapPaneOpen ? "placementmap" : panel.paneAnchor
    readonly property int _paneWidthEff: panel._mapPaneDisplayed ? panel.mapPaneWidth : panel.paneWidth
    readonly property bool _inlinePaneOpen: panel._paneOpenEff && !panel._paneExternalEff
    // What shows now: 0 for nothing, 1 for a transient panel, and 2 for a body
    // that the user opened (a drawer, the overflow menu or the map). One binding
    // reads all of the inputs, so no wrong value shows between two of them.
    readonly property int _bodyKind: {
        if (panel._overflowOpen || panel.mapPaneOpen || (panel.paneOpen && !panel.paneExternal))
            return 2;
        const spec = panel.drawerSpec;
        if (spec)
            return String(spec.id || "") === "" || !spec.content ? 0 : spec.transient === true ? 1 : 2;
        return panel.drawerId === "" || panel.drawerContent === null ? 0 : panel.drawerTransient ? 1 : 2;
    }
    readonly property bool _shellBodyOpen: panel._bodyKind !== 0
    // Read by BarTip.
    readonly property bool barBodyOpen: panel._bodyKind === 2
    // The bar draws the body that shows now.
    readonly property bool _bodyOpenHere: panel._bodyKind === 2 || (panel._bodyKind === 1 && !panel._apartReady)
    // The user opened the last body, so the band stays raised until it has closed.
    property bool _userBodyLast: false
    on_BodyKindChanged: {
        if (panel._bodyKind !== 0)
            panel._userBodyLast = panel._bodyKind === 2;
    }

    function _cellFor(id: string): Item {
        void leftSlot.mountedCount;
        void centerSlot.mountedCount;
        void rightSlot.mountedCount;
        if (!id)
            return null;
        return leftSlot.cellFor(id) || centerSlot.cellFor(id) || rightSlot.cellFor(id);
    }

    readonly property Item _mapWidget: {
        const c = panel._cellFor("placementmap");
        return c && c.widget ? c.widget : null;
    }

    function requestOverview(): void {
        if (panel.mapPaneOpen)
            panel.mapPaneOpen = false;
        panel.overviewRequested();
    }

    property QtObject _barRegistry: typeof BarRegistry !== "undefined" ? BarRegistry : null
    readonly property string _activePanelId: panel._hasDrawer ? panel._effDrawerId : (panel._panelOpenHere && panel._barRegistry ? panel._barRegistry.openPanelId : "")

    Binding {
        target: panel._cellFor("clock")?.widget ?? null
        property: "expanded"
        value: panel._activePanelId === "clock"
        when: target !== null && target.expanded !== undefined
    }
    Binding {
        target: panel._cellFor("launcher")?.widget ?? null
        property: "expanded"
        value: panel._activePanelId === "launcher"
        when: target !== null && target.expanded !== undefined
    }
    Binding {
        target: panel._cellFor("media")?.widget ?? null
        property: "expanded"
        value: panel._activePanelId === "media"
        when: target !== null && target.expanded !== undefined
    }
    Binding {
        target: panel._cellFor("tray")?.widget ?? null
        property: "expanded"
        value: panel._activePanelId === "tray"
        when: target !== null && target.expanded !== undefined
    }
    Binding {
        target: panel._cellFor("systemmetrics")?.widget ?? null
        property: "expanded"
        value: panel._activePanelId === "systemmetrics"
        when: target !== null && target.expanded !== undefined
    }
    Binding {
        target: panel._cellFor("notification")?.widget ?? null
        property: "expanded"
        value: panel._activePanelId === "notification"
        when: target !== null && target.expanded !== undefined
    }
    Binding {
        target: panel._cellFor("power")?.widget ?? null
        property: "expanded"
        value: panel._activePanelId === "power"
        when: target !== null && target.expanded !== undefined
    }
    // Where the bell of the notification chip is. StatusGlyphs.chipIcons() tells the values.
    readonly property string _bellNow: {
        const cell = panel._cellFor("notification");
        return !cell?.widget ? "none" : cell.shown ? "shown" : "crowded";
    }
    // `_bellNow` after the layout of the bar. The status chip follows it, and a binding would change
    // that chip while the layout runs.
    property string _bell: "shown"
    on_BellNowChanged: Qt.callLater(panel._followBell)
    readonly property Item _statusChip: panel._cellFor("controlcenter")?.widget ?? null
    on_StatusChipChanged: Qt.callLater(panel._followBell)
    Component.onCompleted: Qt.callLater(panel._followBell)

    function _followBell(): void {
        panel._bell = panel._bellNow;
        if (panel._statusChip && panel._statusChip.bell !== undefined)
            panel._statusChip.bell = panel._bell;
    }

    Binding {
        target: panel._cellFor("controlcenter")?.widget ?? null
        property: "quickSettingsOpen"
        value: panel._activePanelId === "controlcenter" && (panel._hasDrawer || panel._panelOpenHere)
        when: target !== null && target.quickSettingsOpen !== undefined
    }
    Binding {
        target: panel._cellFor("appstrip")?.widget ?? null
        property: "openAppId"
        value: panel._activePanelId === "appstrip-windows" ? String(panel._effDrawerProps?.appId || panel._effDrawerProps?.app?.id || "") : ""
        when: target !== null && ("openAppId" in target)
    }
    Binding {
        target: panel._cellFor("appstrip")?.widget ?? null
        property: "moreOpen"
        value: panel._activePanelId === "appstrip-more"
        when: target !== null && ("moreOpen" in target)
    }

    Connections {
        target: panel._mapWidget

        function onExpandRequested(menu: bool): void {
            panel._openMap(menu);
        }
    }

    Binding {
        target: panel._mapWidget
        property: "expanded"
        value: panel.mapPaneOpen
        when: panel._mapWidget !== null && panel._mapWidget.expanded !== undefined
    }

    // Geometry anchor for compositor blur behind the bar band.
    readonly property Item bandItem: bandAnchor
    property Component decoration: null
    readonly property rect bandRect: shellBody.bar

    readonly property rect paneScreenRect: {
        void panel._mapEpoch;
        if (!panel._paneExternalEff || !panel._paneOpenEff || panel._paneCellId === "" || !panel.placementMap)
            return Qt.rect(0, 0, 0, 0);
        return panel.placementMap.cellRect(panel._paneCellId);
    }
    property string _paneCellId: ""
    property string _focusAtOpen: ""
    property int _mapEpoch: 0

    function _recaptureFocusLatch(): void {
        panel._paneCellId = "";
        panel._focusAtOpen = panel._paneOpenEff && panel.placementMap ? panel.placementMap.focusedCellId() : "";
    }

    on_PaneOpenEffChanged: panel._recaptureFocusLatch()
    onPaneOpenChanged: {
        if (panel.paneOpen) {
            panel.mapPaneOpen = false;
            panel._overflowOpen = false;
            panel._syncMountedDrawer();
        }
        panel._recaptureFocusLatch();
    }
    onMapPaneOpenChanged: {
        if (panel.mapPaneOpen)
            panel._syncMountedDrawer();
    }
    on_OverflowOpenChanged: {
        if (panel._overflowOpen) {
            panel._syncMountedDrawer();
            Qt.callLater(panel._focusDrawer);
        }
    }
    onPaneExternalChanged: panel._recaptureFocusLatch()

    onDrawerSpecChanged: {
        if (panel.drawerSpec && panel.drawerSpec.id) {
            panel._overflowOpen = false;
            if (panel.mapPaneOpen)
                panel.mapPaneOpen = false;
        }
        panel._syncMountedDrawer();
    }
    onDrawerIdChanged: {
        if (panel.drawerSpec)
            return;
        if (panel.drawerId !== "") {
            panel._overflowOpen = false;
            if (panel.mapPaneOpen)
                panel.mapPaneOpen = false;
        }
        panel._syncMountedDrawer();
    }
    onDrawerContentChanged: {
        if (!panel.drawerSpec)
            panel._syncMountedDrawer();
    }
    onDrawerPropsChanged: {
        if (panel.drawerSpec)
            return;
        if (!panel._mountedDrawerItem && panel.drawerId !== "" && panel.drawerContent)
            panel._syncMountedDrawer();
        else
            panel._applyDrawerProps();
    }
    onDrawerRevisionChanged: {
        if (!panel.drawerSpec)
            panel._applyDrawerProps();
    }

    Connections {
        target: panel.placementMap

        function onChanged(): void {
            panel._mapEpoch++;
            if (!panel._paneOpenEff || !panel._paneExternalEff || panel._paneCellId !== "")
                return;
            const focused = panel.placementMap.focusedCellId();
            if (focused !== "" && focused !== panel._focusAtOpen)
                panel._paneCellId = focused;
        }
    }

    // Reserve the full screen depth beyond the bar so no drawer is clipped and
    // outside-click dismissal covers the whole output. Costs nothing while
    // closed because explicit inputRegion restricts hit-testing to bandRect.
    readonly property int _usablePaneDepth: {
        const available = (panel.screen ? panel.screen.geometry.height : 0) - Tokens.bar_thickness;
        return available > 0 ? available : Math.max(panel.paneDepth, 720);
    }
    property int paneReserve: panel._usablePaneDepth

    signal paneClosed

    property real _paneProgress: panel._paneOpenEff ? 1 : 0
    readonly property bool _panelOpenHere: panel._barRegistry !== null && panel._barRegistry.openPanelId !== "" && panel._barRegistry.openPanelAnchorX >= 0 && (panel._barRegistry.openPanelScreen === "" || !panel.screen || panel._barRegistry.openPanelScreen === panel.screen.name)

    Behavior on _paneProgress {
        NumberAnimation {
            duration: panel._paneOpenEff ? Motion.duration_reveal + Motion.duration_enter_content : Motion.duration_dismiss + 250
            easing: panel._paneOpenEff ? Motion.reveal : Motion.release
            onFinished: {
                if (!panel._paneOpenEff)
                    panel.paneClosed();
            }
        }
    }

    shadowSize: panel.paneReserve

    // Keep all configured widgets mounted so each BarRegion can fold the
    // widgets that do not fit into its More chip. Narrow mode hides only
    // text labels.
    readonly property string _leftGroupsJson: JSON.stringify(Appearance.settings.barLayout.left.filter(group => group.length))
    readonly property string _centerGroupsJson: JSON.stringify(Appearance.settings.barLayout.center.filter(group => group.length))
    readonly property string _rightGroupsJson: JSON.stringify(Appearance.settings.barLayout.right.filter(group => group.length))
    property var leftGroups: JSON.parse(_leftGroupsJson)
    property var centerGroups: JSON.parse(_centerGroupsJson)
    property var rightGroups: JSON.parse(_rightGroupsJson)

    readonly property var placementMap: panel.screen ? PlacementMap.forScreen(panel.screen.name) : null
    readonly property Item _anchorCell: panel._cellFor(panel._paneAnchorEff)

    // Reads the place of an item and of each item around it, so that a binding runs again when one of
    // them moves. The item can be deep inside a widget, such as an icon of the tray.
    function _trackCell(c: Item): void {
        void panel.width;
        for (let item = c; item && item !== shellBody; item = item.parent) {
            void item.x;
            void item.width;
        }
    }

    readonly property rect paneAnchorRect: {
        const c = panel._anchorCell;
        panel._trackCell(c);
        if (!c || c.width <= 0)
            return Qt.rect(0, 0, 0, 0);
        const p = c.mapToItem(shellBody, 0, 0);
        return Qt.rect(p.x, p.y, c.width, c.height);
    }

    readonly property bool _mapPaneDisplayed: mapContent.showing

    // Source chip for ShellBody: switches smoothly when active chip changes.
    readonly property Item _drawerSourceItem: {
        if (panel._overflowOpen)
            return panel._overflowRegion.moreChip;
        if (panel.mapPaneOpen)
            return panel._sourceFor("placementmap") || bandAnchor;
        if (panel._hasDrawer) {
            const targetId = panel._effDrawerAnchor !== "" ? panel._effDrawerAnchor : panel._effDrawerId;
            const c = panel._sourceFor(targetId);
            if (c && c.visible && c.width > 0) {
                if (c.widget?.requestAnchor?.visible)
                    return c.widget.requestAnchor;
                return c;
            }
            return panel._sourceFor("controlcenter") || bandAnchor;
        }
        if (panel._inlinePaneOpen)
            return panel._sourceFor(panel._paneAnchorEff) || bandAnchor;
        return panel._lastDrawerSource || panel._sourceFor("controlcenter") || bandAnchor;
    }
    property Item _lastDrawerSource: null
    on_DrawerSourceItemChanged: {
        if (panel._shellBodyOpen && panel._drawerSourceItem)
            panel._lastDrawerSource = panel._drawerSourceItem;
    }

    // Mounted drawer item lifecycle (supports required properties on panels).
    property Item _mountedDrawerItem: null
    property string _mountedDrawerId: ""
    property Component _mountedDrawerComp: null
    property real _latchedWidth: 0
    property real _latchedHeight: 0

    function _destroyMountedDrawer(): void {
        if (panel._mountedDrawerItem) {
            const old = panel._mountedDrawerItem;
            panel._mountedDrawerItem = null;
            old.visible = false;
            old.destroy();
        }
        panel._mountedDrawerId = "";
        panel._mountedDrawerComp = null;
    }

    function _currentDrawerId(): string {
        return panel.drawerSpec ? String(panel.drawerSpec.id || "") : panel.drawerId;
    }

    function _currentDrawerContent(): Component {
        return panel.drawerSpec ? (panel.drawerSpec.content ?? null) : panel.drawerContent;
    }

    function _currentDrawerProps(): var {
        return panel.drawerSpec ? (panel.drawerSpec.props ?? ({})) : panel.drawerProps;
    }

    function _applyDrawerProps(): void {
        const item = panel._mountedDrawerItem;
        const props = panel._currentDrawerProps();
        if (!item || !props)
            return;
        for (const key in props) {
            if (item[key] !== undefined)
                item[key] = props[key];
        }
    }

    // The height of the open or closing drawer, on the surface that draws it.
    readonly property real _bodyHeight: Math.max(shellBody.drawerHeight, panel.transientSurface ? panel.transientSurface.bodyHeight : 0)
    property bool _bodyWasOpen: false
    on_BodyHeightChanged: {
        const nowOpen = panel._bodyHeight > 0.5;
        if (nowOpen && !panel._bodyWasOpen)
            Qt.callLater(panel._focusDrawer);
        panel._bodyWasOpen = nowOpen;
        // The inputs themselves, because _hasDrawer can still have its old value here.
        if ((panel._currentDrawerId() === "" || !panel._currentDrawerContent()) && !nowOpen && panel._mountedDrawerItem)
            panel._destroyMountedDrawer();
    }
    onTransientSurfaceChanged: panel._syncMountedDrawer()

    function _placeDrawerItem(item: Item, itemHost: Item): void {
        item.parent = itemHost;
        item.width = Qt.binding(() => itemHost.width);
        item.height = Qt.binding(() => itemHost.height);
    }

    function _syncMountedDrawer(): void {
        const id = panel._currentDrawerId();
        const comp = panel._currentDrawerContent();
        if (id === "" || !comp) {
            // Destroy immediately if the drawer is already closed or another
            // built-in view (overflow, map, legacy pane) took over the surface.
            if (panel._bodyHeight <= 0.5 || panel._overflowOpen || panel.mapPaneOpen || panel.paneOpen)
                panel._destroyMountedDrawer();
            return;
        }
        const isTransient = panel.drawerSpec ? panel.drawerSpec.transient === true : panel.drawerTransient;
        const itemHost = isTransient && panel.covered && panel.transientSurface ? panel.transientSurface.contentHost : drawerItemHost;
        if (panel._mountedDrawerItem && panel._mountedDrawerId === id && panel._mountedDrawerComp === comp) {
            if (panel._mountedDrawerItem.parent !== itemHost)
                panel._placeDrawerItem(panel._mountedDrawerItem, itemHost);
            panel._applyDrawerProps();
            return;
        }
        panel._destroyMountedDrawer();
        const rawProps = panel._currentDrawerProps();
        const props = rawProps ? Object.assign({}, rawProps) : {};
        const created = comp.createObject(itemHost, props);
        if (!created) {
            console.warn("BarHost: failed to create drawer content for", id, comp.errorString());
            return;
        }
        if (created.inDrawer !== undefined)
            created.inDrawer = true;
        if (created.bell !== undefined)
            created.bell = Qt.binding(() => panel._bell);
        panel._placeDrawerItem(created, itemHost);
        if (created.closeRequested && typeof created.closeRequested.connect === "function")
            created.closeRequested.connect(panel.drawerCloseRequested);
        panel._mountedDrawerItem = created;
        panel._mountedDrawerId = id;
        panel._mountedDrawerComp = comp;
        if (panel._bodyHeight > 0.5)
            Qt.callLater(panel._focusDrawer);
    }

    readonly property real _rawDrawerW: {
        if (panel._overflowOpen)
            return overflowList.width;
        if (panel.mapPaneOpen || panel._mapPaneDisplayed)
            return panel.mapPaneWidth;
        if (panel._hasDrawer && panel._mountedDrawerItem) {
            const w = panel._mountedDrawerItem.implicitWidth > 0 ? panel._mountedDrawerItem.implicitWidth : panel._mountedDrawerItem.width;
            return w > 0 ? w : panel.paneWidth;
        }
        if (panel._inlinePaneOpen)
            return panel.paneWidth;
        return panel._latchedWidth;
    }
    readonly property real _rawDrawerH: {
        if (panel._overflowOpen)
            return overflowList.implicitHeight;
        if (panel.mapPaneOpen || panel._mapPaneDisplayed)
            return mapContent.item && mapContent.item.implicitHeight > 0 ? mapContent.item.implicitHeight : 360;
        if (panel._hasDrawer && panel._mountedDrawerItem) {
            const h = panel._mountedDrawerItem.implicitHeight > 0 ? panel._mountedDrawerItem.implicitHeight : panel._mountedDrawerItem.height;
            return h > 0 ? h : 200;
        }
        if (panel._inlinePaneOpen)
            return Math.min(panel.paneDepth, panel._usablePaneDepth);
        return panel._latchedHeight;
    }
    readonly property real _drawerContentWidth: {
        const cap = Math.max(120, panel.width - 2 * Design.Metrics.pad);
        return panel._rawDrawerW > 0 ? Math.min(panel._rawDrawerW, cap) : 0;
    }
    readonly property real _drawerContentHeight: {
        const cap = Math.max(80, panel._usablePaneDepth - Design.Metrics.surfaceGap - Design.Metrics.pad);
        return panel._rawDrawerH > 0 ? Math.min(panel._rawDrawerH, cap) : 0;
    }

    on_DrawerContentWidthChanged: {
        if (panel._shellBodyOpen && panel._drawerContentWidth > 0)
            panel._latchedWidth = panel._drawerContentWidth;
    }
    on_DrawerContentHeightChanged: {
        if (panel._shellBodyOpen && panel._drawerContentHeight > 0)
            panel._latchedHeight = panel._drawerContentHeight;
    }

    readonly property rect _drawerScreenRect: {
        const b = shellBody.bar;
        if (!panel._shellBodyOpen || panel._drawerContentWidth <= 0 || panel._drawerContentHeight <= 0)
            return Qt.rect(0, 0, 0, 0);
        const gap = panel.drawerFused ? 0 : Design.Metrics.surfaceGap;
        const src = panel._drawerSourceItem;
        panel._trackCell(src);
        const srcCenter = src ? shellBody.mapFromItem(src, src.width / 2, 0).x : panel.width / 2;
        const w = panel._drawerContentWidth;
        const h = panel._drawerContentHeight;
        const least = panel.drawerFused ? b.x + 30 : Design.Metrics.pad;
        const most = panel.drawerFused ? b.x + b.width - 30 - w : panel.width - Design.Metrics.pad - w;
        const x = most < least ? (panel.width - w) / 2 : Math.max(least, Math.min(most, srcCenter - w / 2));
        const y = Appearance.bottom ? b.y - gap - h : b.y + b.height + gap;
        return Qt.rect(Math.round(x), Math.round(y), Math.round(w), Math.round(h));
    }
    // An open drawer goes with its chip when the other widgets move it.
    on_DrawerScreenRectChanged: Qt.callLater(shellBody.follow)

    // Input region (replaces PanelWindow's interactiveThickness band directly):
    // - Closed, or a transient panel on its own surface: only the bar band
    //   accepts clicks.
    // - Transient panel in the drawer: the band and, for a toast, its card
    //   accept clicks.
    // - User-opened drawer: full output surface so clicking anywhere outside
    //   dismisses the drawer cleanly.
    inputRegion: {
        if (!panel._shellBodyOpen)
            return [panel.bandRect];
        if (panel.transientApart || (panel._hasDrawer && !panel._effDrawerInteractive))
            return [panel.bandRect];
        if (panel._hasDrawer && !panel._effDrawerDismissOnOutsideClick) {
            const r = panel._drawerScreenRect;
            return r.width > 0 && r.height > 0 ? [panel.bandRect, r] : [panel.bandRect];
        }
        return [Qt.rect(0, 0, panel.width, panel.height)];
    }

    function _pointInRect(p: point, r: rect): bool {
        return r.width > 0 && r.height > 0 && p.x >= r.x && p.x <= r.x + r.width && p.y >= r.y && p.y <= r.y + r.height;
    }

    // Transparent dismiss backdrop behind ShellBody for outside clicks.
    // Guards against taps inside the bar band or open drawer bounds.
    Item {
        id: dismissBackdrop

        objectName: "drawerDismissBackdrop"
        anchors.fill: parent
        visible: panel._shellBodyOpen && (!panel._hasDrawer || (panel._effDrawerInteractive && panel._effDrawerDismissOnOutsideClick))

        TapHandler {
            onTapped: eventPoint => {
                const pos = eventPoint.position;
                if (panel._pointInRect(pos, panel.bandRect) || panel._pointInRect(pos, panel._drawerScreenRect))
                    return;
                panel.closeAnyDrawer();
            }
        }
    }

    Keys.onEscapePressed: event => {
        if (panel._shellBodyOpen) {
            panel.closeAnyDrawer();
            event.accepted = true;
        }
    }

    // Invisible geometry anchor matching shellBody.bar for blur effects and packs.
    Item {
        id: bandAnchor

        property bool shaderAnchor: true
        readonly property real radius: Math.min(Design.Metrics.corners, height / 2)

        x: shellBody.bar.x
        y: shellBody.bar.y
        width: shellBody.bar.width
        height: shellBody.bar.height
    }

    DecorationSlot {
        anchors.fill: parent
        component: panel.decoration
        contentItem: bandAnchor
        surfacePath: "shell.phosphor.bar"
    }

    BarParts {
        id: barParts

        width: shellBody.bar.width
        leftNeed: leftSlot.neededWidth
        leftWidth: leftSlot.width
        centerWidth: centerSlot.width
        rightKept: rightSlot.keptWidth
    }

    // ─── Unified ShellBody (Bar + One Drawer) ───────────────────────────
    Design.ShellBody {
        id: shellBody

        objectName: "shellBody"

        anchors.fill: parent
        edge: Appearance.bottom ? "bottom" : "top"
        bar: Appearance.bottom ? Qt.rect(Appearance.barInset, panel.height - Appearance.barOffset - Appearance.barHeight, Math.max(0, panel.width - 2 * Appearance.barInset), Appearance.barHeight) : Qt.rect(Appearance.barInset, Appearance.barOffset, Math.max(0, panel.width - 2 * Appearance.barInset), Appearance.barHeight)
        fused: panel.drawerFused
        open: panel._bodyOpenHere
        source: panel._drawerSourceItem
        contentWidth: panel._drawerContentWidth
        contentHeight: panel._drawerContentHeight

        barContent: [
            BarRegion {
                id: leftSlot

                anchors.left: parent.left
                anchors.leftMargin: barParts.margin
                anchors.verticalCenter: parent.verticalCenter
                maximumWidth: barParts.leftRoom
                groups: panel.leftGroups
                registry: panel._barRegistry
                dropIds: ["focusedapp"]
                screenWidth: panel.width
                screenName: panel.screen ? panel.screen.name : ""
                narrow: panel.narrow
                raised: panel.raised
                overflowOpen: panel._overflowOpen && panel._overflowRegion === leftSlot
                onMenuIdsChanged: panel._closeEmptyOverflow(leftSlot)
                onOverflowRequested: panel._toggleOverflow(leftSlot)
            },
            BarRegion {
                id: centerSlot

                x: barParts.centerX
                anchors.verticalCenter: parent.verticalCenter
                maximumWidth: Math.max(0, parent.width * 0.34)
                groups: panel.centerGroups
                registry: panel._barRegistry
                dropIds: ["focusedapp"]
                screenWidth: panel.width
                screenName: panel.screen ? panel.screen.name : ""
                narrow: panel.narrow
                raised: panel.raised
                overflowOpen: panel._overflowOpen && panel._overflowRegion === centerSlot
                onMenuIdsChanged: panel._closeEmptyOverflow(centerSlot)
                onOverflowRequested: panel._toggleOverflow(centerSlot)
            },
            BarRegion {
                id: rightSlot

                anchors.right: parent.right
                anchors.rightMargin: barParts.margin
                anchors.verticalCenter: parent.verticalCenter
                maximumWidth: barParts.rightRoom
                groups: panel.rightGroups
                registry: panel._barRegistry
                dropIds: ["focusedapp"]
                screenWidth: panel.width
                screenName: panel.screen ? panel.screen.name : ""
                narrow: panel.narrow
                raised: panel.raised
                collapseFromStart: true
                keepIds: ["notification", "controlcenter", "power"]
                overflowOpen: panel._overflowOpen && panel._overflowRegion === rightSlot
                onMenuIdsChanged: panel._closeEmptyOverflow(rightSlot)
                onOverflowRequested: panel._toggleOverflow(rightSlot)
            }
        ]

        // Pointer absorber beneath drawer content so non-button clicks inside
        // headers, padding or labels never reach the dismiss backdrop.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            enabled: panel._shellBodyOpen && (!panel._hasDrawer || panel._effDrawerInteractive)
        }

        // 1. Active drawer content from shell host (Quick Settings, Calendar,
        //    Media, Tray, Stats, Notifications, Power, Launcher, OSD, Toast).
        Item {
            id: drawerItemHost

            anchors.fill: parent
            visible: panel._mountedDrawerItem !== null && !panel._overflowOpen && !panel._mapPaneDisplayed && !panel.paneOpen
            opacity: panel._hasDrawer ? 1 : 0

            // Tab comes here from an item that is no Tab stop, such as a panel that has the focus itself. The window
            // would go on with its first control, which is in the bar. The next control of the panel gets the focus.
            Keys.onTabPressed: event => {
                event.accepted = false;
                const focused = drawerItemHost.Window.activeFocusItem;
                if (!focused || event.modifiers !== Qt.NoModifier)
                    return;
                const next = focused.nextItemInFocusChain(true);
                for (let item = next; item && next !== focused; item = item.parent) {
                    if (item === drawerItemHost) {
                        next.forceActiveFocus(Qt.TabFocusReason);
                        event.accepted = true;
                        return;
                    }
                }
            }

            Behavior on opacity {
                Design.Fade {}
            }
        }

        // 2. The widgets of a region that do not fit in the bar.
        Column {
            id: overflowList

            visible: panel._overflowOpen
            width: 240
            padding: Design.Metrics.space8

            readonly property var _widgetMeta: ({
                    "launcher": {
                        "icon": "phosphor",
                        "name": qsTr("Launcher")
                    },
                    "workspaces": {
                        "icon": "layers",
                        "name": qsTr("Workspaces")
                    },
                    "placementmap": {
                        "icon": "zones",
                        "name": qsTr("Window map")
                    },
                    "media": {
                        "icon": "music",
                        "name": qsTr("Media")
                    },
                    "tray": {
                        "icon": "tray",
                        "name": qsTr("Background apps")
                    },
                    "systemmetrics": {
                        "icon": "chip",
                        "name": qsTr("System numbers")
                    },
                    "controlcenter": {
                        "icon": "tune",
                        "name": qsTr("Quick settings")
                    },
                    "notification": {
                        "icon": "bell",
                        "name": qsTr("Notifications")
                    },
                    "power": {
                        "icon": "power",
                        "name": qsTr("Power")
                    },
                    "clock": {
                        "icon": "clock",
                        "name": qsTr("Calendar")
                    },
                    "compositor": {
                        "icon": "tiling",
                        "name": qsTr("Compositor layout")
                    },
                    "appstrip": {
                        "icon": "grid",
                        "name": qsTr("Apps")
                    },
                    "appearance": {
                        "icon": "palette",
                        "name": qsTr("Appearance")
                    }
                })

            Repeater {
                model: panel._overflowRegion.menuIds

                OverflowRow {
                    required property string modelData
                    objectName: "overflowRow:" + modelData
                    readonly property var meta: overflowList._widgetMeta[modelData] ?? {
                        "icon": "more",
                        "name": modelData
                    }

                    width: overflowList.width - 2 * Design.Metrics.space8
                    icon: meta.icon
                    text: meta.name
                    onChosen: pointer => panel._activateHidden(modelData, pointer)
                }
            }
        }

        // 3. Legacy inline host pane (kept for paneOpen/paneContent callers).
        Loader {
            id: content

            anchors.fill: parent
            active: (panel.paneOpen && !panel.paneExternal) && !panel._hasDrawer && !panel._overflowOpen
            visible: active && !mapContent.showing
            sourceComponent: panel.paneContent
        }

        // 4. Placement map pane.
        Loader {
            id: mapContent

            property bool showing: false

            Connections {
                target: panel

                function onMapPaneOpenChanged(): void {
                    if (panel.mapPaneOpen) {
                        mapContent.showing = true;
                    } else if (panel.paneOpen || panel._currentDrawerId() !== "" || panel._overflowOpen) {
                        // The new drawer closes the map from its change handler,
                        // where _hasDrawer still has its old value.
                        mapContent.showing = false;
                    }
                }
                function on_PaneProgressChanged(): void {
                    if (!panel.mapPaneOpen && panel._paneProgress <= 0.001)
                        mapContent.showing = false;
                }
            }

            anchors.fill: parent
            clip: true
            active: showing
            visible: showing
            sourceComponent: MapPane {
                map: panel.placementMap
                workspaces: Shell.Workspaces
                screenName: panel.screen ? panel.screen.name : ""
                mapFor: index => Shell.PlacementMap.forScreenDesktop(panel.screen ? panel.screen.name : "", index)
                menuFocused: panel.mapPaneMenuFocused
                onCloseRequested: restoreFocus => panel.closeMapPane(restoreFocus)
                overviewAvailable: panel.overviewAvailable
                onOverviewRequested: panel.requestOverview()
                onWindowsRequested: panel.mapPaneMenuFocused = false
            }
        }
    }
}
