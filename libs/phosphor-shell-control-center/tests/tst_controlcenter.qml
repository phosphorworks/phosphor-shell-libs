// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Contract tests for the Phosphor.ControlCenter surface.
//
// These pin the host's registry-agnostic behavior: how it materializes
// tiles through a provider, what it does with a tile the provider refuses,
// and the detail-view routing. The provider here is a plain QML object
// with createTile(id, parent), which is exactly the seam the shell fills
// with a Registry<IControlCenterTileFactory>-backed controller.
//
// Visual behavior (tile chrome, ripple, panel slide) is not asserted
// here; it belongs to the demo and to phosphor-shell-widgets' own tests.

import QtQuick
import QtTest
import Phosphor.ControlCenter
import Phosphor.Theme
import "../../../tests/qml/FocusChecks.js" as FocusChecks

TestCase {
    id: testCase

    name: "PhosphorControlCenter"

    Component {
        id: controlCenterComp

        ControlCenter {}
    }

    // Counts its own teardown, so a test can tell "the host destroyed the
    // tile" from "the host dropped its reference and left it in the grid".
    // A bare object reference cannot: the JS handle survives either way.
    property int tilesDestroyed: 0

    Component {
        id: detailPanelComp

        DetailPanel {}
    }

    Component {
        id: servicePanelComp

        FocusScope {
            property bool embedded: false
            property real railT: 0
            signal backRequested
            signal closeRequested
            signal panelRequested(string panelId)
            implicitHeight: 400
        }
    }

    Component {
        id: tileComp

        Tile {
            Component.onDestruction: testCase.tilesDestroyed++
        }
    }

    // A provider that builds a real Tile for every id except those in
    // `unavailable`, for which it returns null the way a factory reports
    // "no service / no hardware here".
    QtObject {
        id: fakeProvider

        property var unavailable: []
        property var requested: []
        // The most recent tile handed out, so a test can watch what happens
        // to it after a rebuild.
        property var lastBuilt: null

        function createTile(id, parent) {
            fakeProvider.requested.push(id);
            if (fakeProvider.unavailable.indexOf(id) !== -1)
                return null;
            fakeProvider.lastBuilt = tileComp.createObject(parent, {
                "label": id
            });
            return fakeProvider.lastBuilt;
        }
    }

    // The same, with "audio" as a level.
    QtObject {
        id: levelProvider

        function createTile(id, parent) {
            return tileComp.createObject(parent, {
                "label": id,
                "controlGroup": id === "audio" ? "levels" : "connections"
            });
        }
    }

    function init() {
        // A failed test can leave its preview.
        AppearanceStore.endPreview();
        fakeProvider.unavailable = [];
        fakeProvider.requested = [];
        fakeProvider.lastBuilt = null;
        testCase.tilesDestroyed = 0;
    }

    function test_defaults() {
        const cc = createTemporaryObject(controlCenterComp, testCase);
        verify(cc, "ControlCenter instantiates");
        compare(cc.detailTileId, "", "no detail view at rest");
    }

    function test_materialises_each_tile_id_in_order() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            "provider": fakeProvider,
            "tileIds": ["network", "bluetooth", "audio"]
        });
        verify(cc, "ControlCenter instantiates");
        compare(fakeProvider.requested, ["network", "bluetooth", "audio"], "tiles built in the declared order");
    }

    function test_null_from_provider_is_not_an_error() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            "provider": fakeProvider
        });
        fakeProvider.unavailable = ["bluetooth"];
        const seen = [];
        cc.tileResolved.connect(function (tileId, created) {
            seen.push(tileId + ":" + created);
        });
        cc.tileIds = ["network", "bluetooth"];
        compare(seen, ["network:true", "bluetooth:false"], "an unavailable tile reports created=false rather than throwing");
    }

    function test_detail_opens_only_for_a_materialised_tile() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            "provider": fakeProvider,
            "tileIds": ["network"]
        });
        compare(cc.openDetail("network"), true, "a live tile can be drilled into");
        compare(cc.detailTileId, "network", "detail view tracks the tile");
        // A tile the provider refused has no instance, so there is nothing
        // to show: opening its detail must fail rather than present an
        // empty panel.
        compare(cc.openDetail("bluetooth"), false, "an unknown tile cannot be drilled into");
        compare(cc.detailTileId, "network", "the failed open leaves the current view alone");
    }

    function test_detail_close_round_trips() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            "provider": fakeProvider,
            "tileIds": ["network"]
        });
        const opened = [];
        const closed = [];
        cc.detailOpened.connect(function (id) {
            opened.push(id);
        });
        cc.detailClosed.connect(function (id) {
            closed.push(id);
        });

        cc.openDetail("network");
        cc.closeDetail();
        compare(cc.detailTileId, "", "back to the grid");
        compare(opened, ["network"], "opened announced once");
        compare(closed, ["network"], "closed announced once");

        // Closing again is a no-op, not a second announcement: a host that
        // dismisses on both Escape and a scrim click would otherwise emit
        // twice for one dismissal.
        cc.closeDetail();
        compare(closed, ["network"], "closing an already-closed panel announces nothing");
    }

    function test_service_details_do_not_require_registry_tiles() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            detailPanels: {
                battery: servicePanelComp,
                power: servicePanelComp
            }
        });
        verify(cc.openPanel("battery"));
        compare(cc.detailPanelId, "battery");
        compare(cc.detailTileId, "");
        compare(cc.openPanel("missing"), false);
        compare(cc.detailPanelId, "battery", "invalid navigation keeps the current service page");
        const loader = findChild(cc, "quickDetailLoader");
        verify(loader.item);
        compare(loader.item.embedded, true);
        loader.item.panelRequested("power");
        compare(cc.detailPanelId, "power");
        loader.item.backRequested();
        compare(cc.detailPanelId, "");
        compare(loader.active, false, "leaving details releases the service UI");
    }

    // The buttons in `item`, in their order.
    function buttonsOf(item) {
        return FocusChecks.itemsUnder(item, node => node.visualFocus !== undefined && node.down !== undefined);
    }

    // The main page is tiles, levels and one row. It has no title and no close
    // button, and it is short.
    function test_the_main_page_has_eight_tiles_and_no_header() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            provider: fakeProvider,
            tileIds: ["network", "bluetooth"]
        });
        const tiles = FocusChecks.itemsUnder(cc, node => node.controlGroup === "connections" && node.visible);
        compare(tiles.length, 8);
        compare(findChild(cc, "quickSettingsClose"), null);
        verify(cc.implicitHeight < 500, "the panel is " + cc.implicitHeight + " high");
        // The two grids get their size in more than one pass.
        tryVerify(() => tiles.every(tile => tile.width > 0 && Math.abs(tile.width - tiles[0].width) <= 1), 5000, "each tile has the same width");
    }

    // The Tab stop of a tile has the name, the value and the state.
    function test_the_body_of_a_tile_speaks_and_takes_return() {
        const tile = createTemporaryObject(tileComp, testCase, {
            label: "Wi-Fi",
            value: "Home",
            sublabel: "Connected",
            active: true
        });
        const body = buttonsOf(tile)[0];
        compare(body.Accessible.name, "Wi-Fi");
        compare(body.Accessible.description, "Home, Connected");
        compare(body.Accessible.role, Accessible.CheckBox);
        tile.opensDetails = true;
        compare(body.Accessible.role, Accessible.Button);
        let presses = 0;
        tile.toggled.connect(() => ++presses);
        body.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        keyClick(Qt.Key_Enter);
        // A held key repeats, and the tile does not.
        for (const key of [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space])
            heldKey.hold(tile, key);
        compare(presses, 5);
    }

    // A tile shows its value, or its name when it has none. Its state is for
    // the screen reader.
    function test_a_tile_shows_its_value_or_its_name() {
        const tile = createTemporaryObject(tileComp, testCase, {
            label: "Wi-Fi",
            sublabel: "Connected"
        });
        const body = buttonsOf(tile)[0];
        const plate = findChild(tile, "tileBody");
        compare(plate.text, "Wi-Fi");
        tile.value = "Home";
        compare(plate.text, "Home");
        // The Tab stop says the name of the setting and then its value.
        compare(body.Accessible.name, "Wi-Fi");
        compare(body.Accessible.description, "Home, Connected");
        compare(tile.Accessible.name, "Wi-Fi");
        compare(tile.Accessible.description, "Home, Connected");
        // The name of a network comes from outside.
        tile.value = "<b>Home</b>";
        const tip = findChild(tile, "tileToolTip");
        compare(tip.text, "Wi-Fi, <b>Home</b>, Connected");
        compare(tip.contentItem.textFormat, Text.PlainText);
    }

    // The body of a tile changes the setting. The details button opens the
    // page. A tile with no state to change opens its page from its body.
    function test_a_tile_toggles_and_its_button_opens_the_page() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            nightLightAvailable: true,
            detailPanels: {
                nightlight: servicePanelComp,
                darkmode: servicePanelComp,
                airplane: servicePanelComp,
                power: servicePanelComp,
                wallpaper: servicePanelComp
            }
        });
        const seen = [];
        cc.focusToggled.connect(() => seen.push("focus"));
        cc.nightLightToggled.connect(() => seen.push("nightlight"));
        cc.darkModeToggled.connect(() => seen.push("darkmode"));
        cc.airplaneToggled.connect(() => seen.push("airplane"));
        for (const id of ["focus", "nightlight", "darkmode", "airplane"])
            buttonsOf(findChild(cc, "quickSettings-" + id))[0].clicked();
        compare(seen, ["focus", "nightlight", "darkmode", "airplane"]);
        compare(cc.detailPanelId, "");
        for (const id of ["nightlight", "darkmode", "airplane"]) {
            buttonsOf(findChild(cc, "quickSettings-" + id))[1].clicked();
            compare(cc.detailPanelId, id);
            cc.closeDetail();
        }
        for (const id of ["power", "wallpaper"]) {
            buttonsOf(findChild(cc, "quickSettings-" + id))[0].clicked();
            compare(cc.detailPanelId, id);
            cc.closeDetail();
        }
        compare(seen.length, 4);
    }

    function test_a_setting_with_an_end_shows_it() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            detailPanels: {
                focus: servicePanelComp,
                awake: servicePanelComp,
                wallpaper: servicePanelComp
            }
        });
        const seen = [];
        cc.focusToggled.connect(() => seen.push("focus"));
        cc.awakeToggled.connect(() => seen.push("awake"));
        for (const row of [["focus", "Do not disturb"], ["awake", "Keep awake"]]) {
            const [id, name] = row;
            const tile = findChild(cc, "quickSettings-" + id);
            const text = () => findChild(tile, "tileBody").text;
            const body = buttonsOf(tile)[0];
            compare(text(), name);
            // An end of a setting that is off is no end.
            cc[id + "Until"] = new Date(2026, 11, 27, 9, 5);
            compare(text(), name);
            cc[id + "Enabled"] = true;
            compare(text(), "Until 09:05");
            compare(body.Accessible.name, name);
            compare(body.Accessible.checked, true);
            compare(body.Accessible.description, "Until 09:05, On");
            cc[id + "Until"] = new Date(NaN);
            compare(text(), name);
            body.clicked();
            compare(seen.pop(), id);
            compare(cc.detailPanelId, "");
            buttonsOf(tile)[1].clicked();
            compare(cc.detailPanelId, id);
            cc.closeDetail();
        }
    }

    // While another app shows the notifications, do not disturb has no effect. So its tile offers no times.
    function test_a_do_not_disturb_with_no_effect_has_no_page() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            focusAvailable: false,
            focusEnabled: true,
            focusUntil: new Date(2026, 11, 27, 9, 5),
            detailPanels: {
                focus: servicePanelComp
            }
        });
        const tile = findChild(cc, "quickSettings-focus");
        compare(findChild(tile, "tileBody").text, "Do not disturb");
        compare(buttonsOf(tile)[1].visible, false);
        buttonsOf(tile)[0].clicked();
        compare(cc.detailPanelId, "");
        cc.focusAvailable = true;
        compare(findChild(tile, "tileBody").text, "Until 09:05");
        compare(buttonsOf(tile)[1].visible, true);
    }

    // A tile with nothing behind it does not show, and the last tile fills a row that has no other one.
    function test_the_tiles_fill_their_rows() {
        const without = createTemporaryObject(controlCenterComp, testCase.parent);
        compare(findChild(without, "quickSettings-awake"), null);
        compare(buttonsOf(findChild(without, "quickSettings-focus"))[1].visible, false);
        const pair = findChild(without, "quickSettings-wallpaper");
        tryVerify(() => pair.width > 0 && pair.width === findChild(without, "quickSettings-power").width);
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            detailPanels: {
                awake: servicePanelComp
            }
        });
        compare(cc.serviceItems.map(service => service.id), ["focus", "awake", "nightlight", "darkmode", "airplane", "power", "wallpaper"]);
        const last = findChild(cc, "quickSettings-wallpaper");
        const grid = findChild(cc, "servicesGrid");
        tryVerify(() => last.width > 0 && last.width === grid.width);
        const awake = findChild(cc, "quickSettings-awake");
        const focus = findChild(cc, "quickSettings-focus");
        compare(awake.y, focus.y);
        compare(awake.width, focus.width);
    }

    // A new state keeps the tiles, so a press or the focus on one stays.
    function test_a_new_state_keeps_the_tiles() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent);
        const tile = findChild(cc, "quickSettings-darkmode");
        const body = buttonsOf(tile)[0];
        cc.darkModeEnabled = true;
        compare(findChild(cc, "quickSettings-darkmode"), tile);
        compare(body.Accessible.checked, true);
        cc.powerProfile = "power-saver";
        const power = findChild(cc, "quickSettings-power");
        compare(findChild(power, "tileBody").text, "Power saver");
        compare(buttonsOf(power)[0].Accessible.name, "Power mode");
    }

    QtObject {
        id: track
        property string trackTitle: "Night Drive"
        property string trackArtist: "Band"
        property string trackArtUrl: ""
        property bool isPlaying: true
        property bool canControl: true
        property bool canPause: true
        property bool canPlay: true
        property bool canGoNext: false
        property int toggles: 0
        function togglePlaying() {
            ++toggles;
        }
        function next() {
        }
    }

    function test_a_screen_reader_hears_the_battery() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            batteryAvailable: true,
            batterySummary: "80%",
            batteryTime: "1 h 20 min",
            batteryCharging: true
        });
        const button = findChild(cc, "quickSettingsBattery").children[0];
        compare(button.Accessible.name, "Battery");
        compare(button.Accessible.description, "80%, Charging, 1 h 20 min");
    }

    // The track shows only while there is one.
    function test_the_track_shows_only_with_a_player() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent);
        const card = findChild(cc, "quickSettingsTrack");
        verify(!card.visible);
        const before = cc.implicitHeight;
        cc.mediaPlayer = track;
        verify(card.visible);
        tryVerify(() => cc.implicitHeight > before);
        compare(findChild(card, "trackTitle").text, "Night Drive");
        findChild(card, "trackPlay").clicked();
        compare(track.toggles, 1);
        verify(!findChild(card, "trackNext").enabled);
    }

    function test_service_navigation_restores_the_original_overview_control() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            batteryAvailable: true,
            width: 410,
            height: 700,
            detailPanels: {
                battery: servicePanelComp,
                power: servicePanelComp
            }
        });
        const entry = buttonsOf(findChild(cc, "quickSettingsBattery"))[0];
        verify(entry);
        entry.forceActiveFocus(Qt.TabFocusReason);
        const events = [];
        cc.detailOpened.connect(id => events.push("open:" + id));
        cc.detailClosed.connect(id => events.push("close:" + id));
        cc.openPanel("battery");
        cc.openPanel("power");
        cc.closeDetail();
        tryCompare(entry, "activeFocus", true);
        compare(events, ["open:battery", "close:battery", "open:power", "close:power"]);
    }

    function test_hiding_cached_surface_releases_service_details() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            detailPanels: {
                battery: servicePanelComp
            }
        });
        cc.openPanel("battery");
        cc.visible = false;
        compare(cc.detailPanelId, "");
        compare(findChild(cc, "quickDetailLoader").active, false);
    }

    function test_hiding_cached_surface_closes_detail() {
        // TestCase itself is hidden; mount this lifecycle check in its window.
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            "provider": fakeProvider,
            "tileIds": ["network"]
        });
        cc.openDetail("network");
        compare(cc.detailTileId, "network");
        compare(cc.visible, true);
        cc.visible = false;
        compare(cc.detailTileId, "", "cached hidden panes release their detail tasks");
        cc.visible = true;
        compare(cc.detailTileId, "", "reopening starts at quick settings");
    }

    function test_rebuild_drops_the_open_detail_view() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            "provider": fakeProvider,
            "tileIds": ["network", "audio"]
        });
        cc.openDetail("network");
        compare(cc.detailTileId, "network", "detail open before the rebuild");
        // The detail view belongs to a tile instance the rebuild destroys,
        // so it cannot outlive it.
        cc.tileIds = ["audio"];
        compare(cc.detailTileId, "", "rebuild returns to the grid");
    }

    function test_rebuild_destroys_the_tiles_it_replaces() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            "provider": fakeProvider,
            "tileIds": ["network"]
        });
        // The provider builds; the host owns teardown. Nothing asserted
        // that half, so a rebuild that leaked every previous tile into the
        // grid passed this file with the tile count silently doubling on
        // each service change.
        const first = fakeProvider.lastBuilt;
        verify(first, "a tile was built");
        compare(testCase.tilesDestroyed, 0, "nothing torn down yet");

        cc.tileIds = ["audio"];
        // destroy() is deferred to the event loop, so this cannot be read on
        // the line that triggers the rebuild.
        tryCompare(testCase, "tilesDestroyed", 1, 2000);
        verify(fakeProvider.lastBuilt !== first, "the rebuild built a fresh tile");
    }

    function test_a_tile_asking_for_its_detail_view_opens_it() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            "provider": fakeProvider,
            "tileIds": ["network", "audio"]
        });
        // The tile chrome carries no id, so the host binds the signal to the
        // id it built the tile for. That routing is what turns a chevron
        // press into a detail view, and it was unpinned.
        const audio = fakeProvider.lastBuilt;
        verify(audio, "the audio tile was built");
        compare(cc.detailTileId, "", "nothing open to begin with");

        audio.detailRequested();
        compare(cc.detailTileId, "audio", "the tile's own id was routed, not another's");
    }

    function test_escape_dismisses_the_detail_panel() {
        const panel = createTemporaryObject(detailPanelComp, testCase, {
            "tileId": "network",
            "title": "Wi-Fi",
            "width": 200,
            "height": 200
        });
        verify(panel, "DetailPanel instantiates");
        const dismissals = [];
        panel.dismissed.connect(function () {
            dismissals.push(1);
        });

        // Closed: the key belongs to whatever else would handle it.
        keyClick(Qt.Key_Escape);
        compare(dismissals.length, 0, "a closed panel does not eat Escape");

        panel.open = true;
        // A plain Item never takes focus, so the handler used to be
        // unreachable no matter what the surface granted.
        tryVerify(function () {
            return panel.activeFocus;
        }, 2000, "an open panel holds focus");
        keyClick(Qt.Key_Escape);
        compare(dismissals.length, 1, "Escape returns to the grid");
    }

    // One name for one function: the notifications and the status icons say
    // "Do not disturb" too.
    function test_do_not_disturb_has_one_name() {
        const cc = createTemporaryObject(controlCenterComp, testCase);
        verify(findChild(cc, "quickSettings-focus").Accessible.name.startsWith("Do not disturb"));
        const texts = item => [item.text ?? ""].concat(...Array.from(item.children ?? [], texts));
        compare(texts(cc).filter(text => /focus/i.test(String(text))), []);
    }

    // The power mode is on the page one time, as a tile.
    function test_the_power_mode_is_one_tile() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            powerProfile: "balanced"
        });
        verify(findChild(cc, "quickSettings-power"));
        compare(findChild(cc, "quickSettingsPower"), null);
    }

    function test_a_computer_with_no_battery_has_no_battery_button() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent);
        compare(findChild(cc, "quickSettingsBattery").visible, false);
        cc.batteryAvailable = true;
        compare(findChild(cc, "quickSettingsBattery").visible, true);
    }

    // The button for the settings stays in its corner, with and without a battery.
    function test_the_settings_button_asks_the_host_data() {
        return [
            {
                "tag": "left to right",
                "mirrored": false
            },
            {
                "tag": "right to left",
                "mirrored": true
            }
        ];
    }
    function test_the_settings_button_asks_the_host(data) {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent);
        cc.LayoutMirroring.enabled = data.mirrored;
        const settings = [];
        const panels = [];
        cc.settingsRequested.connect(() => settings.push(true));
        cc.panelRequested.connect(panel => panels.push(panel));
        const main = findChild(cc, "control-center-main");
        const button = findChild(cc, "quickSettingsSettings");
        const row = findChild(cc, "quickSettingsBottomRow");
        const inCorner = () => button.width > 0 && Math.abs(button.mapToItem(main, 0, 0).x - (data.mirrored ? 0 : main.width - button.width)) < 0.5;
        compare(button.Accessible.name, "Settings");
        tryVerify(inCorner);
        // The row gets its height in the layout after the first one.
        tryVerify(() => row.height > button.height);
        const height = row.height;
        mouseClick(button);
        compare(settings.length, 1);

        for (const battery of [true, false]) {
            cc.batteryAvailable = battery;
            compare(findChild(cc, "quickSettingsBattery").visible, battery);
            waitForRendering(cc);
            tryVerify(inCorner);
            compare(row.height, height);
        }
        mouseClick(button);
        compare(settings.length, 2);
        compare(panels, []);
    }

    // A tile with no service is dim and has no text for its state. The screen
    // reader still says the state.
    function test_a_tile_with_no_service_is_dim_with_no_text() {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            airplaneAvailable: false,
            powerAvailable: false,
            powerProfile: "balanced",
            nightLightAvailable: false,
            detailPanels: {
                airplane: servicePanelComp,
                power: servicePanelComp,
                nightlight: servicePanelComp
            }
        });
        const names = {
            airplane: "Airplane mode",
            power: "Power mode",
            nightlight: "Night light"
        };
        for (const id in names) {
            const tile = findChild(cc, "quickSettings-" + id);
            verify(tile.opacity < 1, id + " is dim");
            const body = buttonsOf(tile)[0];
            compare(body.Accessible.name, names[id]);
            verify(tile.Accessible.description.includes("Unavailable"), id);
            body.clicked();
            compare(cc.detailPanelId, id, id + " still opens its page, which says why");
            cc.closeDetail();
        }
        cc.airplaneAvailable = true;
        compare(findChild(cc, "quickSettings-airplane").opacity, 1);
    }

    function test_a_refusal_shows_where_the_panel_grows_and_moves_nothing_data() {
        return [
            {
                "tag": "top",
                "message": "quickSettingsRefusal",
                "other": "quickSettingsRefusalAbove"
            },
            {
                "tag": "bottom",
                "message": "quickSettingsRefusalAbove",
                "other": "quickSettingsRefusal"
            }
        ];
    }
    function test_a_refusal_shows_where_the_panel_grows_and_moves_nothing(data) {
        const before = AppearanceStore.values;
        verify(AppearanceStore.beginPreview());
        verify(AppearanceStore.setValues(Object.assign({}, before, {
            "edge": data.tag
        })));
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            "provider": levelProvider,
            "tileIds": ["network", "bluetooth", "audio"]
        });
        verify(cc);
        const message = findChild(cc, data.message);
        const main = findChild(cc, "control-center-main");
        const lastRow = findChild(cc, "quickSettingsBottomRow");
        const level = findChild(cc, "levelsGrid");
        tryVerify(() => level.visible && level.height > 0);
        // The panel keeps its place at the bar, so the distance to that end counts.
        const placeOf = item => {
            const y = item.mapToItem(main, 0, 0).y;
            return data.tag === "top" ? y : main.implicitHeight - y;
        };
        const places = () => cc.serviceItems.map(service => placeOf(findChild(cc, "quickSettings-" + service.id))).concat([placeOf(level), placeOf(lastRow)]);
        // The last row gets its height in the layout after the first one.
        tryVerify(() => lastRow.height > 0 && lastRow.mapToItem(main, 0, lastRow.height).y === main.implicitHeight);
        const heightBefore = cc.implicitHeight;
        const placesBefore = places();
        verify(!message.visible);

        cc.refusal = "Could not turn on the night light. nightlight.json has a mistake.";
        verify(message.visible);
        verify(!findChild(cc, data.other).visible);
        compare(message.kind, "error");
        tryCompare(cc, "implicitHeight", heightBefore + message.height + main.spacing);
        compare(message.width, main.width);
        tryVerify(() => JSON.stringify(places()) === JSON.stringify(placesBefore));

        // Without a message, nothing keeps its room.
        cc.refusal = "";
        verify(!message.visible);
        tryCompare(cc, "implicitHeight", heightBefore);
        tryVerify(() => JSON.stringify(places()) === JSON.stringify(placesBefore));
        AppearanceStore.endPreview();
        compare(AppearanceStore.values, before);
    }

    function test_a_refusal_comes_into_view_on_a_short_screen_data() {
        return [
            {
                "tag": "bar at the top",
                "growsUp": false,
                "message": "quickSettingsRefusal"
            },
            {
                "tag": "bar at the bottom",
                "growsUp": true,
                "message": "quickSettingsRefusalAbove"
            }
        ];
    }
    function test_a_refusal_comes_into_view_on_a_short_screen(data) {
        const cc = createTemporaryObject(controlCenterComp, testCase.parent, {
            "provider": levelProvider,
            "tileIds": ["network", "bluetooth"],
            "growsUp": data.growsUp,
            "width": 400,
            "height": 200
        });
        verify(cc);
        const message = findChild(cc, data.message);
        const scroller = findChild(cc, "control-center-scroller");
        tryVerify(() => scroller.interactive);
        // The user is at the other end.
        const away = () => data.growsUp ? scroller.contentHeight - scroller.height : 0;
        const isInView = () => {
            const y = message.mapToItem(cc, 0, 0).y;
            return message.height > 0 && y >= 0 && y + message.height <= cc.height;
        };
        scroller.contentY = away();
        // The message comes into view when the layout has made room for it, not before.
        const tiles = findChild(cc, "connectionsGrid");
        let hadRoom = false;
        scroller.waitsForRefusalChanged.connect(() => {
            if (!scroller.waitsForRefusal)
                hadRoom = data.growsUp ? tiles.y >= message.y + message.height : message.y >= tiles.y + tiles.height;
        });
        cc.refusal = "Could not turn on the night light. nightlight.json has a mistake.";
        tryVerify(isInView);
        tryVerify(() => !scroller.waitsForRefusal);
        verify(hadRoom);

        // The user scrolls back, and another row that comes does not pull the view to the message.
        scroller.contentY = away();
        const heightBefore = scroller.contentHeight;
        cc.tileIds = ["network", "bluetooth", "audio"];
        tryVerify(() => scroller.contentHeight > heightBefore);
        wait(50);
        verify(!isInView());
    }

    function test_no_provider_builds_nothing() {
        const cc = createTemporaryObject(controlCenterComp, testCase, {
            "tileIds": ["network"]
        });
        verify(cc, "ControlCenter instantiates without a provider");
        compare(cc.detailTileId, "", "nothing to drill into");
        compare(cc.openDetail("network"), false, "no tile exists to open");
    }
}
