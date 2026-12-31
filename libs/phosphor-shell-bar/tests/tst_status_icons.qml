// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar

Item {
    id: root
    width: 1000
    height: 900
    QtObject {
        id: service
        property var icons: []
        property var shownIcons: []
        property var overflowIcons: []
        property int maxVisible: 4
        property bool showBatteryPercentage: true
        property int volume: 64
        property bool muted: false
        property bool audioAvailable: true
        property string error: ""
        property var outputs: [
            {
                id: "speakers",
                name: "Speakers",
                selected: true
            },
            {
                id: "headphones",
                name: "Headphones",
                selected: false
            }
        ]
        property string powerProfile: "balanced"
        property var powerProfiles: ["power-saver", "balanced", "performance"]
        property string lastAction: ""
        property var lastArguments: []
        function record(action, values) {
            lastAction = action;
            lastArguments = values;
        }
        function setVisibility(id, policy) {
            record("visibility", [id, policy]);
        }
        function moveIcon(id, delta) {
            record("move", [id, delta]);
            // The new list makes the rows again, as in the shell.
            const order = [...icons], from = order.findIndex(icon => icon.id === id);
            order.splice(from + delta, 0, ...order.splice(from, 1));
            icons = order;
        }
        function moveBefore(id, beforeId) {
            record("moveBefore", [id, beforeId]);
        }
        function resetIcons() {
            record("reset", []);
        }
        function setMaxVisible(value) {
            record("limit", [value]);
        }
        function setShowBatteryPercentage(value) {
            record("percentage", [value]);
        }
        function toggle(id) {
            record("toggle", [id]);
        }
        property bool refuses: false
        function setVolume(value) {
            record("volume", [value]);
            return !refuses;
        }
        function selectOutput(id) {
            record("output", [id]);
        }
        function setPowerProfile(id) {
            record("profile", [id]);
        }
    }
    Component {
        id: widgetComponent
        ControlCenterButton {
            controller: service
            width: implicitWidth
            height: implicitHeight
            property int activations: 0
            onActivated: activations++
        }
    }
    Component {
        id: hostComponent
        BarHost {
            rightGroups: [["controlcenter"]]
            _barRegistry: QtObject {
                property string openPanelId: ""
                property real openPanelAnchorX: -1
                property string openPanelScreen: ""
                function createWidgetFor(id: string, parent: Item): Item {
                    return id === "controlcenter" ? widgetComponent.createObject(parent) : null;
                }
            }
        }
    }
    Component {
        id: bellComponent
        Item {
            implicitWidth: 240
            implicitHeight: 30
        }
    }
    Component {
        id: clockComponent
        Item {
            implicitWidth: 100
            implicitHeight: 30
        }
    }
    Component {
        id: bellHostComponent
        BarHost {
            _barRegistry: QtObject {
                property string openPanelId: ""
                property real openPanelAnchorX: -1
                property string openPanelScreen: ""
                function createWidgetFor(id: string, parent: Item): Item {
                    return id === "controlcenter" ? widgetComponent.createObject(parent) : id === "notification" ? bellComponent.createObject(parent) : id === "clock" ? clockComponent.createObject(parent) : null;
                }
            }
        }
    }
    Component {
        id: panelComponent
        StatusIconsPanel {
            controller: service
            width: implicitWidth
            height: implicitHeight
            property int closes: 0
            property string requestedDetail: "unset"
            onCloseRequested: closes++
            onDetailRequested: panelId => requestedDetail = panelId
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
    SignalSpy {
        id: bellSpy
        signalName: "bellChanged"
    }
    SignalSpy {
        id: frameSpy
        signalName: "frameSwapped"
    }
    TestCase {
        id: tests
        name: "StatusIcons"
        when: windowShown
        function init() {
            const ids = ["wifi", "audio", "battery", "bluetooth", "microphone", "power", "focus", "nightlight", "airplane", "awake"];
            service.icons = ids.map(id => ({
                        id,
                        title: id,
                        description: "Indicator details",
                        condition: "When active",
                        iconName: "configure",
                        summary: "Available",
                        active: true,
                        off: false,
                        available: true,
                        attention: false,
                        percent: id === "battery" ? 82 : -1,
                        pending: false,
                        error: "",
                        detailId: id === "wifi" ? "network" : id,
                        visibility: "always"
                    }));
            service.shownIcons = service.icons.slice(0, 4);
            service.overflowIcons = service.icons.slice(4);
            service.maxVisible = 4;
            service.showBatteryPercentage = true;
            service.volume = 64;
            service.muted = false;
            service.audioAvailable = true;
            service.error = "";
            service.powerProfiles = ["power-saver", "balanced", "performance"];
            service.lastAction = "";
            service.lastArguments = [];
        }
        function control(item, name) {
            const found = findChild(item, name);
            verify(found !== null, name + " exists");
            return found;
        }
        function panel(page) {
            const item = createTemporaryObject(panelComponent, root, {
                page: page
            });
            verify(item);
            verify(waitForRendering(item));
            return item;
        }
        function widget() {
            const item = createTemporaryObject(widgetComponent, root);
            verify(item);
            verify(waitForRendering(item));
            return item;
        }
        // The page is ready before the drawer opens. The keys work in that case too.
        function test_aPageThatLoadsBeforeThePanelShowsTakesTheKeys_data() {
            return [
                {
                    tag: "audio",
                    first: "statusVolume",
                    next: "statusToggle-audio"
                },
                {
                    tag: "battery",
                    first: "statusUsePowerSaver",
                    next: "statusDetails"
                },
                {
                    tag: "power",
                    first: "statusProfile-power-saver",
                    next: "statusProfile-balanced"
                },
                {
                    tag: "wifi",
                    first: "statusToggle-wifi",
                    next: "statusDetails"
                }
            ];
        }
        function test_aPageThatLoadsBeforeThePanelShowsTakesTheKeys(data) {
            const drawer = createTemporaryObject(closedDrawerComponent, root);
            const item = panelComponent.createObject(drawer, {
                page: data.tag
            });
            wait(0); // the page asks for the focus after it loads
            drawer.visible = true;
            item.forceActiveFocus();
            verify(waitForRendering(item));
            verify(control(item, data.first).activeFocus);
            keyClick(Qt.Key_Down);
            verify(control(item, data.next).activeFocus);
        }
        // Do not disturb with the setting "When on". As in the app, it is first and is not in the limit.
        function quietState(active) {
            service.icons = service.icons.map(icon => Object.assign({}, icon, {
                    active: active || icon.id !== "focus",
                    visibility: icon.id === "focus" ? "auto" : "always"
                }));
            show(["wifi", "audio"], []);
        }
        function show(shown, overflow) {
            const pick = ids => ids.map(id => service.icons.find(icon => icon.id === id));
            const state = service.icons.filter(icon => icon.id === "focus" && icon.active);
            service.shownIcons = state.concat(pick(shown));
            service.overflowIcons = pick(overflow);
        }
        function shownIds(item) {
            return item.shownIcons.map(icon => icon.id);
        }
        // The bell of the bar tells that do not disturb is on. With no bell,
        // the status chip tells it, first.
        function test_doNotDisturbShowsWithNoBell() {
            const item = widget();
            quietState(true);
            compare(shownIds(item), ["wifi", "audio"]);
            verify(!item.summaries.some(line => line.startsWith("focus")));
            item.bell = "none";
            compare(shownIds(item), ["focus", "wifi", "audio"]);
            compare(control(control(item, "statusIcon-focus"), "statusGlyph").name, "bellOff");
            quietState(false);
            compare(shownIds(item), ["wifi", "audio"]);
            // The user shows it always, so the bell changes nothing.
            quietState(true);
            service.shownIcons = service.shownIcons.map(icon => Object.assign({}, icon, {
                    visibility: "always"
                }));
            for (const bell of ["shown", "none", "crowded"]) {
                item.bell = bell;
                compare(shownIds(item), ["focus", "wifi", "audio"], bell);
            }
        }
        // In a crowded bar the chip keeps its width, so no other chip comes or goes and the bell
        // cannot flicker. The icon that gives its place still has its line in the tip.
        function test_aCrowdedBarKeepsTheWidthOfTheChip_data() {
            const row = (tag, shown, expected, more) => Object.assign({
                    tag,
                    shown,
                    expected,
                    overflow: [],
                    behind: [],
                    percentage: true,
                    percent: 82,
                    attention: [],
                    off: []
                }, more);
            return [row("the last icon", ["wifi", "audio"], ["focus", "wifi"]), row("not the battery", ["wifi", "audio", "battery"], ["focus", "wifi", "battery"]), row("not the microphone in use", ["wifi", "audio", "microphone"], ["focus", "wifi", "microphone"], {
                    attention: ["microphone"]
                }), row("the battery before the microphone in use", ["battery", "microphone"], ["focus", "microphone"], {
                    attention: ["microphone"]
                }), row("a low battery before the microphone in use", ["microphone", "battery"], ["focus", "microphone"], {
                    attention: ["microphone", "battery"]
                }), row("not keep awake", ["awake", "wifi", "audio"], ["focus", "awake", "wifi"]), row("only keep awake", ["awake"], ["focus"]), row("keep awake that is off", ["wifi", "awake"], ["focus", "wifi"], {
                    off: ["awake"]
                }), row("only the battery", ["battery"], ["focus"]), row("a battery with a narrow text", ["battery"], ["focus"], {
                    percent: 1
                }), row("a battery with a wide text", ["battery"], ["focus"], {
                    percent: 100
                }), row("a battery with no percentage", ["battery"], ["focus"], {
                    percent: -1
                }), row("only the battery, no text", ["battery"], ["focus"], {
                    percentage: false
                }), row("the battery behind more", ["battery"], ["focus"], {
                    overflow: ["airplane"],
                    behind: ["battery", "airplane"]
                }), row("no icon", [], ["focus"]), row("icons behind more", ["wifi", "battery"], ["focus", "battery"], {
                    overflow: ["airplane"],
                    behind: ["wifi", "airplane"]
                })];
        }
        function test_aCrowdedBarKeepsTheWidthOfTheChip(data) {
            const item = widget();
            quietState(true);
            service.icons = service.icons.map(icon => Object.assign({}, icon, {
                    attention: data.attention.includes(icon.id),
                    off: data.off.includes(icon.id),
                    percent: icon.id === "battery" ? data.percent : -1
                }));
            service.showBatteryPercentage = data.percentage;
            show(data.shown, data.overflow);
            wait(50); // the row places its icons
            compare(shownIds(item), data.shown);
            const width = item.implicitWidth;
            item.bell = "crowded";
            wait(50);
            compare(shownIds(item), data.expected);
            compare(item.overflowIcons.map(icon => icon.id), data.behind);
            compare(item.implicitWidth, width);
            // Each icon has one line, and the state too.
            compare(item.summaries.map(line => line.split(":")[0]).sort(), data.shown.concat(data.overflow, ["focus"]).sort());
        }
        // The list behind "more" has the icon that gave its place.
        function test_theHiddenIconsAreThoseOfTheChip() {
            const item = panel("overflow");
            quietState(true);
            show(["wifi", "audio"], ["airplane"]);
            tryVerify(() => findChild(item, "statusOverflow-airplane") !== null);
            verify(findChild(item, "statusOverflow-audio") === null);
            item.bell = "crowded";
            tryVerify(() => findChild(item, "statusOverflow-audio") !== null);
            verify(findChild(item, "statusOverflow-airplane") !== null);
        }
        // The preview of the settings shows the icons of the chip.
        function test_thePreviewShowsTheStateWithNoBell() {
            const item = panel("settings");
            quietState(true);
            const preview = control(item, "statusPreview");
            const count = () => preview.children[0].children.filter(child => child.modelData !== undefined).length;
            tryVerify(() => count() === 2);
            item.bell = "none";
            tryVerify(() => count() === 3);
            item.bell = "crowded";
            tryVerify(() => count() === 2 && preview.children[0].children.some(child => child.modelData?.id === "focus"));
        }
        function test_theBarTellsThatTheBellIsMissing_data() {
            return [
                {
                    tag: "bell in the bar",
                    bell: "shown",
                    groups: [["notification", "controlcenter"]],
                    room: 1000,
                    icon: false
                },
                {
                    tag: "bell removed",
                    bell: "none",
                    groups: [["controlcenter"]],
                    room: 1000,
                    icon: true
                },
                {
                    tag: "no room for the bell",
                    bell: "crowded",
                    groups: [["notification", "controlcenter"]],
                    room: 0,
                    icon: true
                }
            ];
        }
        function test_theBarTellsThatTheBellIsMissing(data) {
            quietState(true);
            const host = createTemporaryObject(bellHostComponent, root, {
                width: 1000,
                height: 60,
                rightGroups: data.groups
            });
            verify(host);
            const cell = host._cellFor("controlcenter");
            verify(cell && cell.widget);
            let region = cell;
            while (region && region.keepIds === undefined)
                region = region.parent;
            verify(region);
            if (data.room === 0) {
                // Room for the status chip and the More chip, but not for the bell.
                region.maximumWidth = cell.widget.implicitWidth + 80;
                verify(region.hiddenIds.includes("notification"));
                verify(!region.hiddenIds.includes("controlcenter"));
            }
            wait(50);
            compare(cell.widget.bell, data.bell);
            compare(shownIds(cell.widget).includes("focus"), data.icon);
            if (data.room === 0) {
                verify(!region.hiddenIds.includes("controlcenter"));
                // The bell comes back with its room, and the icon goes.
                region.maximumWidth = 1000;
                tryVerify(() => !shownIds(cell.widget).includes("focus"));
                verify(!region.hiddenIds.includes("notification"));
            }
        }
        // The panel in the drawer of the bar follows the bell of the bar.
        function test_thePanelOfTheBarKnowsTheBell() {
            quietState(true);
            const host = createTemporaryObject(bellHostComponent, root, {
                width: 1000,
                height: 60,
                rightGroups: [["controlcenter"]]
            });
            verify(host);
            host.drawerSpec = {
                id: "status-icons",
                content: panelComponent,
                props: ({})
            };
            tryVerify(() => host._mountedDrawerItem !== null);
            tryCompare(host._mountedDrawerItem, "bell", "none");
            host.rightGroups = [["notification", "controlcenter"]];
            tryCompare(host._mountedDrawerItem, "bell", "shown");
        }
        // The bell at the left and the status chip in the center: the width of the center changes the
        // room at the left. At each width of the bar, the place of the bell comes to rest.
        function test_theBellDoesNotFlicker_data() {
            return [
                {
                    tag: "two icons",
                    shown: ["wifi", "audio"],
                    regions: [[["notification"]], [["controlcenter", "clock"]], []]
                },
                {
                    tag: "only the battery",
                    shown: ["battery"],
                    regions: [[["notification"]], [["controlcenter", "clock"]], []]
                },
                {
                    tag: "a battery with a narrow text",
                    shown: ["battery"],
                    percent: 1,
                    regions: [[["notification"]], [["controlcenter", "clock"]], []]
                },
                {
                    tag: "a battery with a wide text",
                    shown: ["battery"],
                    percent: 100,
                    regions: [[["notification"]], [["controlcenter", "clock"]], []]
                },
                {
                    tag: "only keep awake",
                    shown: ["awake"],
                    regions: [[["notification"]], [["controlcenter", "clock"]], []]
                },
                {
                    tag: "the status at the left",
                    shown: ["battery"],
                    regions: [[["controlcenter", "notification"]], [["clock"]], []]
                },
                {
                    tag: "both in the center",
                    shown: ["wifi", "battery"],
                    regions: [[], [["controlcenter", "notification"]], []]
                }
            ];
        }
        // Waits until the bar has no layout left to do, or the bell moved again. A fixed time for each width
        // would be most of the time of this program. A layout can ask for the next one in the event loop, and
        // each one draws a frame. So the bar rests when three turns of the loop draw none.
        function restOfTheLayout(width: int): void {
            const window = root.Window.window;
            const end = Date.now() + 5000;
            frameSpy.target = window;
            for (let quiet = 0; quiet < 3 && bellSpy.count <= 1; ++quiet) {
                verify(Date.now() < end, "the layout ends at a width of " + width);
                frameSpy.clear();
                if (isPolishScheduled(window))
                    waitForPolish(window);
                wait(0);
                if (frameSpy.count > 0)
                    quiet = -1;
            }
        }
        function test_theBellDoesNotFlicker(data) {
            quietState(true);
            service.icons = service.icons.map(icon => Object.assign({}, icon, {
                    percent: icon.id === "battery" ? data.percent ?? 82 : -1
                }));
            show(data.shown, []);
            const host = createTemporaryObject(bellHostComponent, root, {
                width: 1200,
                height: 60,
                leftGroups: data.regions[0],
                centerGroups: data.regions[1],
                rightGroups: data.regions[2]
            });
            verify(host);
            const cell = host._cellFor("controlcenter"), chip = cell.widget;
            const seen = {};
            bellSpy.target = chip;
            wait(30);
            for (let width = 1200; width >= 324; width -= 4) {
                bellSpy.clear();
                host.width = width;
                restOfTheLayout(width);
                // A new width can move the bell one time.
                verify(bellSpy.count <= 1, bellSpy.count + " changes at a width of " + width);
                compare(chip.bell, host._bellNow);
                // A chip that has no room itself does not change the layout.
                if (cell.shown)
                    seen[chip.bell] = true;
            }
            verify(seen.shown);
            verify(seen.crowded);
        }
        // BAR-07: one chip with no card. A click on any part opens quick settings
        // from the whole chip.
        function test_oneChipOpensQuickSettings() {
            const item = widget();
            const chip = control(item, "statusChip");
            const wifi = control(item, "statusIcon-wifi");
            const battery = control(item, "statusIcon-battery");
            for (const icon of [wifi, battery]) {
                mouseClick(icon);
                compare(item.requestedStatusPage, "");
                compare(item.requestAnchor, chip);
                // The host clears the anchor after use.
                item.requestAnchor = null;
            }
            compare(item.activations, 2);
            verify(!chip.active);
            item.quickSettingsOpen = true;
            verify(chip.active, "all the icons have the accent together");
            item.quickSettingsOpen = false;
            item.expandedStatusPage = "audio";
            verify(chip.active);
        }
        // A long summary ends with an ellipsis, and a screen reader hears it all.
        function test_aLongSummaryLeavesRoomForTheTitle() {
            const long = "100%, Built-in Audio Analog Stereo of the computer";
            service.overflowIcons = [
                {
                    id: "sound",
                    title: "Sound",
                    summary: long
                },
                {
                    id: "power",
                    title: "Power profile",
                    summary: "Balanced"
                }
            ];
            const item = panel("overflow");
            const row = control(item, "statusOverflow-sound");
            tryVerify(() => row.width > 200);
            verify(row.value.length < long.length && row.value.length > 4, row.value);
            compare(row.control.Accessible.description, long);
            const short = control(item, "statusOverflow-power");
            compare(short.value, "Balanced");
            compare(short.control.Accessible.description, "Balanced");
        }
        function test_theRightButtonOpensTheControlsOfAnIcon() {
            const item = widget();
            const chip = control(item, "statusChip");
            for (const id of ["wifi", "audio", "battery"]) {
                mouseClick(control(item, "statusIcon-" + id), 6, 6, Qt.RightButton);
                compare(item.requestedStatusPage, id);
                compare(item.requestAnchor, chip);
            }
            // More indicators are on than the chip shows.
            verify(control(item, "statusOverflow").visible);
            mouseClick(control(item, "statusOverflow"), 6, 6, Qt.RightButton);
            compare(item.requestedStatusPage, "overflow");
            chip.forceActiveFocus();
            keyClick(Qt.Key_F10, Qt.ShiftModifier);
            compare(item.requestedStatusPage, "overflow");
            service.overflowIcons = [];
            tryCompare(control(item, "statusOverflow"), "visible", false);
            keyClick(Qt.Key_F10, Qt.ShiftModifier);
            compare(item.requestedStatusPage, "settings");
        }
        function test_theChipTellsEachIndicator() {
            const item = widget();
            const chip = control(item, "statusChip");
            for (const entry of service.icons)
                verify(chip.Accessible.name.includes(entry.title + ": Available"), entry.id);
            verify(!chip.alert);
            // Also an indicator that the chip does not show can need attention.
            service.overflowIcons = service.overflowIcons.map(entry => entry.id === "microphone" ? Object.assign({}, entry, {
                    attention: true
                }) : entry);
            verify(chip.alert);
        }
        // The user can show an indicator always, also when it is off.
        function test_anIndicatorThatIsOffLooksOff() {
            const picture = (id, off) => {
                service.overflowIcons = [];
                service.shownIcons = service.icons.filter(entry => entry.id === id).map(entry => Object.assign({}, entry, {
                        off
                    }));
                const glyph = control(control(widget(), "statusIcon-" + id), "statusGlyph");
                return glyph.name + " " + glyph.opacity;
            };
            for (const id of ["wifi", "audio", "bluetooth", "microphone", "nightlight", "focus", "airplane", "awake"])
                verify(picture(id, true) !== picture(id, false), id);
            // Do not disturb has the picture of the bell in the bar.
            compare(picture("focus", false), "bellOff 1");
            compare(picture("nightlight", false), "bulb 1");
            compare(picture("awake", false), "cup 1");
        }
        function test_aChipWithNoIconStaysReachable() {
            service.shownIcons = [];
            service.overflowIcons = [];
            const item = widget();
            verify(item.implicitWidth >= 28);
            compare(control(item, "statusChip").icons, ["tune"]);
            mouseClick(item);
            compare(item.activations, 1);
            compare(item.requestedStatusPage, "");
        }
        function test_batteryPercentageFollowsTheSetting() {
            const item = widget();
            const percentage = control(control(item, "statusIcon-battery"), "statusPercentage");
            verify(percentage.visible);
            compare(percentage.text, "82%");
            verify(!control(control(item, "statusIcon-wifi"), "statusPercentage").visible);
            service.showBatteryPercentage = false;
            verify(!percentage.visible);
        }
        function test_menuControlsDispatchAndKeepConfirmedState() {
            const item = panel("audio");
            const mute = control(item, "statusToggle-audio");
            mouseClick(mute);
            compare(service.lastAction, "toggle");
            compare(service.lastArguments, ["audio"]);
            compare(mute.selected, false, "selection waits for the service update");
            mouseClick(control(item, "statusOutput-headphones"));
            compare(service.lastAction, "output");
            compare(service.lastArguments, ["headphones"]);
            const slider = control(item, "statusVolume");
            slider.forceActiveFocus();
            keyClick(Qt.Key_Right);
            compare(service.lastAction, "volume");
            compare(service.lastArguments, [65]);
            mouseClick(control(item, "statusDetails"));
            compare(item.requestedDetail, "audio");
        }
        function test_aScreenReaderChangesTheVolume() {
            const item = panel("audio");
            verify(screenReader.increase(control(item, "statusVolume")));
            compare(service.lastAction, "volume");
            compare(service.lastArguments, [65]);
            verify(screenReader.setValue(control(item, "statusVolume"), 30));
            compare(service.lastArguments, [30]);
            // Back to the old volume, which the service still reports.
            verify(screenReader.setValue(control(item, "statusVolume"), 64));
            compare(service.lastArguments, [64]);
            service.volume = 30;
            compare(control(item, "statusVolume").value, 64);
            service.volume = 64;
            // The service gives no answer.
            verify(screenReader.setValue(control(item, "statusVolume"), 30));
            compare(control(item, "statusVolume").value, 30);
            tryCompare(control(item, "statusVolume"), "value", 64, 1000);
            // The service refuses the value.
            service.refuses = true;
            verify(screenReader.setValue(control(item, "statusVolume"), 30));
            compare(control(item, "statusVolume").value, 64);
            service.refuses = false;
            // The service tells an error after the call.
            verify(screenReader.setValue(control(item, "statusVolume"), 30));
            compare(control(item, "statusVolume").value, 30);
            const icons = service.icons;
            service.icons = icons.map(icon => icon.id === "audio" ? Object.assign({}, icon, {
                    error: "The audio service is unavailable."
                }) : icon);
            compare(control(item, "statusVolume").value, 64);
            service.icons = icons;
            // A volume of more than 100 % comes from the service, so it gets no call.
            service.lastAction = "";
            service.volume = 150;
            compare(control(item, "statusVolume").value, 100);
            compare(service.lastAction, "");
        }
        function test_audioFocusDoesNotChangePage() {
            const item = panel("audio");
            tryCompare(control(item, "statusVolume"), "activeFocus", true);
            compare(item.page, "audio");
            keyClick(Qt.Key_Tab);
            compare(item.page, "audio");
            keyClick(Qt.Key_Space);
            compare(item.page, "audio");
            compare(service.lastAction, "toggle");
            compare(service.lastArguments, ["audio"]);
        }
        function test_unavailableMenuStillOffersDetails() {
            service.icons = service.icons.map(entry => entry.id === "wifi" ? Object.assign({}, entry, {
                    available: false,
                    error: "Radio unavailable"
                }) : entry);
            const item = panel("wifi");
            const toggle = control(item, "statusToggle-wifi");
            compare(toggle.enabled, false);
            mouseClick(toggle);
            compare(service.lastAction, "");
            mouseClick(control(item, "statusDetails"));
            compare(item.requestedDetail, "network");
            keyClick(Qt.Key_Escape);
            compare(item.closes, 1);
        }
        function test_pendingVolumeConfirmationDoesNotCancelDragging() {
            const item = panel("audio");
            const slider = control(item, "statusVolume");
            mousePress(slider, slider.width / 2, slider.height / 2);
            compare(slider.pressed, true);
            service.icons = service.icons.map(entry => entry.id === "audio" ? Object.assign({}, entry, {
                    pending: true
                }) : entry);
            compare(slider.enabled, true);
            compare(slider.pressed, true);
            mouseMove(slider, slider.width * 0.8, slider.height / 2);
            mouseRelease(slider, slider.width * 0.8, slider.height / 2);
            compare(service.lastAction, "volume");
            verify(service.lastArguments[0] > 65);
            compare(slider.pressed, false);
        }
        function test_aNewOutputEndsTheDrag() {
            const outputs = service.outputs;
            const item = panel("audio");
            const slider = control(item, "statusVolume");
            mousePress(slider, slider.width / 2, slider.height / 2);
            mouseMove(slider, slider.width * 0.7, slider.height / 2);
            const level = service.lastArguments[0];
            service.outputs = outputs.map(output => Object.assign({}, output));
            mouseMove(slider, slider.width * 0.8, slider.height / 2);
            verify(service.lastArguments[0] > level, "the same output goes on");
            service.lastArguments = [];
            service.outputs = outputs.map(output => Object.assign({}, output, {
                    selected: output.id === "headphones"
                }));
            mouseMove(slider, slider.width * 0.9, slider.height / 2);
            mouseRelease(slider, slider.width * 0.9, slider.height / 2);
            compare(service.lastArguments, [], "the new output does not get the level of the drag");
            compare(slider.value, service.volume);
            service.outputs = outputs;
        }
        function test_powerMenuUsesOnlySupportedProfiles() {
            service.powerProfiles = ["balanced", "power-saver"];
            const item = panel("power");
            compare(findChild(item, "statusProfile-performance"), null);
            mouseClick(control(item, "statusProfile-power-saver"));
            compare(service.lastAction, "profile");
            compare(service.lastArguments, ["power-saver"]);
        }
        function test_overflowCanOpenMenuAndReturn() {
            const item = panel("overflow");
            mouseClick(control(item, "statusOverflow-power"));
            tryCompare(item, "page", "power");
            mouseClick(control(item, "statusArrange"));
            tryCompare(item, "page", "settings");
            item.back();
            tryCompare(item, "page", "power");
            item.back();
            tryCompare(item, "page", "overflow");
            tryCompare(control(item, "statusOverflow-power"), "activeFocus", true);
        }
        // Only a key shows the ring of the focus.
        function test_thePointerShowsNoRing() {
            const item = panel("overflow");
            const first = control(item, "statusOverflow-microphone");
            tryCompare(first, "activeFocus", true);
            mouseClick(control(item, "statusOverflow-power"));
            tryCompare(item, "page", "power");
            mouseClick(control(item, "statusBack"));
            tryCompare(item, "page", "overflow");
            const row = control(item, "statusOverflow-power").control;
            tryCompare(row, "activeFocus", true);
            verify(!row.visualFocus, "a click goes back with no ring");
            keyClick(Qt.Key_Home);
            verify(control(item, "statusOverflow-microphone").control.visualFocus, "a key shows the ring");
            mouseClick(control(item, "statusArrange"));
            tryCompare(item, "page", "settings");
            const old = control(item, "statusLater-wifi");
            // The rows of the new page have their positions after the next frame.
            waitForItemPolished(findChild(item, "statusRows").parent);
            waitForItemPolished(findChild(item, "statusRows"));
            mouseClick(old);
            wait(0);
            const again = control(item, "statusLater-wifi");
            compare(again, old);
            verify(again.activeFocus);
            verify(!again.visualFocus, "a click moves an icon with no ring");
            again.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            wait(0);
            compare(findChild(item, "statusLater-wifi"), again);
            verify(again.visualFocus, "a key moves an icon with the ring");
        }
        function test_aKeyShowsTheRingOnThePageThatItOpens() {
            const widget = createTemporaryObject(widgetComponent, root);
            const button = control(widget, "statusOverflow");
            waitForRendering(widget);
            mouseClick(button);
            compare(widget.openReason, Qt.OtherFocusReason);
            wait(0);
            button.forceActiveFocus();
            keyClick(Qt.Key_Space);
            compare(widget.openReason, Qt.TabFocusReason);
            widget.visible = false;
            const item = createTemporaryObject(panelComponent, root, {
                page: "overflow",
                focusReason: widget.openReason
            });
            tryVerify(() => control(item, "statusOverflow-microphone").control.visualFocus);
            control(item, "statusOverflow-power").forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            tryCompare(item, "page", "power");
            tryVerify(() => control(item, "statusProfile-power-saver").control.visualFocus);
        }
        // The menu of the More chip gives the chip that it hides its reason.
        function test_theOverflowMenuGivesTheChipItsReason() {
            const host = createTemporaryObject(hostComponent, root);
            const widget = host._cellFor("controlcenter").widget;
            host._activateHidden("controlcenter", false);
            compare(widget.activations, 1);
            compare(widget.openReason, Qt.TabFocusReason);
            host._activateHidden("controlcenter", true);
            compare(widget.openReason, Qt.OtherFocusReason);
        }
        // The last event decides, and not the reason of the focus.
        function test_theChoiceKeepsTheRingOfItsEvent() {
            const item = panel("settings");
            const reasons = [];
            const policy = control(item, "statusVisibility-wifi");
            const row = policy.parent;
            row.chosen.connect((index, reason) => reasons.push(reason));
            policy.forceActiveFocus(Qt.MouseFocusReason);
            keyClick(Qt.Key_End);
            compare(reasons, [Qt.TabFocusReason]);
            wait(0);
            policy.forceActiveFocus(Qt.TabFocusReason);
            policy.activated(0);
            compare(reasons, [Qt.TabFocusReason, Qt.OtherFocusReason]);
        }
        // The boxes of the list have one width, with room for the widest choice of all rows.
        function test_theChoicesShowTheirWholeNames() {
            service.icons = service.icons.map(icon => Object.assign({}, icon, icon.id === "power" ? {
                    condition: "When not balanced",
                    visibility: "auto"
                } : {}));
            const item = panel("settings");
            const box = control(item, "statusVisibility-power");
            compare(box.displayText, "When not balanced");
            verify(!box.contentItem.truncated, "the name is not cut");
            compare(control(item, "statusVisibility-wifi").width, box.width);
            box.popup.open();
            tryVerify(() => box.popup.opened && box.popup.contentItem.itemAtIndex(1) !== null);
            const row = box.popup.contentItem.itemAtIndex(1);
            verify(row.contentItem.implicitWidth <= row.availableWidth, "the name in the list is not cut");
            box.popup.close();
        }
        function test_settingsDispatchPreferencesAndBoundLongContent() {
            const item = panel("settings");
            const limit = control(item, "statusLimit");
            compare(limit.value, 4);
            limit.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Right);
            compare(service.lastAction, "limit");
            compare(service.lastArguments, [5]);
            compare(limit.value, 4, "the choice waits for the service");
            service.maxVisible = 5;
            compare(limit.value, 5);
            mouseClick(control(item, "statusBatteryPercentage"));
            compare(service.lastAction, "percentage");
            compare(service.lastArguments, [false]);
            const policy = control(item, "statusVisibility-wifi");
            policy.forceActiveFocus();
            keyClick(Qt.Key_End);
            compare(service.lastAction, "visibility");
            compare(service.lastArguments, ["wifi", "hidden"]);
            const later = control(item, "statusLater-wifi");
            mouseClick(later);
            compare(service.lastAction, "move");
            compare(service.lastArguments, ["wifi", 1]);
            wait(0);
            compare(findChild(item, "statusLater-wifi"), later);
            verify(later.activeFocus, "the next press moves it again");
            item.maximumHeight = 420;
            const scroll = control(item, "statusScroll");
            tryVerify(() => scroll.contentHeight > scroll.height);
            verify(item.implicitHeight <= 420);
            control(item, "statusVisibility-power").forceActiveFocus();
            tryVerify(() => scroll.contentY > 0);
            mouseClick(control(item, "statusReset"));
            compare(service.lastAction, "reset");
            keyClick(Qt.Key_Escape);
            compare(item.closes, 1);
        }
        // The page has the lines and the distances of its story.
        function test_theSettingsHaveTheLinesOfTheStory() {
            const item = panel("settings");
            // Room for the whole page, so that it does not scroll.
            item.maximumHeight = 1000;
            const preview = control(item, "statusPreview");
            compare(preview.border.width, 1);
            compare(preview.parent.border.width, 1);
            compare(control(item, "statusVisibility-wifi").width, 159);
            const line = control(item, "statusVisibleIcons").children[0];
            verify(line.visible, "a line is below the preview");
            const rows = control(item, "statusRows");
            const reset = control(item, "statusReset");
            tryVerify(() => reset.mapToItem(item, 0, 0).y - rows.mapToItem(item, 0, rows.height).y === 8, 5000, "the button is one gap below the list");
            compare(item.height - reset.mapToItem(item, 0, reset.height).y, 12);
            const last = control(item, "statusLine-" + service.icons[service.icons.length - 1].id);
            verify(last.visible, "a line closes the list");
        }
        // At the end of the list, the button that still works gets the focus.
        function test_theLastStepFocusesTheOtherButton() {
            const item = panel("settings");
            service.moveIcon("wifi", service.icons.length - 2);
            const later = control(item, "statusLater-wifi");
            later.forceActiveFocus();
            keyClick(Qt.Key_Space);
            compare(service.icons[service.icons.length - 1].id, "wifi");
            tryVerify(() => {
                const earlier = findChild(item, "statusEarlier-wifi");
                return earlier !== null && earlier.activeFocus;
            }, 5000, "the other button has the focus");
            compare(control(item, "statusLater-wifi").enabled, false);
            // A step up keeps the focus on the button for a step up.
            const earlier = control(item, "statusEarlier-wifi");
            keyClick(Qt.Key_Space);
            compare(service.lastArguments, ["wifi", -1]);
            wait(0);
            compare(findChild(item, "statusEarlier-wifi"), earlier);
            verify(earlier.activeFocus, "the next press moves it again");
        }
        function test_theFirstStepFocusesTheOtherButton() {
            const item = panel("settings");
            service.moveIcon("wifi", 1);
            control(item, "statusEarlier-wifi").forceActiveFocus();
            keyClick(Qt.Key_Space);
            compare(service.icons[0].id, "wifi");
            tryVerify(() => {
                const later = findChild(item, "statusLater-wifi");
                return later !== null && later.activeFocus;
            }, 5000, "the other button has the focus");
            compare(control(item, "statusEarlier-wifi").enabled, false);
        }
        function test_settingsSaveErrorRemainsVisibleUntilServiceRecovery() {
            const item = panel("settings");
            const notice = control(item, "statusSettingsError");
            compare(notice.visible, false);
            service.error = "The settings could not be saved.";
            compare(notice.visible, true);
            compare(notice.text, service.error);
            service.error = "";
            compare(notice.visible, false);
        }

        // The texts of the design, and no line above the name.
        function test_theTextsOfThePanel() {
            const texts = item => {
                const out = [];
                const walk = node => {
                    if (node.visible === false)
                        return;
                    if (typeof node.text === "string" && node.font !== undefined && typeof node.clicked !== "function" && node.text !== "")
                        out.push(node.text);
                    for (const child of node.children || [])
                        walk(child);
                };
                walk(item);
                return out;
            };
            const settings = texts(panel("settings"));
            compare(settings.slice(0, 2), ["Status icons", "In the bar"]);
            for (const text of ["Visible icons", "Battery percentage", "Indicators"])
                verify(settings.includes(text), text);
            service.overflowIcons = [];
            const overflow = panel("overflow");
            compare(texts(overflow)[0], "More status");
            const empty = control(overflow, "statusOverflowEmpty");
            verify(empty.visible);
            compare(empty.text, "All visible icons fit in the bar.");
        }
        // The card shows what the bar shows now.
        function test_thePreviewFollowsTheIcons() {
            const item = panel("settings");
            // Room for the whole page, so that it does not scroll.
            item.maximumHeight = 1000;
            const preview = control(item, "statusPreview");
            const wide = preview.width;
            service.shownIcons = service.icons.slice(0, 2);
            tryVerify(() => preview.width < wide);
        }
        function test_batteryMenuOffersPowerSaver() {
            const item = panel("battery");
            const saver = control(item, "statusUsePowerSaver");
            verify(saver.visible && !saver.selected);
            mouseClick(saver);
            compare(service.lastArguments, ["power-saver"]);
            service.powerProfiles = ["balanced"];
            verify(!saver.enabled);
        }
    }
}
