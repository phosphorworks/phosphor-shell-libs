// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Design as Design
import Phosphor.Theme
import "../../../tests/qml/FocusChecks.js" as FocusChecks

Item {
    id: root
    width: 1100
    height: 900
    property var savedSettings: ({})

    Component {
        id: tileComponent
        TrayTile {
            width: 120
            entry: ({
                    "preferenceKey": "notes",
                    "title": "Notes"
                })
        }
    }
    Component {
        id: rowComponent
        TrayMenuRow {
            width: 200
            text: "Mute"
        }
    }
    Component {
        id: panelComponent
        TrayPanel {
            width: implicitWidth
            height: implicitHeight
            property int closeCount: 0
            onCloseRequested: closeCount++
        }
    }
    // The bar shows the content of a drawer only when the drawer has started to open.
    Component {
        id: closedDrawerComponent
        FocusScope {
            width: 400
            height: 600
            visible: false
        }
    }
    Component {
        id: menuComponent
        TrayMenu {
            property int closeCount: 0
            width: 400
            height: 600
            direct: true
            onCloseRequested: closeCount++
        }
    }
    Component {
        id: fakeItemComponent
        QtObject {
            property var clicks: []
            function clickMenuEntry(menuId, window) {
                clicks.push([menuId, window]);
            }
        }
    }
    Component {
        id: barHostComponent
        BarHost {
            width: 1100
            height: 90
            visible: false
        }
    }
    Component {
        id: trayWidgetComponent
        Tray {}
    }
    Component {
        id: foldedHostComponent
        BarHost {
            rightGroups: [["tray"]]
            _barRegistry: QtObject {
                property string openPanelId: ""
                property real openPanelAnchorX: -1
                property string openPanelScreen: ""
                function createWidgetFor(id: string, parent: Item): Item {
                    return trayRegistry.createWidgetFor(id, parent);
                }
            }
        }
    }
    QtObject {
        id: trayRegistry
        function createWidgetFor(id, parent) {
            return id === "tray" ? trayWidgetComponent.createObject(parent) : null;
        }
    }
    Component {
        id: plainIconComponent
        TrayIcon {}
    }
    Component {
        id: trayIconComponent
        TrayIcon {
            property string app: ""
            tint: Appearance.text
            entry: TrayModel.items.find(item => item.itemId === app) || ({})
        }
    }
    Component {
        id: trayRegionComponent
        BarRegion {
            property var host: null
            groups: host ? host.rightGroups : []
            registry: trayRegistry
            maximumWidth: 75
        }
    }

    // No room for an icon, so each app is in the panel only.
    Component {
        id: trayChipComponent
        Tray {
            maximumWidth: 40
        }
    }
    TestCase {
        id: tests
        name: "TrayInteractions"
        when: windowShown

        // Every wait here crosses D-Bus to the Python tray fixture and back. On a
        // loaded CI runner (aarch64 under Nix) a round trip took longer than
        // QtTest's 5 s default, so one wait timed out while the fixture worked.
        readonly property int busTimeout: 20000

        // The badge shows an app that needs the user. The cell has no text for it.
        function test_aCellShowsAnAppThatNeedsTheUser() {
            const tile = createTemporaryObject(tileComponent, root);
            const badge = control(tile, "trayBadge");
            verify(!badge.shown);
            tile.entry = {
                "preferenceKey": "notes",
                "title": "Notes",
                "attention": true
            };
            verify(badge.shown);
            compare(tile.Accessible.description, "Needs attention");
            tile.more = 4;
            tile.attention = false;
            compare(tile.Accessible.name, "4 more apps");
        }
        function test_theNumberOfMoreAppsHasItsPluralForm() {
            pluralForms.use("TrayTile");
            for (const [more, form] of [[2, "few"], [5, "many"]]) {
                const tile = createTemporaryObject(tileComponent, root, {
                    more
                });
                compare(tile.Accessible.name, `${form}: ${more} more apps`);
                verify(hasText(tile, `${form}: ${more} more`));
            }
        }
        function hasText(item, text): bool {
            return item.text === text || Array.from(item.children).some(child => hasText(child, text));
        }
        function initTestCase() {
            root.savedSettings = JSON.parse(JSON.stringify(AppearanceStore.values));
            verify(trayFixture.start());
        }

        function cleanupTestCase() {
            trayFixture.stop();
        }

        // Waits until the window has drawn a frame with the item in it.
        // waitForRendering() waits for the window's next frameSwapped, and a
        // scene that has already finished drawing schedules none, so on a fast
        // renderer it timed out with the item long on screen. Asking the window
        // for a frame first means there is always a next one to wait for.
        function rendered(item) {
            item.Window.window.update();
            verify(waitForRendering(item));
        }

        function init() {
            TrayModel.reset();
            seed("everyday", 8);
            verify(trayFixture.call("ClearEvents", []));
        }

        function cleanup() {
            pluralForms.drop();
            AppearanceStore.setValues(root.savedSettings);
        }

        function seed(scenario, count) {
            verify(!!trayFixture.call("SetScenario", [scenario]));
            const expected = trayFixture.status().apps;
            compare(expected.length, count);
            tryVerify(() => TrayModel.items.length === count && expected.every(app => TrayModel.items.some(entry => entry.dbusService === app.unique && entry.title === app.title)), busTimeout);
        }

        function entry(id) {
            return TrayModel.items.find(item => item.itemId === id);
        }

        function fixtureApp(id) {
            return trayFixture.status().apps.find(app => app.id === id);
        }

        function recorded(kind, app, action) {
            return trayFixture.events().filter(event => event.kind === kind && event.app === app && (action === undefined || event.action === action));
        }

        function control(panel, name) {
            const item = findChild(panel, name);
            verify(!!item, "Object exists");
            return item;
        }

        // Waits until a menu that just loaded is ready for input. When its rows
        // load, TrayMenu moves focus to the first row from a timer, and its rows
        // are placed by layouts that run when the window draws a frame. A key
        // or click before both happen acts on the wrong row or where a row was:
        // on a loaded runner the timer moved focus back after the test had moved
        // it, and a click landed while the panel was 175 of its 345 px.
        function menuSettled(panel) {
            tryCompare(control(panel, "trayMenu"), "pendingFocus", false, busTimeout);
            rendered(panel);
        }

        function panelFor(id) {
            const panel = createTemporaryObject(panelComponent, root, id ? {
                initialMenuKey: entry(id).instanceKey
            } : {});
            verify(!!panel, "Component exists");
            rendered(panel);
            if (id) {
                tryVerify(() => !!findChild(panel, "trayMenuItem-1"), busTimeout);
                menuSettled(panel);
            }
            return panel;
        }

        function key(id) {
            return entry(id).preferenceKey;
        }

        function tile(panel, id) {
            return control(panel, "trayApp-" + key(id));
        }

        // The menu is a page of the same panel, and "back" gives the focus back
        // to the cell of the app.
        function test_theMenuIsAPageOfThePanel() {
            const panel = panelFor();
            const phone = tile(panel, "kdeconnect");
            mouseClick(phone);
            tryCompare(panel, "hasMenu", true, busTimeout);
            tryVerify(() => !!findChild(panel, "trayMenuItem-2"), busTimeout);
            menuSettled(panel);
            verify(!control(panel, "trayScroll").visible, "one page shows");
            compare(panel.width, panel.implicitWidth);
            const back = control(panel, "detailBack");
            verify(back.visible);
            back.clicked();
            tryCompare(panel, "hasMenu", false, busTimeout);
            tryCompare(phone, "activeFocus", true, busTimeout);
            compare(panel.closeCount, 0);
            keyClick(Qt.Key_Escape);
            compare(panel.closeCount, 1);
        }

        // The host keeps the panel, and gives it the menu of an app while the settings show.
        function test_aRequestForAMenuLeavesTheSettings() {
            const panel = panelFor("steam");
            panel.showSettings(true);
            verify(!panel.hasMenu);
            panel.openRevision += 1;
            verify(panel.hasMenu, "the same app again");
            verify(!panel.settingsOpen);
            verify(panel.directMenu);
            panel.showSettings(true);
            panel.initialMenuKey = entry("kdeconnect").instanceKey;
            compare(panel.selectedKey, panel.initialMenuKey);
            verify(!panel.settingsOpen);
            compare(panel.closeCount, 0);
        }

        // Only a key shows the ring of the focus.
        function test_thePointerShowsNoRing() {
            const panel = panelFor();
            const first = control(panel, "trayApp-" + panel.overflowItems[0].preferenceKey);
            tryCompare(first, "activeFocus", true, busTimeout);
            verify(!first.visualFocus, "the panel opens with no ring");
            const app = tile(panel, "steam");
            mouseClick(app);
            tryVerify(() => findChild(panel, "trayMenuItem-1")?.activeFocus ?? false, busTimeout);
            menuSettled(panel);
            verify(!control(panel, "trayMenuItem-1").visualFocus, "a click opens the menu with no ring");
            mouseClick(control(panel, "trayMenuItem-20"));
            tryVerify(() => findChild(panel, "trayMenuItem-21")?.activeFocus ?? false, busTimeout);
            menuSettled(panel);
            verify(!control(panel, "trayMenuItem-21").visualFocus, "a click opens a submenu with no ring");
            keyClick(Qt.Key_Down);
            verify(control(panel, "trayMenuItem-22").visualFocus, "an arrow key shows the ring");
            keyClick(Qt.Key_Left);
            tryVerify(() => findChild(panel, "trayMenuItem-1")?.visualFocus ?? false, busTimeout, "a key goes back with the ring");
            menuSettled(panel);
            mouseClick(control(panel, "detailBack"));
            tryCompare(app, "activeFocus", true, busTimeout);
            verify(!app.visualFocus, "a click goes back with no ring");
            keyClick(Qt.Key_Return);
            tryVerify(() => findChild(panel, "trayMenuItem-1")?.visualFocus ?? false, busTimeout, "a key opens the menu with the ring");
        }

        // The rows of the menu, the cells of the panel and the icons of the bar.
        function test_aHeldKeyIsOnePress() {
            const parts = [rowComponent, tileComponent].map(part => createTemporaryObject(part, root));
            for (const part of parts) {
                let presses = 0;
                part.clicked.connect(() => ++presses);
                for (const key of [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space]) {
                    presses = 0;
                    part.forceActiveFocus(Qt.TabFocusReason);
                    heldKey.hold(part, key);
                    compare(presses, 1);
                }
            }
        }

        // The app can send its menu before the drawer opens. The keys work in that case too.
        function test_aMenuThatLoadsBeforeThePanelShowsTakesTheKeys() {
            const drawer = createTemporaryObject(closedDrawerComponent, root);
            const panel = panelComponent.createObject(drawer, {
                initialMenuKey: entry("steam").instanceKey
            });
            tryVerify(() => !!findChild(panel, "trayMenuItem-1"), busTimeout);
            tryCompare(control(panel, "trayMenu"), "pendingFocus", false, busTimeout);
            drawer.visible = true;
            panel.forceActiveFocus();
            rendered(panel);
            const first = control(panel, "trayMenuItem-1");
            verify(first.activeFocus, "the first entry has the focus");
            verify(!first.visualFocus, "no key came yet, so no ring shows");
            keyClick(Qt.Key_Down);
            verify(!first.activeFocus);
            keyClick(Qt.Key_Up);
            verify(first.visualFocus);
            keyClick(Qt.Key_Return);
            tryVerify(() => recorded("menu-event", "steam").some(event => event.menu === 1 && event.event === "clicked"), busTimeout);
        }

        // The first entry that shows takes the focus.
        function test_theFocusSkipsAHiddenEntry() {
            verify(trayFixture.call("SetMenuProperty", ["steam", 1, "visible", false]));
            const drawer = createTemporaryObject(closedDrawerComponent, root);
            const panel = panelComponent.createObject(drawer, {
                initialMenuKey: entry("steam").instanceKey
            });
            tryVerify(() => !!findChild(panel, "trayMenuItem-2"), busTimeout);
            tryCompare(control(panel, "trayMenu"), "pendingFocus", false, busTimeout);
            drawer.visible = true;
            panel.forceActiveFocus();
            rendered(panel);
            const hidden = findChild(panel, "trayMenuItem-1");
            verify(!hidden || (!hidden.visible && !hidden.activeFocus));
            verify(control(panel, "trayMenuItem-2").activeFocus);
            verify(trayFixture.call("SetMenuProperty", ["steam", 1, "visible", true]));
        }

        // The item sends the click, because it gives the app an activation token first.
        function test_aClickGoesThroughTheItem() {
            const fake = createTemporaryObject(fakeItemComponent, root);
            const menu = createTemporaryObject(menuComponent, root, {
                entry: Object.assign({}, entry("steam"), {
                    item: fake
                })
            });
            tryVerify(() => !!findChild(menu, "trayMenuItem-1"), busTimeout);
            tryCompare(menu, "pendingFocus", false, busTimeout);
            rendered(menu);
            mouseClick(control(menu, "trayMenuItem-1"));
            compare(fake.clicks, [[1, root.Window.window]]);
            compare(menu.closeCount, 1);
        }

        // The press in the bar gives the panel its reason.
        function test_thePanelOpensWithTheReasonOfTheBar() {
            const widget = createTemporaryObject(trayWidgetComponent, root);
            const button = control(widget, "trayOverflow");
            rendered(widget);
            button.forceActiveFocus();
            keyClick(Qt.Key_Space);
            compare(widget.openReason, Qt.TabFocusReason);
            const panel = createTemporaryObject(panelComponent, root, {
                sourceWidget: widget
            });
            tryVerify(() => control(panel, "trayApp-" + panel.overflowItems[0].preferenceKey).visualFocus, busTimeout);
            compare(widget.openReason, Qt.OtherFocusReason, "the panel takes the reason");
            panel.visible = false;
            mouseClick(button);
            compare(widget.openReason, Qt.OtherFocusReason);
        }

        // The More chip hides the tray, and a row of its menu opens the panel.
        function test_theOverflowMenuGivesThePanelItsReason() {
            const host = createTemporaryObject(foldedHostComponent, root);
            const widget = host._cellFor("tray").widget;
            for (const pointer of [false, true]) {
                host._activateHidden("tray", pointer);
                const panel = createTemporaryObject(panelComponent, root, {
                    sourceWidget: widget
                });
                const app = control(panel, "trayApp-" + panel.overflowItems[0].preferenceKey);
                tryCompare(app, "activeFocus", true, busTimeout);
                compare(app.visualFocus, !pointer, "pointer: " + pointer);
                panel.destroy();
                wait(0);
            }
        }

        // A picture with one neutral color has the color of the text, so it
        // shows in the light and in the dark color scheme. A color stays.
        function test_aPictureWithOneColorFollowsTheScheme() {
            const white = "iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAYAAACp8Z5+AAAAEklEQVR42mP48+fPf2TMQLoAAGTUPzHTIuV2AAAAAElFTkSuQmCC";
            const red = "iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAYAAACp8Z5+AAAAEklEQVR42mO45RL8HxkzkC4AACqfJwFH37IXAAAAAElFTkSuQmCC";
            for (const [id, data] of [[2, white], [99, red]]) {
                verify(trayFixture.call("SetMenuProperty", ["steam", id, "icon-name", ""]));
                verify(trayFixture.call("SetMenuProperty", ["steam", id, "icon-data", data]));
            }
            const panel = panelFor("steam");
            const picture = id => findChild(control(panel, "trayMenuItem-" + id), "trayMenuPicture");
            tryVerify(() => picture(2).visible && picture(99).visible, busTimeout);
            verify(picture(2).isMask);
            compare(picture(2).color, Design.Theme.text);
            verify(!picture(99).isMask);
        }

        // When the icons keep their colors, an icon that leaves its color to
        // the desktop must not vanish on a light bar. An image that the app
        // sends has a color of its own, also when it is white.
        function test_anIconThatLeavesItsColorToTheDesktopIsAMask() {
            const icon = createTemporaryObject(trayIconComponent, root);
            verify(!!icon, "Component exists");
            const picture = findChild(icon, "trayIconPicture");
            verify(!!picture, "Object exists");
            verify(trayFixture.call("SetIconMode", ["steam", "scheme"]));
            icon.app = "obs";
            tryVerify(() => !!icon.entry.iconUrl, busTimeout);
            const before = icon.entry.iconUrl;
            verify(trayFixture.call("SetIconMode", ["obs", "white"]));
            tryVerify(() => !!icon.entry.iconUrl && icon.entry.iconUrl !== before, busTimeout);
            AppearanceStore.setValue("trayIcons", "color");
            tryVerify(() => Appearance.settings.trayIcons === "color", busTimeout);

            icon.app = "steam";
            tryVerify(() => picture.isMask, busTimeout);
            compare(picture.color, Appearance.text);
            icon.app = "obs";
            tryVerify(() => !picture.isMask, busTimeout);

            // The answer changes with the icon of the app.
            verify(trayFixture.call("SetIconMode", ["obs", "scheme"]));
            tryVerify(() => picture.isMask, busTimeout);
            verify(trayFixture.call("SetRecording", [true]));
            tryVerify(() => icon.entry.overlayIconIsMask, busTimeout);
            tryVerify(() => icon.entry.attentionIconIsMask, busTimeout);
            verify(trayFixture.call("SetIconMode", ["obs", "pixmap"]));
            tryVerify(() => !picture.isMask && !icon.entry.overlayIconIsMask && !icon.entry.attentionIconIsMask, busTimeout);
        }

        // Each picture of an app has its own answer. A badge on a masked icon
        // keeps its color, because two masks have one color.
        function test_eachPictureOfAnAppIsAMaskByItself_data() {
            const row = (tag, entry, picture, overlay) => ({
                        "tag": tag,
                        "entry": entry,
                        "picture": picture,
                        "overlay": overlay
                    });
            const picture = Qt.resolvedUrl("none.png").toString();
            const colored = {
                "iconUrl": picture,
                "attentionIconUrl": picture,
                "overlayIconUrl": picture
            };
            const app = values => Object.assign({}, colored, values);
            return [row("colors", app({}), false, false), Object.assign(row("symbolic", app({}), true, true), {
                    "mode": "symbolic"
                }), row("scheme icon", app({
                    "iconIsMask": true,
                    "overlayIconIsMask": true
                }), true, false), row("scheme badge", app({
                    "overlayIconIsMask": true
                }), false, true), row("scheme attention icon", app({
                    "attention": true,
                    "attentionIconIsMask": true
                }), true, false), row("colored attention icon", app({
                    "attention": true,
                    "iconIsMask": true
                }), false, false), row("attention with no icon", {
                    "attention": true,
                    "iconUrl": picture,
                    "iconIsMask": true
                }, true, false)];
        }
        function test_eachPictureOfAnAppIsAMaskByItself(data) {
            const mode = data.mode ?? "color";
            AppearanceStore.setValue("trayIcons", mode);
            tryVerify(() => Appearance.settings.trayIcons === mode, busTimeout);
            const icon = createTemporaryObject(plainIconComponent, root, {
                "entry": data.entry
            });
            compare(findChild(icon, "trayIconPicture").isMask, data.picture);
            compare(findChild(icon, "trayIconOverlay").isMask, data.overlay);
        }

        // The panel has the grid only: no title, no count and no link.
        function test_thePanelIsTheGridOnly() {
            const panel = panelFor();
            const names = panel.overflowItems.map(item => item.title).sort();
            const texts = FocusChecks.itemsUnder(panel, node => node.visible && node.font !== undefined && typeof node.text === "string" && node.text !== "" && typeof node.clicked !== "function").map(node => node.text);
            // An item under a hidden parent is not visible, so this is all of the text.
            compare(texts.sort(), names);
            verify(!control(panel, "trayEmpty").visible);
            seed("empty", 0);
            tryCompare(control(panel, "trayEmpty"), "visible", true, busTimeout);
            control(panel, "trayEmpty").clicked();
            compare(panel.settingsOpen, true);
        }

        // More apps than the grid shows: the last cell opens the full grid.
        function test_theLastCellOpensTheFullGrid() {
            seed("many20", 20);
            const panel = panelFor();
            const more = control(panel, "trayMore");
            verify(more.visible);
            compare(more.more, 12);
            compare(FocusChecks.itemsUnder(panel, node => node.visible && String(node.objectName).startsWith("trayApp-")).length, 8);
            const height = panel.implicitHeight;
            mouseClick(more);
            tryVerify(() => panel.implicitHeight > height, busTimeout);
            verify(!more.visible);
            compare(FocusChecks.itemsUnder(panel, node => node.visible && String(node.objectName).startsWith("trayApp-")).length, 20);
        }

        // The menu ends with the switch that puts the app in the bar.
        function test_theMenuPutsTheAppInTheBar() {
            const panel = panelFor("nextcloud");
            const pinned = control(panel, "trayPinned");
            verify(!pinned.on);
            pinned.clicked();
            tryVerify(() => entry("nextcloud").visibility === "pinned", busTimeout);
            tryCompare(pinned, "on", true, busTimeout);
            pinned.clicked();
            tryVerify(() => entry("nextcloud").visibility === "auto", busTimeout);
            // The page has no page above it, so it has no back button.
            verify(!control(panel, "detailBack").visible);
        }

        // An app that sends no menu: the page says it and tries again.
        function test_aMenuThatDoesNotCome() {
            const panel = panelFor("steam");
            const model = control(panel, "trayMenuModel");
            const failed = control(panel, "trayMenuFailed");
            verify(!failed.visible);
            // A submenu that does not come: the rows of the page above go away.
            const row = control(panel, "trayMenuItem-1");
            verify(row.visible && model.count > 0);
            model.loadFailed("test");
            verify(failed.visible && !row.visible);
            control(panel, "trayMenuRetry").clicked();
            tryVerify(() => !failed.visible && model.count > 0, busTimeout);
            model.service = "";
            model.path = "";
            tryCompare(model, "count", 0, busTimeout);
            model.loadFailed("test");
            verify(failed.visible);
            compare(failed.text, "The app did not send its menu.");
            verify(control(panel, "trayMenuNative").visible);
            control(panel, "trayMenuRetry").clicked();
            verify(!failed.visible);
            tryVerify(() => model.count > 0, busTimeout);
        }

        function test_trayPreferenceChangesPreserveTheBoundedBarSource() {
            verify(AppearanceStore.setValue("barLayout", {
                left: [],
                center: [],
                right: [["tray"]]
            }));
            verify(AppearanceStore.setValue("trayLimit", 4));
            const pins = ["nextcloud", "steam", "discord"];
            for (const id of pins)
                TrayModel.setVisibility(entry(id).preferenceKey, "pinned");
            tryVerify(() => TrayModel.barItems.length === 3, busTimeout);
            const host = createTemporaryObject(barHostComponent, root);
            verify(!!host, "Component exists");
            const region = createTemporaryObject(trayRegionComponent, root, {
                host: host
            });
            verify(!!region, "Component exists");
            tryCompare(region, "mountedCount", 1, busTimeout);
            const source = region.cellFor("tray").widget;
            verify(!!source, "Object exists");
            tryCompare(source, "capacity", 1, busTimeout);
            const panel = createTemporaryObject(panelComponent, root, {
                sourceWidget: source
            });
            verify(!!panel, "Component exists");
            tryVerify(() => panel.shownItems.length === 1 && panel.overflowItems.length === 7, busTimeout);
            panel.showSettings(true);
            const originalGroups = host.rightGroups;

            for (const change of [["trayIcons", "color"], ["trayAttention", true], ["trayLimit", 3]]) {
                verify(AppearanceStore.setValue(change[0], change[1]));
                tryVerify(() => Appearance.settings[change[0]] === change[1], busTimeout);
                compare(host.rightGroups, originalGroups);
                verify(host.rightGroups === originalGroups);
                compare(region.cellFor("tray").widget, source);
                compare(panel.sourceWidget, source);
                compare(panel.shownItems.length, 1);
                compare(panel.overflowItems.length, 7);
                for (const item of TrayModel.barItems.slice(1))
                    verify(panel.overflowItems.some(overflow => overflow.instanceKey === item.instanceKey));
            }
            region.maximumWidth = 160;
            tryCompare(source, "capacity", 3, busTimeout);
            tryVerify(() => panel.shownItems.length === 3 && panel.overflowItems.length === 5, busTimeout);
            // The width that a neighbor counts with is the width with no icon.
            region.maximumWidth = 45;
            tryCompare(source, "capacity", 0, busTimeout);
            tryCompare(source, "implicitWidth", source.minimumWidth, busTimeout);
            compare(region.cellFor("tray").widget, source);
        }

        function test_drawerSettingsAndEmptyState() {
            const panel = panelFor();
            compare(panel.overflowItems.length, 8);
            panel.showSettings(true);
            // The limit is a maximum, and the page says which apps fill it.
            const note = control(panel, "trayLimitNote");
            compare(note.text, "This is a maximum. Only pinned apps show in the bar.");
            const attention = control(panel, "trayAttention");
            rendered(attention);
            mouseClick(attention);
            tryVerify(() => Appearance.settings.trayAttention === true, busTimeout);
            compare(note.text, "This is a maximum. Pinned and automatic apps that need you come first, then the other pinned apps.");
            const limit = control(panel, "trayLimit");
            limit.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Right);
            tryVerify(() => Appearance.settings.trayLimit === 3, busTimeout);
            compare(limit.value, 3);
            AppearanceStore.setValue("trayLimit", 1);
            compare(limit.value, 1, "the control follows the store after a choice");
            AppearanceStore.setValue("trayLimit", 0);
            compare(note.text, "No app shows in the bar.");
            AppearanceStore.setValue("trayLimit", 1);
            const visibility = control(panel, "trayVisibility-" + entry("nextcloud").preferenceKey);
            visibility.forceActiveFocus();
            keyClick(Qt.Key_Home);
            tryVerify(() => entry("nextcloud").visibility === "pinned", busTimeout);
            tryVerify(() => {
                const again = findChild(panel, "trayVisibility-" + entry("nextcloud").preferenceKey);
                return again !== null && again.activeFocus;
            }, busTimeout, "the choice keeps the focus");
            const order = () => [...new Set(TrayModel.items.map(item => item.preferenceKey))];
            const key = order()[0];
            const later = control(panel, "trayLater-" + key);
            later.forceActiveFocus();
            keyClick(Qt.Key_Space);
            tryVerify(() => order()[1] === key, busTimeout, "the app moved one place");
            wait(0);
            compare(findChild(panel, "trayLater-" + key), later);
            verify(later.activeFocus, "the next press moves it again");
            const beforeLast = order()[order().length - 2];
            control(panel, "trayLater-" + beforeLast).forceActiveFocus();
            keyClick(Qt.Key_Space);
            tryVerify(() => order()[order().length - 1] === beforeLast, busTimeout, "the app is the last one");
            tryVerify(() => findChild(panel, "trayEarlier-" + beforeLast)?.activeFocus ?? false, busTimeout, "the other button has the focus");
            compare(control(panel, "trayLater-" + beforeLast).enabled, false);
            panel.showSettings(false);
            tryCompare(panel, "settingsOpen", false, busTimeout);
            tryVerify(() => panel.shownItems.some(item => item.itemId === "nextcloud"), busTimeout);
            seed("empty", 0);
            tryCompare(panel, "overflowItems", [], busTimeout);
            compare(panel.shownItems.length, 0);
        }

        // An app that needs the user changes its entry, so the list of the apps is a new one.
        function test_aNewStateOfAnAppLeavesTheFocus_data() {
            return [
                {
                    tag: "in the panel",
                    settings: false
                },
                {
                    tag: "in the settings",
                    settings: true
                }
            ];
        }
        function test_aNewStateOfAnAppLeavesTheFocus(data) {
            const panel = panelFor();
            if (data.settings)
                panel.showSettings(true);
            const focused = control(panel, (data.settings ? "trayVisibility-" : "trayApp-") + key("steam"));
            // The panel gives the focus to its first control in a later step.
            wait(0);
            focused.forceActiveFocus(Qt.TabFocusReason);
            verify(focused.activeFocus);
            for (const id of ["steam", "nextcloud"]) {
                verify(!!trayFixture.call("SetStatus", [id, "NeedsAttention"]));
                tryVerify(() => entry(id).attention, busTimeout);
                wait(0);
                verify(focused.activeFocus, "a new state of " + id);
            }
            verify(!!trayFixture.call("Remove", ["discord"]));
            tryVerify(() => !entry("discord"), busTimeout);
            wait(0);
            verify(focused.activeFocus, "a different app goes away");
            const keys = TrayModel.items.map(item => item.preferenceKey);
            const next = keys[keys.indexOf(key("steam")) + 1] ?? keys[keys.length - 2];
            verify(!!trayFixture.call("Remove", ["steam"]));
            tryVerify(() => !entry("steam"), busTimeout);
            wait(0);
            const after = control(panel, (data.settings ? "trayVisibility-" : "trayApp-") + next);
            verify(after.activeFocus, "the next app has the focus");
            if (!data.settings) {
                seed("empty", 0);
                tryVerify(() => control(panel, "trayEmpty").activeFocus, busTimeout, "no app is left");
            }
        }

        // The settings know an app with no ID by its title, so the key can change, and two apps can have the same one.
        function test_theSettingsFollowTheAppAndNotItsKey() {
            const titled = title => TrayModel.items.filter(item => item.title === title);
            trayFixture.call("AddWithNoId", ["signal", "Chat"]);
            tryVerify(() => titled("Chat").length === 1, busTimeout);
            trayFixture.call("AddWithNoId", ["element", "Other"]);
            tryVerify(() => titled("Other").length === 1, busTimeout);
            const panel = panelFor();
            panel.showSettings(true);
            const focused = control(panel, "trayVisibility-" + titled("Other")[0].preferenceKey);
            wait(0);
            focused.forceActiveFocus(Qt.TabFocusReason);
            trayFixture.call("SetTitle", ["element", "Chat"]);
            tryVerify(() => titled("Chat").length === 2, busTimeout);
            compare(titled("Chat")[0].preferenceKey, titled("Chat")[1].preferenceKey);
            wait(0);
            verify(focused.activeFocus, "a new title");
            verify(!!trayFixture.call("Remove", ["signal"]));
            tryVerify(() => titled("Chat").length === 1, busTimeout);
            wait(0);
            verify(focused.activeFocus, "the other app with this title goes away");
        }

        function test_aNewStateOfAnAppLeavesTheFocusInTheBar() {
            for (const id of ["steam", "discord"])
                TrayModel.setVisibility(entry(id).preferenceKey, "pinned");
            tryVerify(() => TrayModel.barItems.length === 2, busTimeout);
            const tray = createTemporaryObject(trayWidgetComponent, root, {
                maximumWidth: 400
            });
            tryVerify(() => tray.shownItems.length === 2, busTimeout);
            const button = title => FocusChecks.itemsUnder(tray, node => typeof node.clicked === "function" && node.Accessible.name === title)[0];
            const focused = button("Steam");
            focused.forceActiveFocus(Qt.TabFocusReason);
            verify(focused.activeFocus);
            verify(!!trayFixture.call("SetStatus", ["discord", "NeedsAttention"]));
            tryVerify(() => entry("discord").attention, busTimeout);
            wait(0);
            verify(focused.activeFocus);
            verify(!!trayFixture.call("Remove", ["steam"]));
            tryVerify(() => tray.shownItems.length === 1, busTimeout);
            verify(button("Discord").activeFocus, "the next app has the focus");
        }

        function test_checkboxDispatchUpdatesTheOpenMenu() {
            const panel = panelFor("discord");
            const mute = control(panel, "trayMenuItem-10");
            compare(mute.Accessible.checked, false);
            mouseClick(mute);
            tryVerify(() => recorded("action", "discord", "mute").length === 1, busTimeout);
            tryCompare(mute.Accessible, "checked", true, busTimeout);
            compare(fixtureApp("discord").tooltip, "Notifications muted");
            compare(panel.closeCount, 0);
            mouseClick(mute);
            tryCompare(mute.Accessible, "checked", false, busTimeout);
            tryVerify(() => recorded("action", "discord", "mute").length === 2, busTimeout);
            compare(panel.closeCount, 0);
        }

        function test_keyboardSubmenuRadioAndBack() {
            const panel = panelFor("steam");
            const submenu = control(panel, "trayMenuItem-20");
            submenu.forceActiveFocus();
            keyClick(Qt.Key_Right);
            const model = control(panel, "trayMenuModel");
            tryCompare(model, "rootId", 20, busTimeout);
            tryCompare(model, "count", 4, busTimeout);
            tryVerify(() => !!findChild(panel, "trayMenuItem-22"), busTimeout);
            menuSettled(panel);
            const online = control(panel, "trayMenuItem-21");
            const away = control(panel, "trayMenuItem-22");
            online.forceActiveFocus();
            keyClick(Qt.Key_Down);
            tryCompare(away, "activeFocus", true, busTimeout);
            keyClick(Qt.Key_Return);
            tryVerify(() => fixtureApp("steam").tooltip === "Away", busTimeout);
            tryCompare(away.Accessible, "checked", true, busTimeout);
            tryCompare(online.Accessible, "checked", false, busTimeout);
            compare(panel.closeCount, 0);
            keyClick(Qt.Key_Left);
            tryCompare(model, "rootId", 0, busTimeout);
            keyClick(Qt.Key_Escape);
            tryCompare(panel, "closeCount", 1, busTimeout);
        }

        function test_disabledActionsAndLazyProjectorSubmenu() {
            verify(trayFixture.call("SetRecording", [true]));
            tryVerify(() => entry("obs").toolTipBody === "Recording · 02:18", busTimeout);
            const panel = panelFor("obs");
            const quit = control(panel, "trayMenuItem-99");
            compare(quit.enabled, false);
            // Qt gives a hover to a disabled row also. The row does not show it.
            quit.hoverEnabled = true;
            mouseMove(quit, quit.width / 2, quit.height / 2);
            tryCompare(quit, "hovered", true);
            wait(300);
            compare(quit.background.color.a, 0);
            mouseClick(quit);
            tryCompare(quit, "enabled", false, busTimeout);
            compare(recorded("action", "obs", "quit").length, 0);
            mouseClick(control(panel, "trayMenuItem-20"));
            const model = control(panel, "trayMenuModel");
            tryCompare(model, "rootId", 20, busTimeout);
            tryCompare(model, "count", 2, busTimeout);
            tryVerify(() => !!findChild(panel, "trayMenuItem-21"), busTimeout);
            menuSettled(panel);
            const display = control(panel, "trayMenuItem-21");
            display.forceActiveFocus();
            keyClick(Qt.Key_Return);
            tryVerify(() => recorded("action", "obs", "display-1").length === 1, busTimeout);
            tryCompare(panel, "closeCount", 1, busTimeout);
            compare(fixtureApp("obs").recording, true);
        }

        function test_menuOnlyTileAndKeyboardContextMenu() {
            const panel = panelFor();
            const phone = control(panel, "trayApp-" + entry("kdeconnect").preferenceKey);
            mouseClick(phone);
            tryCompare(panel, "hasMenu", true, busTimeout);
            tryVerify(() => panel.selectedEntry.itemId === "kdeconnect", busTimeout);
            tryVerify(() => !!findChild(panel, "trayMenuItem-2"), busTimeout);
            compare(recorded("activate", "kdeconnect").length, 0);
            compare(panel.closeCount, 0);
            panel.closeMenu();
            tryCompare(panel, "hasMenu", false, busTimeout);
            rendered(phone);
            tryCompare(phone, "activeFocus", true, busTimeout);
            const discord = control(panel, "trayApp-" + entry("discord").preferenceKey);
            discord.forceActiveFocus();
            tryCompare(discord, "activeFocus", true, busTimeout);
            keyClick(Qt.Key_F10, Qt.ShiftModifier);
            tryCompare(panel, "hasMenu", true, busTimeout);
            tryVerify(() => panel.selectedEntry.itemId === "discord", busTimeout);
            compare(recorded("activate", "discord").length, 0);
        }

        // An app with no menu for the panel: a press opens the app, and a
        // request for the menu gets the menu that the app draws.
        function test_anAppWithNoMenuKeepsItsOwnMenu() {
            const panel = panelFor();
            const cell = tile(panel, "obs");
            const bare = Object.assign({}, entry("obs"), {
                menuPath: "/"
            });
            panel.openMenu(bare, cell, true);
            tryVerify(() => recorded("context-menu", "obs").length === 1, busTimeout);
            compare(recorded("activate", "obs").length, 0);
            panel.openMenu(bare, cell, false);
            tryVerify(() => recorded("activate", "obs").length === 1, busTimeout);
            compare(recorded("context-menu", "obs").length, 1);
        }

        // A press on an app opens its menu, and the menu opens the app.
        function test_theMenuOpensTheApp() {
            const panel = panelFor();
            mouseClick(tile(panel, "discord"));
            tryCompare(panel, "hasMenu", true, busTimeout);
            compare(recorded("activate", "discord").length, 0);
            control(panel, "trayOpenApp").clicked();
            tryCompare(panel, "closeCount", 1, busTimeout);
            tryVerify(() => recorded("activate", "discord").length === 1, busTimeout);
            compare(recorded("activate", "discord")[0].menuOnly, false);
        }

        function test_alwaysHiddenAttentionStaysPrivate() {
            const nextcloud = key("nextcloud");
            TrayModel.setVisibility(nextcloud, "hidden");
            const panel = panelFor();
            const chip = createTemporaryObject(trayChipComponent, root);
            verify(trayFixture.call("SetStatus", ["nextcloud", "NeedsAttention"]));
            tryVerify(() => entry("nextcloud").attention, busTimeout);
            compare(TrayModel.barItems.some(item => item.itemId === "nextcloud"), false);
            compare(panel.overflowItems.some(item => item.itemId === "nextcloud"), false);
            compare(chip.hiddenAttention, false);
            compare(findChild(panel, "trayApp-" + nextcloud), null);
            TrayModel.setVisibility(nextcloud, "overflow");
            tryVerify(() => !!findChild(panel, "trayApp-" + nextcloud), busTimeout);
            verify(control(tile(panel, "nextcloud"), "trayBadge").shown);
            TrayModel.setVisibility(nextcloud, "auto");
            // BAR-09: the one chip has a mark. The setting gives the app an icon
            // of its own.
            tryCompare(chip, "hiddenAttention", true, busTimeout);
            compare(TrayModel.barItems.some(item => item.itemId === "nextcloud"), false);
            verify(AppearanceStore.setValue("trayAttention", true));
            tryVerify(() => TrayModel.barItems.some(item => item.itemId === "nextcloud"), busTimeout);
        }

        function test_twentyAppsScrollWithinThePanel() {
            seed("many20", 20);
            const panel = panelFor();
            panel.expanded = true;
            panel.height = 420;
            const scroll = control(panel, "trayScroll");
            compare(panel.overflowItems.length, 20);
            verify(panel.implicitHeight <= panel.maximumHeight);
            tryVerify(() => scroll.contentHeight > scroll.height, busTimeout);
            const firstButton = control(panel, "trayApp-" + panel.overflowItems[0].preferenceKey);
            mouseWheel(firstButton, firstButton.width / 2, firstButton.height / 2, 0, -240);
            tryVerify(() => scroll.contentY > 0, busTimeout);
            compare(recorded("scroll", panel.overflowItems[0].itemId).length, 0);
            const last = panel.overflowItems[19];
            const lastButton = control(panel, "trayApp-" + last.preferenceKey);
            lastButton.forceActiveFocus();
            tryVerify(() => scroll.contentY > 0, busTimeout);
            const point = lastButton.mapToItem(scroll, 0, 0);
            verify(point.y >= 0 && point.y + lastButton.height <= scroll.height + 1);
            keyClick(Qt.Key_Left);
            const previous = control(panel, "trayApp-" + panel.overflowItems[18].preferenceKey);
            tryCompare(previous, "activeFocus", true, busTimeout);
        }

        function test_removingTheAppClosesItsDirectMenu() {
            const panel = panelFor("steam");
            const key = entry("steam").instanceKey;
            verify(trayFixture.call("Remove", ["steam"]));
            tryVerify(() => !TrayModel.lookup(key).instanceKey, busTimeout);
            tryCompare(panel, "hasMenu", false, busTimeout);
            tryCompare(panel, "closeCount", 1, busTimeout);
            // Loader releases its menu through deferred QObject destruction.
            tryVerify(() => findChild(panel, "trayMenuModel") === null, busTimeout);
        }

        function test_switchingAppsResetsNestedMenuState() {
            const panel = panelFor();
            panel.openMenu(entry("steam"), panel);
            tryVerify(() => !!findChild(panel, "trayMenuItem-20"), busTimeout);
            const submenu = control(panel, "trayMenuItem-20");
            rendered(submenu);
            compare(panel.selectedEntry.itemId, "steam");
            mouseClick(submenu);
            tryCompare(control(panel, "trayMenuModel"), "rootId", 20, busTimeout);
            panel.openMenu(entry("nextcloud"), panel);
            tryVerify(() => panel.selectedEntry.itemId === "nextcloud", busTimeout);
            tryVerify(() => {
                const model = findChild(panel, "trayMenuModel");
                return model && model.valid && model.rootId === 0 && model.service === entry("nextcloud").dbusService;
            }, busTimeout);
            tryVerify(() => !!findChild(panel, "trayMenuItem-11"), busTimeout);
            compare(control(panel, "trayMenuItem-11").enabled, true);
            tryVerify(() => trayFixture.events().some(event => event.kind === "menu-event" && event.app === "steam" && event.menu === 20 && event.event === "closed"), busTimeout);
            tryVerify(() => trayFixture.events().some(event => event.kind === "menu-event" && event.app === "nextcloud" && event.menu === 0 && event.event === "opened"), busTimeout);
            compare(panel.closeCount, 0);
        }
    }
}
