// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import "../../../tests/qml/FocusChecks.js" as FocusChecks

// The rows of a list that a service makes again keep the focus of the keyboard. The tray has its tests in tst_tray.qml,
// and the pages of the quick settings in tst_quick_services.qml.
TestCase {
    id: tests

    name: "ListFocus"
    when: windowShown
    visible: true
    width: 900
    height: 900

    QtObject {
        id: status

        property var icons: []
        readonly property var shownIcons: []
        readonly property var overflowIcons: icons
        property int maxVisible: 4
        property bool showBatteryPercentage: true
        property int volume: 64
        property bool muted: false
        property bool audioAvailable: true
        property string error: ""
        property var outputs: []
        property string powerProfile: "balanced"
        property var powerProfiles: ["power-saver", "balanced"]
        property bool powerAvailable: true
        property bool powerPending: false
        property string powerError: ""
        property string performanceDegraded: ""
        function refreshPower() {
        }
    }
    Component {
        id: statusComponent

        StatusIconsPanel {
            controller: status
            width: implicitWidth
            height: implicitHeight
        }
    }
    Component {
        id: powerComponent

        PowerProfilesPanel {
            width: 410
            height: 760
            controller: status
        }
    }
    Component {
        id: windowsComponent

        AppWindowsPanel {}
    }
    Component {
        id: overflowComponent

        AppOverflowPanel {}
    }
    Component {
        id: mapComponent

        QtObject {
            property int mode: 0
            property int currentDesktop: 0
            property var lens: null
            property real aspect: 16 / 9
            property var menuModel: []
            property rect workArea
            property var windows: []
            property var cells: []
            property string modeFault
            property int refusedMode: -1
            signal changed
            function refreshMenu() {
            }
        }
    }
    Component {
        id: paneComponent

        MapPane {
            width: 520
            height: 700
            menuFocused: true
        }
    }
    Component {
        id: toastComponent

        ToastDrawerCard {
            width: 400
            height: implicitHeight
        }
    }

    function icon(id, over) {
        return Object.assign({
            id,
            title: id,
            description: "Details",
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
            detailId: id,
            visibility: "always"
        }, over);
    }

    function make(component, properties) {
        const item = createTemporaryObject(component, tests, properties);
        verify(item);
        waitForRendering(item);
        return item;
    }

    // The control with the focus, which a key gives to `item`.
    function focusOn(item) {
        verify(item);
        item.forceActiveFocus(Qt.TabFocusReason);
        const focused = tests.Window.window.activeFocusItem;
        verify(FocusChecks.itemsUnder(item, node => node === focused).length === 1 || focused === item);
        return focused;
    }

    function named(item, name) {
        return FocusChecks.itemsUnder(item, node => node.visible && typeof node.clicked === "function" && node.Accessible.name === name)[0] ?? null;
    }

    function init() {
        status.icons = ["wifi", "audio", "battery", "bluetooth", "power"].map(id => icon(id));
        status.outputs = ["Speakers", "Headphones"].map((name, i) => ({
                    id: name,
                    name,
                    selected: i === 0
                }));
        status.powerProfiles = ["power-saver", "balanced"];
        status.powerAvailable = true;
    }

    function test_aNewStateLeavesTheHiddenStatusIcons() {
        const panel = make(statusComponent, {
            page: "overflow"
        });
        const focused = focusOn(findChild(panel, "statusOverflow-battery"));
        status.icons = [icon("wifi"), icon("battery", {
                summary: "81%",
                percent: 81
            }), icon("bluetooth")];
        verify(focused.activeFocus);
        compare(findChild(panel, "statusOverflow-battery").spokenValue, "81%");
        status.icons = [icon("wifi"), icon("bluetooth")];
        verify(findChild(panel, "statusOverflow-bluetooth").activeFocus);
    }

    function test_aNewStateLeavesTheSettingsOfTheStatusIcons() {
        const panel = make(statusComponent, {
            page: "settings"
        });
        const focused = focusOn(findChild(panel, "statusVisibility-battery"));
        status.icons = [icon("wifi"), icon("audio"), icon("battery", {
                percent: 81
            }), icon("bluetooth")];
        verify(focused.activeFocus);
        // The rows below go away, so this one is the last.
        const later = focusOn(findChild(panel, "statusLater-battery"));
        status.icons = status.icons.slice(0, 3);
        verify(!later.enabled);
        tryVerify(() => findChild(panel, "statusEarlier-battery").activeFocus);
        status.icons = [icon("battery")];
        tryVerify(() => findChild(panel, "statusVisibility-battery").activeFocus);
    }

    function test_aNewStateLeavesTheOutputs() {
        const panel = make(statusComponent, {
            page: "audio"
        });
        const focused = focusOn(findChild(panel, "statusOutput-Headphones"));
        status.outputs = ["Display", "Speakers", "Headphones"].map(name => ({
                    id: name,
                    name,
                    selected: name === "Headphones"
                }));
        verify(focused.activeFocus);
        verify(findChild(panel, "statusOutput-Headphones").selected);
        status.outputs = status.outputs.slice(0, 2);
        verify(findChild(panel, "statusOutput-Speakers").activeFocus);
        status.outputs = [];
        verify(findChild(panel, "statusDetails").activeFocus, "no output is left");
    }

    function test_aNewProfileLeavesTheProfilesOfTheMenu() {
        const panel = make(statusComponent, {
            page: "power"
        });
        const focused = focusOn(findChild(panel, "statusProfile-balanced"));
        status.powerProfiles = ["power-saver", "balanced", "performance"];
        verify(focused.activeFocus);
    }

    function test_aNewProfileLeavesThePageOfTheProfiles() {
        const panel = make(powerComponent);
        const focused = focusOn(FocusChecks.itemsUnder(panel, node => node.radio === true)[1]);
        status.powerProfiles = ["power-saver", "balanced", "performance"];
        verify(focused.activeFocus);
        status.powerAvailable = false;
        verify(!focused.activeFocus, "the hidden row takes no key");
    }

    function app(over) {
        return Object.assign({
            id: "editor",
            name: "Editor",
            iconName: "edit",
            running: true,
            pinned: false,
            windowList: ["One", "Two", "Three"].map((title, i) => ({
                        id: "w" + i,
                        title,
                        focused: i === 0
                    }))
        }, over);
    }

    function test_aNewTitleLeavesTheWindowsOfAnApp() {
        const panel = make(windowsComponent, {
            app: app()
        });
        const windows = app().windowList;
        for (const button of ["Two", "Close Two"]) {
            panel.app = app();
            const focused = focusOn(named(panel, button));
            panel.app = app({
                windowList: [windows[0], Object.assign({}, windows[1], {
                        title: "Two *"
                    }), windows[2]]
            });
            verify(focused.activeFocus, button);
            compare(focused.Accessible.name, button + " *");
            // The window goes away.
            panel.app = app({
                windowList: [windows[0], windows[2]]
            });
            verify(named(panel, "Three").activeFocus, "the next window after " + button);
            panel.app = app({
                running: false,
                windowList: []
            });
            verify(named(panel, "Open").activeFocus, "no window is left after " + button);
        }
    }

    // Two windows can have no id, and the titles of an app with no list of windows have none.
    function test_windowsWithNoId() {
        const panel = make(windowsComponent, {
            app: app()
        });
        const list = titles => app({
                windowList: titles.map(title => ({
                            id: "",
                            title
                        }))
            });
        const titles = () => FocusChecks.itemsUnder(panel, node => node.modelData !== undefined && node.height === 0 === false && FocusChecks.itemsUnder(node, inner => String(inner.Accessible.name).startsWith("Close ")).length > 0).map(node => node.modelData.title);
        panel.app = list(["One", "Two"]);
        compare(titles(), ["One", "Two"]);
        const focused = focusOn(named(panel, "One"));
        panel.app = list(["Two", "One"]);
        compare(titles(), ["Two", "One"]);
        verify(focused.activeFocus);
        panel.app = list(["Two"]);
        compare(titles(), ["Two"]);
        verify(named(panel, "Two").activeFocus);
    }

    function test_aNewStateLeavesTheActionsOfAnApp() {
        const panel = make(windowsComponent, {
            app: app()
        });
        const focused = focusOn(named(panel, "Pin"));
        panel.app = app({
            pinned: true
        });
        verify(focused.activeFocus);
        compare(focused.Accessible.name, "Unpin");
        const quit = focusOn(named(panel, "Quit"));
        verify(quit.activeFocus);
        panel.app = app({
            running: false,
            windowList: []
        });
        verify(named(panel, "Pin").activeFocus, "an action that goes away");
        panel.app = app({
            id: "browser"
        });
        verify(!named(panel, "Pin").activeFocus, "a different app");
    }

    function test_aNewStateLeavesTheHiddenApps() {
        const entry = (id, over) => Object.assign({
                id,
                name: id,
                iconName: "edit",
                running: true,
                count: 0
            }, over);
        const panel = make(overflowComponent, {
            hiddenApps: [entry("Files"), entry("Mail"), entry("Web")]
        });
        const focused = focusOn(named(panel, "Mail"));
        panel.hiddenApps = [entry("Files"), entry("Mail", {
                count: 3
            }), entry("Web")];
        verify(focused.activeFocus);
        compare(focused.badgeCount, 3);
        // One app can have an entry for each of its windows.
        panel.hiddenApps = [entry("Mail", {
                name: "Mail one",
                windowId: "1"
            }), entry("Mail", {
                name: "Mail two",
                windowId: "2"
            }), entry("Web")];
        const second = focusOn(named(panel, "Mail two"));
        panel.hiddenApps = [entry("Mail", {
                name: "Mail two",
                windowId: "2"
            }), entry("Mail", {
                name: "Mail one",
                windowId: "1"
            }), entry("Web")];
        verify(second.activeFocus);
        compare(second.Accessible.name, "Mail two");
        // A pinned app with one window has no entry for a window.
        panel.hiddenApps = [entry("Files"), entry("Mail"), entry("Web")];
        verify(named(panel, "Mail").activeFocus);
        panel.hiddenApps = [entry("Files"), entry("Mail", {
                name: "Mail one",
                windowId: "1"
            }), entry("Mail", {
                name: "Mail two",
                windowId: "2"
            }), entry("Web")];
        verify(named(panel, "Mail one").activeFocus);
    }

    function test_aNewStateLeavesTheLayouts() {
        const layout = (id, current) => ({
                    kind: "layout",
                    id,
                    name: id,
                    current
                });
        const verb = {
            kind: "verb",
            id: "snapAll"
        };
        const map = createTemporaryObject(mapComponent, tests, {
            menuModel: [layout("Grid", true), layout("Columns", false), verb]
        });
        const pane = make(paneComponent, {
            map
        });
        const row = text => FocusChecks.itemsUnder(pane, node => node.objectName === "map-pane-menu-choice" && node.text === text)[0];
        const focused = focusOn(row("Columns").children[0]);
        map.menuModel = [layout("New", false), layout("Grid", false), layout("Columns", true), verb];
        verify(focused.activeFocus, "a layout");
        verify(row("Columns").selected);
        map.menuModel = [layout("New", false), layout("Grid", false), verb];
        verify(row("Grid").children[0].activeFocus, "a layout that goes away");
        const action = focusOn(row("Snap all windows").children[0]);
        map.menuModel = [layout("Grid", false),
            {
                kind: "verb",
                id: "snapAll"
            },
            {
                kind: "modeAction",
                id: "edit",
                name: "Edit"
            }
        ];
        verify(action.activeFocus, "an action");
    }

    function test_aNewTextLeavesTheActionsOfAToast() {
        const message = (body, keys) => ({
                    id: 4,
                    appName: "Chat",
                    summary: "Message",
                    body,
                    actions: keys.map(key => ({
                                key,
                                label: key
                            }))
                });
        const card = make(toastComponent, {
            notification: message("One", ["open", "mute"])
        });
        const focused = focusOn(findChild(card, "toastAction-mute"));
        card.notification = message("Two", ["open", "later", "mute"]);
        verify(focused.activeFocus);
        card.notification = Object.assign(message("Three", ["open", "mute"]), {
            id: 5
        });
        verify(!findChild(card, "toastAction-mute").activeFocus, "a different message");
        verify(!findChild(card, "toastAction-open").activeFocus, "a different message");
    }
}
