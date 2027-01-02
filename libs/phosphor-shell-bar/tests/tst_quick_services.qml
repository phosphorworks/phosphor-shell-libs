// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Service.UPower
import Phosphor.Bar
import Phosphor.Design as Design
import Phosphor.Service.Network

TestCase {
    id: testCase
    name: "QuickServicePanels"
    when: windowShown

    QtObject {
        id: mockController
        property bool nightLightAvailable: true
        property bool nightLightScheduleAvailable: true
        property bool nightLightEnabled: true
        property bool nightLightRunning: true
        property bool nightLightInhibited: false
        property bool nightLightPaused: false
        property int nightLightTemperature: 4500
        property bool refusesTemperature: false
        property string nightLightSchedule: "automatic"
        property string nightLightMorning: "07:00"
        property string nightLightEvening: "21:00"
        property bool nightLightPending: false
        property string nightLightError: ""
        property bool powerAvailable: true
        property string powerProfile: "balanced"
        property var powerProfiles: ["balanced", "power-saver", "performance"]
        property string performanceDegraded: ""
        property bool powerPending: false
        property string powerError: ""
        property bool available: true
        property bool enabled: false
        property bool pending: false
        property string error: ""
        property bool wifiAvailable: true
        property bool wifiEnabled: true
        property bool wifiHardwareEnabled: true
        property bool bluetoothAvailable: true
        property bool bluetoothEnabled: true
        property bool wwanAvailable: false
        property bool wwanEnabled: false
        property bool wwanHardwareEnabled: true
        property bool restoreAvailable: false
        property string lastAction: ""
        property var lastArguments: []
        function record(action, values) {
            lastAction = action;
            lastArguments = values;
        }
        function refreshNightLight() {
            record("refreshNightLight", []);
        }
        function setNightLightEnabled(value) {
            record("nightLightEnabled", [value]);
        }
        function setNightLightTemperature(value) {
            record("temperature", [value]);
            // As the service, it answers in the call.
            if (!refusesTemperature)
                nightLightTemperature = value;
        }
        function setNightLightSchedule(value) {
            record("schedule", [value]);
        }
        function setNightLightTimes(morning, evening) {
            record("times", [morning, evening]);
        }
        function toggleNightLightPause() {
            record("pause", []);
        }
        function refreshPower() {
            record("refreshPower", []);
        }
        function setPowerProfile(value) {
            record("profile", [value]);
        }
        function refresh() {
            record("refreshRadios", []);
        }
        function setEnabled(value) {
            record("airplane", [value]);
        }
        function setWifiEnabled(value) {
            record("wifi", [value]);
        }
        function setBluetoothEnabled(value) {
            record("bluetooth", [value]);
        }
        function setWwanEnabled(value) {
            record("wwan", [value]);
        }
        function restoreRadios() {
            record("restore", []);
        }
    }
    QtObject {
        id: mockBattery
        property bool available: true
        property bool pending: false
        property var displayDevice: ({
                isPresent: true,
                percentage: 82,
                state: UPowerDevice.Discharging,
                timeToEmpty: 12000,
                timeToFull: 0
            })
    }
    Component {
        id: nightLightComponent
        NightLightPanel {
            controller: mockController
        }
    }
    Component {
        id: timedComponent
        TimedPanel {
            title: "Do not disturb"
            offersTomorrow: true
            property var asked: []
            onToggled: on => asked = asked.concat([on])
            onPicked: choice => asked = asked.concat([choice])
        }
    }
    Component {
        id: powerComponent
        PowerProfilesPanel {
            controller: mockController
            serviceHost: mockBattery
        }
    }
    Component {
        id: airplaneComponent
        AirplanePanel {
            controller: mockController
        }
    }
    Component {
        id: networkPanelComponent
        NetworkPanel {}
    }
    Component {
        id: bluetoothPanelComponent
        BluetoothPanel {}
    }

    function cleanup() {
        pluralForms.drop();
    }

    function init() {
        mockController.nightLightAvailable = true;
        mockController.nightLightScheduleAvailable = true;
        mockController.nightLightEnabled = true;
        mockController.nightLightRunning = true;
        mockController.nightLightInhibited = false;
        mockController.nightLightPaused = false;
        mockController.nightLightTemperature = 4500;
        mockController.refusesTemperature = false;
        mockController.nightLightSchedule = "automatic";
        mockController.nightLightMorning = "07:00";
        mockController.nightLightEvening = "21:00";
        mockController.nightLightPending = false;
        mockController.powerAvailable = true;
        mockController.powerProfiles = ["balanced", "power-saver", "performance"];
        mockController.performanceDegraded = "";
        mockController.powerPending = false;
        mockController.available = true;
        mockController.enabled = false;
        mockController.pending = false;
        mockController.wifiHardwareEnabled = true;
        mockController.wwanAvailable = false;
        mockController.restoreAvailable = false;
        mockController.lastAction = "";
        mockController.lastArguments = [];
    }

    function panel(component) {
        const item = createTemporaryObject(component, testCase.parent, {
            width: 410,
            height: 760
        });
        verify(item);
        return item;
    }

    function test_unavailable_night_light_keeps_controls_inactive() {
        mockController.nightLightAvailable = false;
        const item = panel(nightLightComponent);
        compare(findChild(item, "nightLightToggle").enabled, false);
        mockController.nightLightAvailable = true;
        compare(findChild(item, "nightLightToggle").enabled, true);
        mockController.nightLightPending = true;
        compare(findChild(item, "nightLightToggle").enabled, false);
        compare(findChild(item, "nightLightTemperature").enabled, false);
    }

    function test_missing_schedule_service_keeps_manual_control() {
        mockController.nightLightScheduleAvailable = false;
        const item = panel(nightLightComponent);
        const schedule = findChild(item, "nightLightSchedule");
        compare(schedule.enabled, true);
        compare(schedule.options.map(option => option.value), ["manual"]);
        mockController.nightLightScheduleAvailable = true;
        compare(schedule.options.map(option => option.value), ["automatic", "custom", "manual"]);
        schedule.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        compare(mockController.lastArguments, ["custom"]);
        // The controller did not take it, so the control shows the old choice.
        compare(schedule.value, "automatic");
    }

    function test_custom_hours_validate_and_preserve_morning_evening_order() {
        mockController.nightLightSchedule = "custom";
        const item = panel(nightLightComponent);
        const start = findChild(item, "nightLightEvening");
        const end = findChild(item, "nightLightMorning");
        const save = findChild(item, "nightLightSaveHours");
        start.text = "07:00";
        compare(save.enabled, false, "equal endpoints cannot form a schedule");
        start.text = "25:00";
        compare(save.enabled, false, "invalid clock values cannot be submitted");
        start.text = "22:15";
        end.text = "06:45";
        compare(save.enabled, true);
        save.clicked();
        compare(mockController.lastAction, "times");
        compare(mockController.lastArguments, ["06:45", "22:15"]);
    }

    // A back request gives its reason: Tab after a key, so that the focus
    // goes back with its ring, and Other after a click.
    function test_aBackRequestGivesItsReason() {
        const item = panel(nightLightComponent);
        waitForRendering(item);
        const back = findChild(item, "detailBack");
        const reasons = [];
        item.backRequested.connect(() => reasons.push(item.backReason));
        mouseClick(back);
        // The back button keeps the reason of its focus: move the focus away
        // first.
        findChild(item, "nightLightToggle").forceActiveFocus(Qt.TabFocusReason);
        back.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        keyClick(Qt.Key_Escape);
        compare(reasons, [Qt.OtherFocusReason, Qt.TabFocusReason, Qt.TabFocusReason]);
    }

    // The reason of a back request comes from how the user pressed the back
    // button, not from the reason of its focus. A page gets its focus with no
    // key, so Space on the back button of a new page is still the keyboard.
    // A click on a back button that Tab reached is still the pointer.
    function test_aKeyOnTheBackButtonOfANewPageIsTheKeyboard() {
        const item = panel(nightLightComponent);
        waitForRendering(item);
        const back = findChild(item, "detailBack");
        const reasons = [];
        item.backRequested.connect(() => reasons.push(item.backReason));
        tryVerify(() => back.activeFocus, 1000, "the back button of a new page has the focus");
        keyClick(Qt.Key_Space);
        compare(reasons, [Qt.TabFocusReason], "Space on the back button is the keyboard");
    }

    // Return and Enter on the back button go back as Space does, with the
    // reason of the keyboard.
    function test_returnOnTheBackButtonGoesBack() {
        const item = panel(nightLightComponent);
        waitForRendering(item);
        const back = findChild(item, "detailBack");
        const reasons = [];
        item.backRequested.connect(() => reasons.push(item.backReason));
        tryVerify(() => back.activeFocus, 1000, "the back button of a new page has the focus");
        keyClick(Qt.Key_Return);
        keyClick(Qt.Key_Enter);
        compare(reasons, [Qt.TabFocusReason, Qt.TabFocusReason]);
    }

    function test_aHeldKeyGoesBackOneTime() {
        const item = panel(nightLightComponent);
        waitForRendering(item);
        const back = findChild(item, "detailBack");
        let times = 0;
        item.backRequested.connect(() => ++times);
        tryVerify(() => back.activeFocus);
        for (const key of [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space]) {
            times = 0;
            heldKey.hold(item, key);
            compare(times, 1);
        }
    }

    function test_aClickOnABackButtonThatTabReachedIsThePointer() {
        const item = panel(nightLightComponent);
        waitForRendering(item);
        const back = findChild(item, "detailBack");
        const reasons = [];
        item.backRequested.connect(() => reasons.push(item.backReason));
        findChild(item, "nightLightToggle").forceActiveFocus(Qt.TabFocusReason);
        back.forceActiveFocus(Qt.TabFocusReason);
        verify(back.visualFocus);
        mouseClick(back);
        compare(reasons, [Qt.OtherFocusReason], "a click on a back button that Tab reached is the pointer");
    }

    function test_temperature_keyboard_uses_the_service() {
        const item = panel(nightLightComponent);
        const slider = findChild(item, "nightLightTemperature");
        slider.forceActiveFocus();
        // To the right is warmer, which is a lower temperature.
        keyClick(Qt.Key_Right);
        compare(mockController.lastAction, "temperature");
        compare(mockController.lastArguments, [4400]);
        compare(slider.Accessible.description, "4400 K");
    }

    function test_a_screen_reader_changes_the_temperature() {
        const item = panel(nightLightComponent);
        const slider = findChild(item, "nightLightTemperature");
        verify(screenReader.increase(slider));
        compare(mockController.lastAction, "temperature");
        compare(mockController.lastArguments, [4400]);
        // 3500 K is 3000 steps of 1 K from the coldest end.
        verify(screenReader.setValue(slider, 3000));
        compare(mockController.lastArguments, [3500]);
        // A temperature out of the range comes from the service, so it gets no call.
        mockController.lastAction = "";
        mockController.nightLightTemperature = 900;
        compare(slider.value, 5500);
        compare(mockController.lastAction, "");
    }

    function test_a_refused_temperature_goes_back_at_once() {
        const item = panel(nightLightComponent);
        const slider = findChild(item, "nightLightTemperature");
        const before = slider.value;
        mockController.refusesTemperature = true;
        verify(screenReader.setValue(slider, 3000));
        compare(mockController.lastArguments, [3500]);
        compare(slider.value, before);
    }

    function test_the_power_page_shows_the_battery() {
        const item = panel(powerComponent);
        const line = findChild(item, "powerBattery");
        const details = findChild(item, "powerBatteryDetails");
        verify(line.visible);
        compare(line.Accessible.name, "Battery charge 82 percent, 3 h 20 min");
        compare(findChild(item, "powerBatteryLevel").value, 0.82);
        compare(details.value, "82%");
        const reading = mockBattery.displayDevice;
        mockBattery.displayDevice = Object.assign({}, reading, {
            state: UPowerDevice.Charging,
            timeToFull: 2400
        });
        compare(line.Accessible.name, "Battery charge 82 percent, Full in 40 min");
        compare(findChild(item, "powerBatteryLevel").color, Design.Theme.success);
        mockBattery.displayDevice = Object.assign({}, reading, {
            percentage: 9,
            timeToEmpty: 0
        });
        compare(line.Accessible.name, "Battery charge 9 percent");
        compare(findChild(item, "powerBatteryLevel").color, Design.Theme.warning);
        mockBattery.available = false;
        verify(!line.visible, "no service, no line");
        mockBattery.available = true;
        mockBattery.displayDevice = Object.assign({}, reading, {
            isPresent: false
        });
        verify(!line.visible, "a computer with no battery has no line");
        compare(details.value, "");
        mockBattery.displayDevice = reading;
    }
    // The page asks, and it shows only the state of the host.
    function test_the_times_of_a_setting() {
        const item = panel(timedComponent);
        const row = choice => findChild(item, "timedChoice-" + choice);
        const choices = ["30", "60", "120", "tomorrow", "always"];
        const state = () => choices.concat(["other"]).filter(choice => row(choice).visible && row(choice).selected).map(choice => row(choice).text + "|" + row(choice).value);
        const toggle = findChild(item, "timedToggle");
        compare(toggle.Accessible.name, "Do not disturb");
        compare(state(), []);
        // A press goes to the place of a row, so the column must have placed them.
        tryVerify(() => row("always").mapToItem(item, 0, 0).y > row("tomorrow").mapToItem(item, 0, 0).y);
        mouseClick(toggle);
        for (const choice of choices)
            mouseClick(row(choice));
        compare(item.asked, [true].concat(choices));
        compare(toggle.on, false);
        compare(state(), []);

        item.on = true;
        compare(state(), ["Until I turn it off|"]);
        item.asked = [];
        mouseClick(toggle);
        compare(item.asked, [false]);
        item.until = new Date(2026, 11, 27, 12, 24);
        item.choice = "120";
        compare(state(), ["2 hours|Ends 12:24"]);
        item.choice = "tomorrow";
        compare(state(), ["Until tomorrow|Ends 12:24"]);
        // A command gave 45 minutes.
        item.choice = "45";
        compare(state(), ["Until 12:24|"]);
        // Off has no row, also when the host still has the end.
        item.on = false;
        compare(state(), []);

        item.offersTomorrow = false;
        compare(findChild(item, "timedChoice-tomorrow"), null);
    }
    function test_the_arrow_keys_move_between_the_times() {
        const item = panel(timedComponent);
        const row = choice => findChild(item, "timedChoice-" + choice);
        row("30").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Up);
        verify(row("30").activeFocus);
        keyClick(Qt.Key_Down);
        verify(row("60").activeFocus);
        verify(row("60").visualFocus);
        keyClick(Qt.Key_Space);
        compare(item.asked, ["60"]);
        // The row of another time is one of them.
        item.on = true;
        item.choice = "45";
        item.until = new Date(2026, 11, 27, 12, 24);
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Up);
        verify(row("other").activeFocus);
        keyClick(Qt.Key_Down);
        verify(row("30").activeFocus);
    }
    function test_degraded_performance_remains_selectable() {
        mockController.performanceDegraded = "high-operating-temperature";
        const item = panel(powerComponent);
        const performance = findChild(item, "powerProfile-performance");
        verify(performance);
        compare(performance.enabled, true);
        performance.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(mockController.lastAction, "profile");
        compare(mockController.lastArguments, ["performance"]);
    }

    function test_profiles_follow_device_capabilities_and_pending_requests() {
        mockController.powerProfiles = ["balanced", "power-saver"];
        const item = panel(powerComponent);
        compare(findChild(item, "powerProfile-performance"), null);
        verify(findChild(item, "powerProfile-power-saver"));
        mockController.powerPending = true;
        compare(findChild(item, "powerProfile-balanced").enabled, false);
        compare(findChild(item, "powerProfile-power-saver").enabled, false);
    }

    function test_airplane_radios_respect_hardware_and_available_devices() {
        mockController.wifiHardwareEnabled = false;
        const item = panel(airplaneComponent);
        compare(findChild(item, "airplaneWifi").enabled, false);
        compare(findChild(item, "airplaneBluetooth").enabled, true);
        compare(findChild(item, "airplaneMobileBroadband").visible, false);
        mockController.wwanAvailable = true;
        compare(findChild(item, "airplaneMobileBroadband").visible, true);
        mockController.pending = true;
        compare(findChild(item, "airplaneToggle").enabled, false);
        compare(findChild(item, "airplaneBluetooth").enabled, false);
    }

    function test_airplane_partial_failure_offers_service_restore() {
        const item = panel(airplaneComponent);
        const restore = findChild(item, "airplaneRestore");
        compare(restore.visible, false);
        mockController.restoreAvailable = true;
        compare(restore.visible, true);
        restore.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(mockController.lastAction, "restore");
    }

    function findClickable(item, label) {
        if (!item)
            return null;
        if (item.visible && item.width > 0 && item.height > 0 && typeof item.clicked === "function") {
            const accessibleName = item.Accessible ? String(item.Accessible.name || "") : "";
            const textProp = item.text !== undefined ? String(item.text) : "";
            if (accessibleName === label || textProp === label)
                return item;
        }
        const children = item.children || [];
        for (let i = 0; i < children.length; ++i) {
            const hit = findClickable(children[i], label);
            if (hit)
                return hit;
        }
        return null;
    }

    function test_network_panel_search_and_hidden_join() {
        const fakeDevice = Qt.createQmlObject(`import QtQuick; import Phosphor.Service.Network; QtObject {
            property int deviceType: NetworkDevice.Wifi
            property bool managed: true
            property string interfaceName: "wlan0"
            property string dbusPath: "/org/freedesktop/NetworkManager/Devices/1"
            property string activeAccessPointPath: ""
            property int state: NetworkDevice.Disconnected
            property int stateReason: 0
            property double lastScan: 1
            property string ipAddress: ""
            property int bitrate: 0
        }`, testCase);
        const apHome = Qt.createQmlObject(`import QtQuick; QtObject {
            property string dbusPath: "/ap/1"
            property string ssid: "HomeNet"
            property bool secured: true
            property string security: "WPA2"
            property int strength: 85
            property int frequency: 5200
        }`, testCase);
        const apStudio = Qt.createQmlObject(`import QtQuick; QtObject {
            property string dbusPath: "/ap/2"
            property string ssid: "Studio5G"
            property bool secured: true
            property string security: "WPA3"
            property int strength: 60
            property int frequency: 5200
        }`, testCase);
        const apHidden = Qt.createQmlObject(`import QtQuick; QtObject {
            property string dbusPath: "/ap/3"
            property string ssid: ""
            property bool secured: true
            property string security: "WPA2"
            property int strength: 50
            property int frequency: 2412
        }`, testCase);
        const savedHidden = Qt.createQmlObject(`import QtQuick; QtObject {
            property string dbusPath: "/org/freedesktop/NetworkManager/Settings/9"
            property string connectionType: "802-11-wireless"
            property string ssid: "SecretLab"
            property string security: "wpa-psk"
            property bool autoConnect: true
        }`, testCase);
        const fakeHost = Qt.createQmlObject(`import QtQuick; QtObject {
            property bool available: true
            property bool networkingEnabled: true
            property bool wirelessHardwareEnabled: true
            property bool wirelessEnabled: true
            property int connectivity: 4
            property string connectivityCheckUri: ""
            property int deviceCount: 1
            property var devices: []
            property var hiddenCalls: []
            signal operationFinished(string operation, string path, string errorName)
            function deviceAt(i) { return devices[i] || null; }
            function scanWifi() {}
            function disconnectDevice(dev) {}
            function connectToHiddenNetwork(dev, ssid, pass, autoConn, existing) {
                hiddenCalls = hiddenCalls.concat([{ device: dev.dbusPath, ssid: ssid, pass: pass, auto: autoConn, existingPath: existing ? existing.dbusPath : "" }]);
            }
        }`, testCase);
        fakeHost.devices = [fakeDevice];
        const fakePoints = Qt.createQmlObject(`import QtQuick; QtObject {
            property var list: []
            readonly property int count: list.length
            function accessPointAt(i) { return list[i] || null; }
        }`, testCase);
        fakePoints.list = [apHome, apStudio, apHidden];
        const fakeProfiles = Qt.createQmlObject(`import QtQuick; QtObject {
            property var list: []
            readonly property int count: list.length
            function connectionAt(i) { return list[i] || null; }
        }`, testCase);
        fakeProfiles.list = [savedHidden];

        let item = null;
        try {
            item = networkPanelComponent.createObject(testCase.parent, {
                width: 410,
                height: 760,
                serviceHost: fakeHost,
                pointModel: fakePoints,
                profileModel: fakeProfiles
            });
            verify(item !== null);
            waitForRendering(item);
            compare(item.filteredPoints.length, 3);

            const search = findChild(item, "wifiSearch");
            verify(search !== null && search.visible);
            search.text = "studio";
            compare(item.filteredPoints.length, 1);
            compare(item.filteredPoints[0].ssid, "Studio5G");

            search.text = "does-not-exist";
            compare(item.filteredPoints.length, 0);
            const emptyState = findChild(item, "wifiNoSearchMatch");
            verify(emptyState !== null && emptyState.visible);
            waitForRendering(item);
            const clearBtn = findClickable(emptyState, "Clear search");
            verify(clearBtn !== null);
            mouseClick(clearBtn);
            compare(item.searchQuery, "");
            compare(item.filteredPoints.length, 3);

            // Clicking "Other network" opens the hidden-network join card.
            const otherBtn = findChild(item, "wifiOtherNetwork");
            verify(otherBtn !== null && otherBtn.visible);
            mouseClick(otherBtn);
            verify(item.hiddenOpen);
            waitForRendering(item);

            const ssidField = findChild(item, "wifiHiddenSsid");
            const passField = findChild(item, "wifiHiddenPassword");
            const joinBtn = findChild(item, "wifiHiddenConnect");
            verify(ssidField !== null && passField !== null && joinBtn !== null);
            verify(!joinBtn.enabled);

            ssidField.text = "SecretLab";
            verify(joinBtn.enabled, "open hidden network allows empty password");
            passField.text = "short";
            verify(!joinBtn.enabled, "invalid short WPA passphrase disables join");
            passField.text = "café-passphrase";
            verify(!joinBtn.enabled, "non-ASCII passphrase rejected to match C++ validation");
            passField.text = "secret-passphrase";
            verify(joinBtn.enabled);
            mouseClick(joinBtn);
            compare(fakeHost.hiddenCalls.length, 1);
            compare(fakeHost.hiddenCalls[0].ssid, "SecretLab");
            compare(fakeHost.hiddenCalls[0].pass, "secret-passphrase");
            compare(fakeHost.hiddenCalls[0].existingPath, "/org/freedesktop/NetworkManager/Settings/9");
            compare(passField.text, "", "password cleared after submit");
            item.cancel();
        } finally {
            if (item)
                item.destroy();
            fakeDevice.destroy();
            apHome.destroy();
            apStudio.destroy();
            apHidden.destroy();
            savedHidden.destroy();
            fakeHost.destroy();
            fakePoints.destroy();
            fakeProfiles.destroy();
        }
    }

    function test_bluetooth_panel_device_search_and_empty_state() {
        const fakeAdapter = Qt.createQmlObject(`import QtQuick; QtObject {
            property string dbusPath: "/bt/hci0"
            property string alias: "Host BT"
            property string name: "hci0"
            property bool powered: true
            property bool discoverable: false
            signal operationFinished(string operation, string errorName)
            function setPowered(v) { powered = v; }
            function setDiscoverable(v) { discoverable = v; }
            function startDiscovery() {}
            function stopDiscovery() {}
            function removeDevice(path) {}
        }`, testCase);
        const devBuds = Qt.createQmlObject(`import QtQuick; QtObject {
            property string dbusPath: "/bt/dev1"
            property string adapter: "/bt/hci0"
            property string alias: "Studio Buds"
            property string name: "Studio Buds"
            property string address: "AA:BB:CC:11:22:33"
            property string icon: "audio-headphones"
            property bool paired: true
            property bool connected: true
            property int batteryPercentage: 80
            signal operationFinished(string operation, string errorName)
        }`, testCase);
        const devMouse = Qt.createQmlObject(`import QtQuick; QtObject {
            property string dbusPath: "/bt/dev2"
            property string adapter: "/bt/hci0"
            property string alias: "Travel Mouse"
            property string name: "Travel Mouse"
            property string address: "DD:EE:FF:44:55:66"
            property string icon: "input-mouse"
            property bool paired: false
            property bool connected: false
            property int batteryPercentage: -1
            signal operationFinished(string operation, string errorName)
        }`, testCase);
        const fakeHost = Qt.createQmlObject(`import QtQuick; QtObject {
            property int adapterCount: 1
            property int deviceCount: 2
            property var adapterObj: null
            property var devices: []
            property var agent: null
            function adapterAt(i) { return i === 0 ? adapterObj : null; }
            function deviceAt(i) { return devices[i] || null; }
            function refresh() {}
        }`, testCase);
        fakeHost.adapterObj = fakeAdapter;
        fakeHost.devices = [devBuds, devMouse];

        let item = null;
        try {
            item = bluetoothPanelComponent.createObject(testCase.parent, {
                width: 410,
                height: 760,
                serviceHost: fakeHost
            });
            verify(item !== null);
            waitForRendering(item);
            compare(item.filteredPairedDevices.length, 1);
            compare(item.filteredNearbyDevices.length, 1);

            const search = findChild(item, "bluetoothSearch");
            verify(search !== null && search.visible);
            search.text = "mouse";
            compare(item.filteredPairedDevices.length, 0);
            compare(item.filteredNearbyDevices.length, 1);
            verify(!item.searchEmpty);

            search.text = "no-such-device";
            verify(item.searchEmpty);
            const emptyState = findChild(item, "bluetoothNoSearchMatch");
            verify(emptyState !== null && emptyState.visible);
            waitForRendering(item);
            const clearBtn = findClickable(emptyState, "Clear search");
            verify(clearBtn !== null);
            mouseClick(clearBtn);
            compare(item.searchQuery, "");
            verify(!item.searchEmpty);
            compare(item.filteredPairedDevices.length, 1);
            compare(item.filteredNearbyDevices.length, 1);
        } finally {
            if (item)
                item.destroy();
            fakeAdapter.destroy();
            devBuds.destroy();
            devMouse.destroy();
            fakeHost.destroy();
        }
    }

    Component {
        id: networkHostComponent
        QtObject {
            property bool available: true
            property bool networkingEnabled: true
            property bool wirelessHardwareEnabled: true
            property bool wirelessEnabled: true
            property int connectivity: 4
            property string connectivityCheckUri: ""
            property var devices: []
            readonly property int deviceCount: devices.length
            property var calls: []
            signal operationFinished(string operation, string path, string errorName)
            function deviceAt(i) {
                return devices[i] || null;
            }
            function scanWifi() {
            }
            function refresh() {
            }
            function disconnectDevice(device) {
                calls = calls.concat(["disconnect"]);
            }
            function connectToAccessPoint(device, point, password, automatic, existing) {
                calls = calls.concat([point.ssid + ":" + password]);
            }
            function connectToHiddenNetwork(device, ssid, password, automatic, existing) {
                calls = calls.concat([ssid]);
            }
        }
    }
    Component {
        id: wifiDeviceComponent
        QtObject {
            property int deviceType: NetworkDevice.Wifi
            property bool managed: true
            property string interfaceName: "wlan0"
            property string dbusPath: "/device/1"
            property string activeAccessPointPath: ""
            property int state: NetworkDevice.Disconnected
            property int stateReason: 0
            property double lastScan: 1
            property string ipAddress: "192.0.2.7"
            property int bitrate: 866000
            signal detailsChanged
        }
    }
    Component {
        id: pointComponent
        QtObject {
            property string dbusPath
            property string ssid
            property bool secured: true
            property string security: "WPA2"
            property int strength: 80
            property int frequency: 5200
        }
    }
    Component {
        id: listComponent
        QtObject {
            property var list: []
            readonly property int count: list.length
            function accessPointAt(i) {
                return list[i] || null;
            }
            function connectionAt(i) {
                return list[i] || null;
            }
            function nodeAt(i) {
                return list[i] || null;
            }
        }
    }

    // True when `item` is in the row `row`.
    function isIn(item, row) {
        for (let node = item; node; node = node.parent) {
            if (node === row)
                return true;
        }
        return false;
    }

    // The password field opens in the row of the network, the other rows stay,
    // and a new scan keeps the text and the focus.
    function test_the_password_opens_in_the_row_of_the_network() {
        const item = createTemporaryObject(networkPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const device = createTemporaryObject(wifiDeviceComponent, testCase);
        const host = createTemporaryObject(networkHostComponent, testCase, {
            devices: [device]
        });
        // The test destroys this one.
        const home = pointComponent.createObject(testCase, {
            dbusPath: "/ap/1",
            ssid: "Home"
        });
        const other = createTemporaryObject(pointComponent, testCase, {
            dbusPath: "/ap/2",
            ssid: "Other",
            strength: 40
        });
        const points = createTemporaryObject(listComponent, testCase, {
            list: [home, other]
        });
        item.pointModel = points;
        item.profileModel = createTemporaryObject(listComponent, testCase);
        item.serviceHost = host;
        waitForRendering(item);
        verify(!findChild(item, "wifiPassword").visible, "no form with no network");
        mouseClick(findChild(item, "wifiNetwork-Home").control);
        const password = findChild(item, "wifiPassword");
        verify(password.visible && password.activeFocus);
        verify(isIn(password, findChild(item, "wifiNetwork-Home")));
        verify(findChild(item, "wifiNetwork-Other").visible, "the other networks stay");
        password.text = "correct horse";
        // A new point makes the rows again.
        points.list = [home, other, createTemporaryObject(pointComponent, testCase, {
                dbusPath: "/ap/3",
                ssid: "New"
            })];
        tryVerify(() => findChild(item, "wifiNetwork-New") !== null);
        compare(password.text, "correct horse");
        tryVerify(() => password.activeFocus, 5000, "the field keeps the focus");
        keyClick(Qt.Key_Return);
        compare(host.calls, ["Home:correct horse"]);
        // A wrong password: the row says so, and the field is ready again.
        device.stateReason = 7;
        device.state = NetworkDevice.Failed;
        const problem = findChild(item, "wifiProblem");
        verify(problem.visible);
        verify(isIn(problem, findChild(item, "wifiNetwork-Home")));
        compare(problem.text, "The password is not correct.");
        host.operationFinished("connectToAccessPoint", "", "");
        verify(password.visible && password.activeFocus);
        password.text = "battery staple";
        keyClick(Qt.Key_Return);
        compare(host.calls, ["Home:correct horse", "disconnect", "Home:battery staple"]);
        device.state = NetworkDevice.Disconnected;
        device.state = NetworkDevice.Failed;
        host.operationFinished("connectToAccessPoint", "", "");
        // The other access point of the network gets stronger, and the row
        // shows that one now.
        const near = createTemporaryObject(pointComponent, testCase, {
            dbusPath: "/ap/4",
            ssid: "Home",
            strength: 95
        });
        points.list = [home, other, near];
        verify(password.visible, "the form stays with a stronger access point");
        // The access point that the user chose goes away, and the other one of
        // the network is still there.
        password.text = "half a pass";
        points.list = [near, other];
        home.destroy();
        wait(0);
        verify(password.visible, "the form stays with the other access point");
        compare(password.text, "half a pass");
        // A search for a different name keeps the row of the form.
        findChild(item, "wifiSearch").text = "Oth";
        verify(password.visible, "the form stays in a search");
        findChild(item, "wifiSearch").text = "";
        password.forceActiveFocus();
        // Escape closes the form, not the page, and the row has the focus.
        const backs = [];
        item.backRequested.connect(() => backs.push(1));
        keyClick(Qt.Key_Escape);
        verify(!password.visible);
        compare(backs.length, 0);
        verify(findChild(item, "wifiNetwork-Home").control.activeFocus, "the row gets the focus of its form");
    }

    // A Wi-Fi page with three networks: "Home", "Office" and "Shop".
    function wifiPage() {
        const item = createTemporaryObject(networkPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const point = (ssid, strength) => createTemporaryObject(pointComponent, testCase, {
                dbusPath: "/ap/" + ssid + strength,
                ssid,
                strength
            });
        const device = createTemporaryObject(wifiDeviceComponent, testCase);
        const page = {
            item,
            point,
            device,
            home: point("Home", 80),
            office: point("Office", 60),
            shop: point("Shop", 40),
            host: createTemporaryObject(networkHostComponent, testCase, {
                devices: [device]
            }),
            row: ssid => findChild(item, "wifiNetwork-" + ssid)
        };
        page.points = createTemporaryObject(listComponent, testCase, {
            list: [page.home, page.office, page.shop]
        });
        item.pointModel = page.points;
        item.profileModel = createTemporaryObject(listComponent, testCase);
        item.serviceHost = page.host;
        waitForRendering(item);
        return page;
    }

    function test_a_scan_leaves_the_focus_on_a_network() {
        const t = wifiPage();
        const row = t.row("Office");
        row.forceActiveFocus(Qt.TabFocusReason);
        t.points.list = [t.home, t.office, t.shop, t.point("New", 70)];
        verify(t.row("New"));
        verify(row.control.activeFocus, "a new network leaves the focus");
        t.points.list = [t.office, t.shop];
        verify(row.control.activeFocus, "a network that goes away leaves the focus");
        t.shop.strength = 90;
        verify(row.y > t.row("Shop").y || waitForPolish(testCase.Window.window) && row.y > t.row("Shop").y);
        verify(row.control.activeFocus, "a new order leaves the focus");
        // The row shows a different access point of the network.
        t.points.list = [t.shop, t.office, t.point("Office", 95)];
        verify(row.control.activeFocus, "a stronger access point leaves the focus");
        compare(t.row("Office"), row);
        compare(row.modelData.strength, 95);
        compare(row.control.focusReason, Qt.TabFocusReason);
    }

    function test_a_network_with_the_focus_that_goes_away_gives_it_to_the_next_one() {
        const t = wifiPage();
        t.row("Office").forceActiveFocus(Qt.TabFocusReason);
        t.points.list = [t.home, t.shop];
        verify(t.row("Shop").control.activeFocus, "the network at its place");
        t.points.list = [t.home];
        verify(t.row("Home").control.activeFocus, "the last network");
        t.points.list = [];
        verify(findChild(t.item, "wifiOtherNetwork").control.activeFocus, "the row after the list");
    }

    function test_a_new_list_gives_the_focus_to_the_network_at_the_same_place() {
        const t = wifiPage();
        t.row("Office").forceActiveFocus(Qt.TabFocusReason);
        t.points.list = [t.point("One", 90), t.point("Two", 50), t.point("Three", 30)];
        verify(t.row("Two").control.activeFocus);
        // The next row that stays, also with a new row before it.
        t.points.list = [t.point("New", 99), t.point("Three", 30)];
        verify(t.row("Three").control.activeFocus);
    }

    // The page hides its rows then, and a hidden row must not join a network.
    function test_the_keys_join_no_network_when_the_radio_goes_off_data() {
        return [
            {
                tag: "from the password",
                types: true
            },
            {
                tag: "from a row",
                types: false
            }
        ];
    }

    function test_the_keys_join_no_network_when_the_radio_goes_off(data) {
        const t = wifiPage();
        t.shop.secured = false;
        t.shop.security = "";
        if (data.types) {
            mouseClick(t.row("Office").control);
            verify(findChild(t.item, "wifiPassword").activeFocus);
        } else {
            t.row("Shop").forceActiveFocus(Qt.TabFocusReason);
        }
        t.host.wirelessEnabled = false;
        keyClick(Qt.Key_Space);
        t.points.list = [t.home, t.shop];
        keyClick(Qt.Key_Space);
        t.points.list = [];
        keyClick(Qt.Key_Space);
        compare(t.host.calls, []);
        verify(t.item.pendingNetwork === null && !t.item.hiddenOpen);
    }

    // The form had the focus in the scope of its row. The button of the row must get it later.
    function test_a_row_gets_the_focus_after_its_form_closed() {
        const t = wifiPage();
        mouseClick(t.row("Office").control);
        verify(findChild(t.item, "wifiPassword").activeFocus);
        t.host.wirelessEnabled = false;
        t.host.wirelessEnabled = true;
        t.row("Home").control.forceActiveFocus(Qt.TabFocusReason);
        t.points.list = [t.office, t.shop];
        verify(t.row("Office").control.activeFocus);

        const b = bluetoothPage();
        mouseClick(findChild(b.item, "bluetoothDevice-/bt/2").control);
        b.agent.pinCodeRequested("/bt/2", 9);
        b.agent.requestCancelled();
        findChild(b.item, "bluetoothDevice-/bt/1").control.forceActiveFocus(Qt.TabFocusReason);
        b.host.devices = [b.keys];
        verify(findChild(b.item, "bluetoothDevice-/bt/2").control.activeFocus);
    }

    // The service did not answer yet, so no other row is enabled.
    function test_the_focus_stays_at_the_list_with_no_enabled_network() {
        const t = wifiPage();
        t.office.secured = false;
        t.office.security = "";
        t.row("Office").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        verify(t.item.connecting);
        t.points.list = [t.home, t.shop];
        verify(!t.row("Shop").enabled);
        t.host.operationFinished("connectToAccessPoint", "", "");
        verify(t.row("Shop").enabled);
        keyClick(Qt.Key_Tab);
        verify(findChild(t.item, "wifiOtherNetwork").control.activeFocus, "Tab goes on after the list");
    }

    function test_a_password_whose_network_goes_away_leaves_the_place_of_the_page() {
        const t = wifiPage();
        const many = Array.from({
            length: 40
        }, (_, i) => t.point("Net " + i, 99 - i));
        t.points.list = many;
        const row = t.row("Net 35");
        t.item.choose(many[35]);
        verify(findChild(t.item, "wifiPassword").activeFocus);
        verify(waitForPolish(testCase.Window.window));
        let view = row;
        while (view && view.contentY === undefined)
            view = view.parent;
        tryVerify(() => view.contentY > 0);
        const y = view.contentY;
        t.points.list = many.filter((_, i) => i !== 35);
        verify(waitForPolish(testCase.Window.window));
        verify(Math.abs(view.contentY - y) < view.height / 2, `from ${y} to ${view.contentY}`);
    }

    function test_a_network_that_joined_keeps_the_focus_data() {
        return [
            {
                tag: "after the answer of the service",
                answers: true
            },
            {
                tag: "before the answer of the service",
                answers: false
            }
        ];
    }

    function test_a_network_that_joined_keeps_the_focus(data) {
        const t = wifiPage();
        t.home.secured = false;
        t.home.security = "";
        const row = t.row("Home");
        row.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        verify(t.item.connecting);
        if (data.answers)
            t.host.operationFinished("connectToAccessPoint", "", "");
        t.device.activeAccessPointPath = t.home.dbusPath;
        t.device.state = NetworkDevice.Activated;
        verify(t.item.connected);
        tryVerify(() => findChild(t.item, "wifiConnected").control.activeFocus);
    }

    // The checks do not compare the password, because a failure would write it to the log.
    function test_a_scan_leaves_the_password() {
        const t = wifiPage();
        const row = t.row("Office");
        mouseClick(row.control);
        const password = findChild(t.item, "wifiPassword");
        verify(password.activeFocus);
        for (const letter of "half a ")
            keyClick(letter);
        const isWhole = text => password.text === text && password.activeFocus && password.cursorPosition === text.length && isIn(password, row) && row.pending;
        verify(isWhole("half a "));
        t.points.list = [t.point("New", 99), t.home, t.office, t.shop];
        verify(isWhole("half a "), "a new network");
        t.points.list = [t.point("Office", 70), t.shop];
        verify(isWhole("half a "), "a different access point");
        keyClick("p");
        verify(isWhole("half a p"));
        // The network goes away while the user writes. The keys of the user must not press a different network.
        t.shop.secured = false;
        t.shop.security = "";
        t.points.list = [t.shop, t.home];
        verify(!password.visible);
        verify(password.text === "", "the page forgets the password");
        keyClick(Qt.Key_Space);
        keyClick(Qt.Key_Return);
        compare(t.host.calls.length, 0);
        verify(!t.item.connecting && t.item.pendingNetwork === null);
        keyClick(Qt.Key_Tab);
        verify(findChild(t.item, "wifiOtherNetwork").control.activeFocus, "Tab goes on after the list");
    }

    // A router can have WPA2 and WPA3 with one name, and the service chooses.
    function test_a_join_ends_at_each_access_point_of_the_network() {
        const item = createTemporaryObject(networkPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const device = createTemporaryObject(wifiDeviceComponent, testCase);
        const host = createTemporaryObject(networkHostComponent, testCase, {
            devices: [device]
        });
        const old = createTemporaryObject(pointComponent, testCase, {
            dbusPath: "/ap/1",
            ssid: "Home"
        });
        item.pointModel = createTemporaryObject(listComponent, testCase, {
            list: [old, createTemporaryObject(pointComponent, testCase, {
                    dbusPath: "/ap/2",
                    ssid: "Home",
                    security: "WPA3"
                })]
        });
        item.profileModel = createTemporaryObject(listComponent, testCase);
        item.serviceHost = host;
        item.choose(old);
        findChild(item, "wifiPassword").text = "correct horse";
        findChild(item, "wifiConnect").clicked();
        verify(item.connecting);
        device.activeAccessPointPath = "/ap/2";
        device.state = NetworkDevice.Activated;
        verify(item.connected);
        verify(!item.connecting, "the join is done");
        verify(!host.calls.includes("disconnect"));
    }

    // Undo does not bring a password back that the page cleared, also when the user deleted it before. The checks do not
    // compare the text, because a failure would write it to the log.
    function test_no_undo_after_a_password_is_cleared_data() {
        const rows = [];
        for (const hidden of [false, true]) {
            for (const way of ["a cancel", "a join", "an other network"]) {
                for (const deleted of [false, true]) {
                    rows.push({
                        tag: (hidden ? "hidden, " : "listed, ") + way + (deleted ? ", deleted before" : ""),
                        hidden: hidden,
                        way: way,
                        deleted: deleted
                    });
                }
            }
        }
        return rows;
    }
    function test_no_undo_after_a_password_is_cleared(data) {
        const item = createTemporaryObject(networkPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const device = createTemporaryObject(wifiDeviceComponent, testCase);
        const home = createTemporaryObject(pointComponent, testCase, {
            dbusPath: "/ap/1",
            ssid: "Home"
        });
        const work = createTemporaryObject(pointComponent, testCase, {
            dbusPath: "/ap/2",
            ssid: "Work"
        });
        item.pointModel = createTemporaryObject(listComponent, testCase, {
            list: [home, work]
        });
        item.profileModel = createTemporaryObject(listComponent, testCase);
        item.serviceHost = createTemporaryObject(networkHostComponent, testCase, {
            devices: [device]
        });
        const field = findChild(item, data.hidden ? "wifiHiddenPassword" : "wifiPassword");
        if (data.hidden) {
            item.openHidden();
            findChild(item, "wifiHiddenSsid").text = "Lab";
        } else {
            item.choose(home);
        }
        field.forceActiveFocus();
        tryCompare(field, "activeFocus", true);
        keyClick(Qt.Key_A);
        keyClick(Qt.Key_B);
        verify(field.length > 0 && field.canUndo);
        if (data.deleted) {
            field.selectAll();
            keyClick(Qt.Key_Delete);
            verify(field.length === 0 && field.canUndo);
        }
        verify(heardText.start(), "accessibility is on");
        if (data.way === "a cancel")
            item.cancel();
        else if (data.way === "an other network")
            item.choose(work);
        else if (data.hidden)
            item.connectHidden();
        else
            item.connectNetwork(null);
        verify(!heardText.stop(), "the password stays off the accessibility bus");
        compare(item.connecting, data.way === "a join");
        verify(field.length === 0);
        verify(!field.canUndo);
    }

    // An other program joins the network while its form is open.
    function test_a_network_that_joined_has_no_form() {
        const item = createTemporaryObject(networkPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const device = createTemporaryObject(wifiDeviceComponent, testCase);
        const host = createTemporaryObject(networkHostComponent, testCase, {
            devices: [device]
        });
        const home = createTemporaryObject(pointComponent, testCase, {
            dbusPath: "/ap/1",
            ssid: "Home"
        });
        item.pointModel = createTemporaryObject(listComponent, testCase, {
            list: [home]
        });
        item.profileModel = createTemporaryObject(listComponent, testCase);
        item.serviceHost = host;
        item.choose(home);
        verify(item.editing);
        device.activeAccessPointPath = "/ap/1";
        device.state = NetworkDevice.Activated;
        verify(!item.editing);
        compare(host.calls, [], "the connection stays");
    }

    function test_the_row_gets_the_focus_of_the_hidden_form() {
        const item = createTemporaryObject(networkPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        item.pointModel = createTemporaryObject(listComponent, testCase);
        item.profileModel = createTemporaryObject(listComponent, testCase);
        item.serviceHost = createTemporaryObject(networkHostComponent, testCase, {
            devices: [createTemporaryObject(wifiDeviceComponent, testCase)]
        });
        item.openHidden();
        verify(findChild(item, "wifiHiddenSsid").activeFocus);
        keyClick(Qt.Key_Escape);
        verify(!item.hiddenOpen);
        verify(findChild(item, "wifiOtherNetwork").control.activeFocus);
    }

    // The connected network is the first row. A click opens its details.
    function test_the_connected_network_shows_its_details() {
        const item = createTemporaryObject(networkPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const device = createTemporaryObject(wifiDeviceComponent, testCase, {
            state: NetworkDevice.Activated,
            activeAccessPointPath: "/ap/1"
        });
        const host = createTemporaryObject(networkHostComponent, testCase, {
            devices: [device]
        });
        item.pointModel = createTemporaryObject(listComponent, testCase, {
            list: [createTemporaryObject(pointComponent, testCase, {
                    dbusPath: "/ap/1",
                    ssid: "Home"
                })]
        });
        item.profileModel = createTemporaryObject(listComponent, testCase);
        item.serviceHost = host;
        const row = findChild(item, "wifiConnected");
        verify(row.visible);
        compare(row.text, "Home");
        verify(!findChild(item, "wifiDisconnect").visible);
        row.clicked();
        const disconnect = findChild(item, "wifiDisconnect");
        verify(disconnect.visible);
        disconnect.clicked();
        verify(host.calls.includes("disconnect"));
        host.connectivity = NetworkHost.Portal;
        const signIn = findChild(item, "wifiSignIn");
        verify(signIn.visible);

        const opened = [];
        item.openLocation = location => opened.push(String(location));
        host.connectivityCheckUri = "file:///etc/hostname";
        signIn.activated();
        compare(opened, []);
        verify(item.errorText !== "");
        host.connectivityCheckUri = "http://login.example/";
        signIn.activated();
        compare(opened, ["http://login.example/"]);
    }

    // The box of the adapters follows the text size of the shell.
    function test_the_adapter_box_follows_the_text_size() {
        failOnWarning(/ReferenceError/);
        const item = createTemporaryObject(bluetoothPanelComponent, testCase.parent);
        item.serviceHost = createTemporaryObject(bluetoothHostComponent, testCase, {
            adapterList: [createTemporaryObject(adapterComponent, testCase), createTemporaryObject(adapterComponent, testCase)]
        });
        const box = findChild(item, "bluetoothAdapter");
        verify(box.visible);
        Design.Metrics.textScale = 1;
        const size = box.font.pixelSize;
        Design.Metrics.textScale = 1.15;
        const larger = box.font.pixelSize;
        Design.Metrics.textScale = 1;
        verify(larger > size, "the size is " + larger);
    }

    // The tile is on when one adapter is on, so the page starts with that one.
    function test_the_bluetooth_page_shows_the_adapter_that_is_on() {
        const first = createTemporaryObject(adapterComponent, testCase, {
            dbusPath: "/bt/hci0",
            alias: "Built-in",
            powered: false
        });
        const second = createTemporaryObject(adapterComponent, testCase, {
            dbusPath: "/bt/hci1",
            alias: "Dongle"
        });
        const host = createTemporaryObject(bluetoothHostComponent, testCase);
        const item = createTemporaryObject(bluetoothPanelComponent, testCase.parent, {
            serviceHost: host
        });
        const box = findChild(item, "bluetoothAdapter");
        const off = findChild(item, "bluetoothOff");
        // The service tells its adapters one by one.
        host.adapterList = [first];
        compare(item.adapter, first);
        compare(off.text, "Bluetooth is off");
        host.adapterList = [first, second];
        compare(item.adapter, second);
        compare(box.currentIndex, 1);
        // A new name makes a new list for the box.
        first.alias = "Desk";
        compare(box.currentIndex, 1);
        compare(box.currentText, "Dongle");
        verify(!off.visible);
        // The page stays on the adapter that the user turns off.
        findChild(item, "bluetoothSwitch").clicked();
        verify(!second.powered);
        first.powered = true;
        compare(item.adapter, second);
        verify(off.visible);
        compare(off.text, "Bluetooth adapter Dongle is off");
        // It follows the adapter, not its place in the list.
        host.adapterList = [second];
        host.adapterList = [second, first];
        compare(item.adapter, second);
        compare(box.currentIndex, 1);
        compare(box.currentText, "Dongle");
        // The adapter goes away.
        host.adapterList = [first];
        compare(item.adapter, first);
        compare(off.visible, false);
        // The page goes back to the adapter that the user chose, also when it is off.
        host.adapterList = [first, second];
        compare(item.adapter, second);
        compare(box.currentIndex, 1);
        // The task of a device stays when the other adapter comes back.
        const device = createTemporaryObject(deviceComponent, testCase, {
            dbusPath: "/bt/hci0/dev",
            paired: true
        });
        host.adapterList = [first];
        item.choose(device);
        host.adapterList = [first, second];
        compare(item.adapter, first);
        compare(item.selectedDevice, device);
        item.cancel();
        box.activated(1);
        compare(item.adapter, second);
        // Another choice while it is away counts.
        host.adapterList = [first];
        findChild(item, "bluetoothSwitch").clicked();
        host.adapterList = [first, second];
        compare(item.adapter, first);
    }

    // The names have the shared order, and a choice in the box still finds its adapter.
    function test_an_adapter_that_goes_away_gives_the_page_to_one_other_adapter() {
        const [middle, last, first] = ["Mid", "Zed", "Alpha"].map((alias, i) => createTemporaryObject(adapterComponent, testCase, {
                dbusPath: "/bt/hci" + i,
                alias
            }));
        const item = createTemporaryObject(bluetoothPanelComponent, testCase.parent, {
            serviceHost: createTemporaryObject(bluetoothHostComponent, testCase, {
                adapterList: [middle, last, first]
            })
        });
        compare(item.adapter, middle);
        const seen = [];
        item.adapterChanged.connect(() => seen.push(item.adapter.alias));
        item.serviceHost.adapterList = [last, first];
        compare(seen, ["Zed"]);
    }

    function test_the_adapters_have_the_order_of_their_names() {
        const [ten, two, one] = ["Dongle 10", "Dongle 2", "desk"].map((alias, i) => createTemporaryObject(adapterComponent, testCase, {
                dbusPath: "/bt/hci" + i,
                alias
            }));
        const item = createTemporaryObject(bluetoothPanelComponent, testCase.parent, {
            serviceHost: createTemporaryObject(bluetoothHostComponent, testCase, {
                adapterList: [ten, two, one]
            })
        });
        const box = findChild(item, "bluetoothAdapter");
        compare(Array.from(box.model), ["desk", "Dongle 2", "Dongle 10"]);
        compare(item.adapter, ten, "the page starts with the first adapter of the service");
        compare(box.currentIndex, 2);
        box.activated(1);
        compare(item.adapter, two);
        compare(box.currentIndex, 1);
        // The place of the adapter changes, and the page and the task of its device stay.
        const device = createTemporaryObject(deviceComponent, testCase, {
            dbusPath: "/bt/hci1/dev",
            adapter: "/bt/hci1",
            paired: true
        });
        item.choose(device);
        const seen = [];
        item.adapterChanged.connect(() => seen.push(item.adapter));
        item.serviceHost.adapterList = [ten, two];
        compare(box.currentIndex, 0);
        ten.alias = "Built-in";
        compare(box.currentIndex, 1);
        item.serviceHost.adapterList = [ten, two, one];
        compare(box.currentIndex, 2);
        compare(seen, []);
        compare(item.selectedDevice, device);
    }

    // Both adapters are off when the page opens.
    function test_the_bluetooth_page_goes_to_the_adapter_that_comes_on() {
        const first = createTemporaryObject(adapterComponent, testCase, {
            dbusPath: "/bt/hci0",
            powered: false
        });
        const second = createTemporaryObject(adapterComponent, testCase, {
            dbusPath: "/bt/hci1",
            powered: false
        });
        const host = createTemporaryObject(bluetoothHostComponent, testCase, {
            adapterList: [first, second]
        });
        const item = createTemporaryObject(bluetoothPanelComponent, testCase.parent, {
            serviceHost: host
        });
        compare(item.adapter, first);
        second.powered = true;
        compare(item.adapter, second);
        compare(findChild(item, "bluetoothAdapter").currentIndex, 1);
        // The page does not move when its adapter goes off, or when the user chose it.
        first.powered = true;
        second.powered = false;
        compare(item.adapter, second);
        const requests = [];
        item.adapterRequested.connect((path, enable) => requests.push([path, enable, second.powered]));
        findChild(item, "bluetoothSwitch").clicked();
        findChild(item, "bluetoothSwitch").clicked();
        verify(!second.powered);
        // The host hears it before the change.
        compare(requests, [["/bt/hci1", true, false], ["/bt/hci1", false, true]]);
        first.powered = false;
        first.powered = true;
        compare(item.adapter, second);
    }

    // The strongest network comes first. Networks with one strength have the order of their names.
    function test_equal_networks_have_the_order_of_their_names() {
        const item = createTemporaryObject(networkPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        item.pointModel = createTemporaryObject(listComponent, testCase, {
            list: [["Net 10", 50], ["Net 2", 50], ["cafe", 50], ["Zoo", 90]].map(([ssid, strength]) => createTemporaryObject(pointComponent, testCase, {
                    dbusPath: "/ap/" + ssid,
                    ssid,
                    strength
                }))
        });
        item.profileModel = createTemporaryObject(listComponent, testCase);
        item.serviceHost = createTemporaryObject(networkHostComponent, testCase, {
            devices: [createTemporaryObject(wifiDeviceComponent, testCase)]
        });
        tryVerify(() => JSON.stringify(namesOf(item, "wifiNetwork-")) === JSON.stringify(["Zoo", "cafe", "Net 2", "Net 10"]), 5000);
    }

    // A computer with no Wi-Fi adapter: the page says it and has no list.
    function test_the_wifi_page_says_what_is_missing() {
        const item = createTemporaryObject(networkPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const host = createTemporaryObject(networkHostComponent, testCase);
        item.pointModel = createTemporaryObject(listComponent, testCase);
        item.profileModel = createTemporaryObject(listComponent, testCase);
        item.serviceHost = host;
        const message = findChild(item, "wifiUnavailable");
        verify(message.visible);
        compare(message.text, "This computer has no Wi-Fi.");
        verify(!findChild(item, "wifiSwitch").enabled);
        verify(!findChild(item, "wifiSearch").visible);
        verify(!findChild(item, "wifiOtherNetwork").visible);
        host.available = false;
        compare(message.text, "The network service does not run.");
    }

    Component {
        id: bluetoothHostComponent
        QtObject {
            property var adapterList: []
            property var devices: []
            property var agent: null
            readonly property int adapterCount: adapterList.length
            readonly property int deviceCount: devices.length
            function adapterAt(i) {
                return adapterList[i] || null;
            }
            function deviceAt(i) {
                return devices[i] || null;
            }
        }
    }
    Component {
        id: adapterComponent
        QtObject {
            property string dbusPath: "/bt/hci0"
            property string alias: "Computer"
            property string name: "hci0"
            property bool powered: true
            property bool discoverable: true
            signal operationFinished(string operation, string errorName)
            function setPowered(value) {
                powered = value;
            }
            function setDiscoverable(value) {
                discoverable = value;
            }
            function startDiscovery() {
            }
            function stopDiscovery() {
            }
            function removeDevice(path) {
                operationFinished("RemoveDevice", "");
            }
        }
    }
    Component {
        id: deviceComponent
        QtObject {
            property string dbusPath
            property string adapter: "/bt/hci0"
            property string alias
            property string name: alias
            property string address: "00:00:5E:00:53:01"
            property string icon: ""
            property bool paired: false
            property bool connected: false
            property int batteryPercentage: -1
            property var calls: []
            signal operationFinished(string operation, string errorName)
            function pair() {
                calls = calls.concat(["pair"]);
            }
            function cancelPairing() {
                calls = calls.concat(["cancelPairing"]);
            }
            function connectDevice() {
                calls = calls.concat(["connect"]);
            }
            function disconnectDevice() {
                calls = calls.concat(["disconnect"]);
            }
            function setTrusted(value) {
            }
        }
    }
    Component {
        id: agentComponent
        QtObject {
            property bool available: true
            property var answers: []
            signal confirmationRequested(string path, int code, double id)
            signal pinCodeRequested(string path, double id)
            signal passkeyRequested(string path, double id)
            signal authorizationRequested(string path, double id)
            signal serviceAuthorizationRequested(string path, string uuid, double id)
            signal pinCodeDisplayed(string path, string code)
            signal passkeyDisplayed(string path, int code, int entered)
            signal requestCancelled
            signal released
            function rejectRequest(id) {
                answers = answers.concat(["reject"]);
            }
            function respondPinCode(id, code) {
                answers = answers.concat(["pin:" + code]);
            }
            function respondPasskey(id, code) {
                answers = answers.concat(["passkey:" + code]);
            }
            function respondConfirmation(id, value) {
                answers = answers.concat(["confirm:" + value]);
            }
        }
    }

    function bluetoothPage() {
        // The page is the first of these objects, so that it goes away before
        // the devices that it shows.
        const item = createTemporaryObject(bluetoothPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const buds = createTemporaryObject(deviceComponent, testCase, {
            dbusPath: "/bt/1",
            alias: "Buds",
            paired: true,
            connected: true,
            batteryPercentage: 80
        });
        const keys = createTemporaryObject(deviceComponent, testCase, {
            dbusPath: "/bt/2",
            alias: "Keys"
        });
        const agent = createTemporaryObject(agentComponent, testCase);
        const host = createTemporaryObject(bluetoothHostComponent, testCase, {
            adapterList: [createTemporaryObject(adapterComponent, testCase)],
            devices: [buds, keys],
            agent: agent
        });
        item.serviceHost = host;
        waitForRendering(item);
        return {
            item: item,
            buds: buds,
            keys: keys,
            agent: agent,
            host: host
        };
    }

    // ctest runs this with no locale too. The order is the same there.
    function test_the_bluetooth_devices_have_the_order_of_their_names() {
        const names = ["Zebra", "keys", "Écran", "Buds 10", "alpha", "Buds 2", "Keys 3", "mouse", "Pad", "pen", "Radio", "tv"];
        const inOrder = ["alpha", "Buds 2", "Buds 10", "Écran", "keys", "Keys 3", "mouse", "Pad", "pen", "Radio", "tv", "Zebra"];
        const device = (name, i, paired) => createTemporaryObject(deviceComponent, testCase, {
                dbusPath: `/bt/${paired}/${i}`,
                alias: name,
                paired: paired,
                connected: paired && (name === "Pad" || name === "alpha" || name === "Zebra")
            });
        const item = createTemporaryObject(bluetoothPanelComponent, testCase.parent);
        item.serviceHost = createTemporaryObject(bluetoothHostComponent, testCase, {
            adapterList: [createTemporaryObject(adapterComponent, testCase)],
            devices: names.map((name, i) => device(name, i, false)).concat(names.map((name, i) => device(name, i, true)))
        });
        compare(item.nearbyDevices.map(d => d.alias), inOrder);
        // The connected devices come first.
        const connected = ["alpha", "Pad", "Zebra"];
        compare(item.pairedDevices.map(d => d.alias), connected.concat(inOrder.filter(name => !connected.includes(name))));
    }

    function test_bluetooth_devices_with_one_name_stay_in_their_order() {
        const paths = ["/bt/5", "/bt/2", "/bt/7", "/bt/1", "/bt/4", "/bt/6", "/bt/3"];
        const item = createTemporaryObject(bluetoothPanelComponent, testCase.parent);
        item.serviceHost = createTemporaryObject(bluetoothHostComponent, testCase, {
            adapterList: [createTemporaryObject(adapterComponent, testCase)],
            devices: paths.map(path => createTemporaryObject(deviceComponent, testCase, {
                    dbusPath: path,
                    alias: "Buds"
                }))
        });
        compare(item.nearbyDevices.map(d => d.dbusPath), paths.slice().sort());
    }

    function test_a_search_leaves_the_focus_on_a_device() {
        const t = bluetoothPage();
        const row = findChild(t.item, "bluetoothDevice-/bt/2");
        row.forceActiveFocus(Qt.TabFocusReason);
        const mouse = createTemporaryObject(deviceComponent, testCase, {
            dbusPath: "/bt/3",
            alias: "A mouse"
        });
        t.host.devices = [t.buds, t.keys, mouse];
        verify(findChild(t.item, "bluetoothDevice-/bt/3"));
        verify(row.control.activeFocus, "a new device leaves the focus");
        mouse.alias = "Mouse";
        verify(row.control.activeFocus, "a new order leaves the focus");
        t.keys.paired = true;
        t.keys.connected = true;
        verify(row.control.activeFocus, "a new state leaves the focus");
        t.host.devices = [t.keys, mouse];
        verify(row.control.activeFocus, "a device that goes away leaves the focus");
        compare(findChild(t.item, "bluetoothDevice-/bt/2"), row);
        compare(row.control.focusReason, Qt.TabFocusReason);

        t.host.devices = [mouse];
        verify(findChild(t.item, "bluetoothDevice-/bt/3").control.activeFocus, "the device at its place has the focus");
        t.host.devices = [];
        t.host.devices = [mouse];
        keyClick(Qt.Key_Backtab);
        verify(findChild(t.item, "bluetoothDevice-/bt/3").control.activeFocus, "Tab goes on from the list");
    }

    function test_a_search_leaves_the_open_device() {
        const t = bluetoothPage();
        const row = findChild(t.item, "bluetoothDevice-/bt/1");
        mouseClick(row.control);
        const forget = findChild(t.item, "bluetoothForget");
        verify(forget.visible);
        forget.forceActiveFocus(Qt.TabFocusReason);
        t.host.devices = [createTemporaryObject(deviceComponent, testCase, {
                dbusPath: "/bt/3",
                alias: "A mouse",
                paired: true,
                connected: true
            }), t.buds, t.keys];
        verify(findChild(t.item, "bluetoothDevice-/bt/3"));
        compare(findChild(t.item, "bluetoothDevice-/bt/1"), row);
        verify(row.chosen && forget.visible && isIn(forget, row));
        verify(forget.activeFocus, "the button has the focus at once");
        compare(forget.focusReason, Qt.TabFocusReason);
    }

    // The keys of the user must not press a different device.
    function test_a_device_that_goes_away_during_the_code_presses_no_other_device_data() {
        return [
            {
                tag: "in one step",
                cancels: false
            },
            {
                tag: "with the radio",
                cancels: false,
                goesOff: true
            },
            {
                tag: "after the end of the pairing",
                cancels: true
            }
        ];
    }

    function test_a_device_that_goes_away_during_the_code_presses_no_other_device(data) {
        const t = bluetoothPage();
        mouseClick(findChild(t.item, "bluetoothDevice-/bt/2").control);
        t.agent.pinCodeRequested("/bt/2", 9);
        verify(findChild(t.item, "bluetoothPin").activeFocus);
        if (data.cancels)
            t.agent.requestCancelled();
        if (data.goesOff)
            t.item.adapter.setPowered(false);
        t.host.devices = [t.buds];
        keyClick(Qt.Key_Space);
        keyClick(Qt.Key_Return);
        compare(t.buds.calls, []);
        verify(!findChild(t.item, "bluetoothDevice-/bt/1").chosen);
        compare(t.agent.answers.filter(answer => answer.startsWith("pin")), []);
    }

    // The code of a device shows in its row, and the other devices stay.
    function test_pairing_stays_in_the_row_of_the_device() {
        const t = bluetoothPage();
        const row = findChild(t.item, "bluetoothDevice-/bt/2");
        verify(!findChild(t.item, "bluetoothCancel").visible, "no form with no device");
        mouseClick(row.control);
        verify(findChild(t.item, "bluetoothCancel").visible);
        compare(t.keys.calls, ["pair"]);
        verify(row.busy);
        t.agent.confirmationRequested("/bt/2", 4711, 9);
        const code = findChild(t.item, "bluetoothCode");
        verify(code.visible);
        verify(isIn(code, row));
        compare(code.Accessible.name, "Pairing code 0 0 4 7 1 1");
        // The code and its two answers are on one line.
        const yes = findChild(t.item, "bluetoothConfirm");
        verify(waitForPolish(testCase.Window.window));
        compare(yes.mapToItem(t.item, 0, 0).y, code.mapToItem(t.item, 0, 0).y);
        compare(yes.Accessible.description, "Is this the code on the device?");
        verify(findChild(t.item, "bluetoothDevice-/bt/1").visible, "the other devices stay");
        findChild(t.item, "bluetoothConfirm").clicked();
        compare(t.agent.answers, ["confirm:true"]);
        // The device asks for its own code after that.
        t.agent.pinCodeRequested("/bt/2", 10);
        const pin = findChild(t.item, "bluetoothPin");
        verify(pin.visible && pin.activeFocus);
        pin.text = "0000";
        keyClick(Qt.Key_Return);
        compare(t.agent.answers, ["confirm:true", "pin:0000"]);
        t.keys.operationFinished("Pair", "org.bluez.Error.AuthenticationFailed");
        const problem = findChild(t.item, "bluetoothProblem");
        verify(problem.visible);
        verify(isIn(problem, row));
        compare(problem.text, "The code is not correct.");
    }

    // The field of the PIN hides after the answer and keeps the focus. A second Return, also from a key that stays down,
    // is no answer to the next question of the device.
    function test_return_in_the_hidden_pin_field_does_not_pair() {
        const t = bluetoothPage();
        mouseClick(findChild(t.item, "bluetoothDevice-/bt/2").control);
        t.agent.pinCodeRequested("/bt/2", 9);
        const pin = findChild(t.item, "bluetoothPin");
        tryCompare(pin, "activeFocus", true);
        pin.text = "0000";
        keyClick(Qt.Key_Return);
        compare(t.agent.answers.length, 1);
        t.agent.confirmationRequested("/bt/2", 4711, 10);
        verify(findChild(t.item, "bluetoothConfirm").enabled);
        keyClick(Qt.Key_Return);
        compare(t.agent.answers.length, 1);
        findChild(t.item, "bluetoothConfirm").clicked();
        compare(t.agent.answers[1], "confirm:true");
    }

    // The code of a passkey is shorter, and the change of the limit must not send the code to the accessibility bus.
    function test_no_undo_after_a_code_is_cleared_data() {
        return [
            {
                tag: "a second PIN",
                passkey: false,
                next: t => t.agent.pinCodeRequested("/bt/2", 10)
            },
            {
                tag: "a passkey after a PIN",
                passkey: false,
                next: t => t.agent.passkeyRequested("/bt/2", 10)
            },
            {
                tag: "a PIN after a passkey",
                passkey: true,
                next: t => t.agent.pinCodeRequested("/bt/2", 10)
            },
            {
                tag: "the answer",
                passkey: true,
                next: t => t.item.respond(true)
            },
            {
                tag: "a cancel",
                passkey: true,
                next: t => t.item.cancel()
            },
            {
                tag: "an error",
                passkey: true,
                next: t => t.keys.operationFinished("Pair", "org.bluez.Error.AuthenticationFailed")
            }
        ];
    }
    function test_no_undo_after_a_code_is_cleared(data) {
        const t = bluetoothPage();
        mouseClick(findChild(t.item, "bluetoothDevice-/bt/2").control);
        if (data.passkey)
            t.agent.passkeyRequested("/bt/2", 9);
        else
            t.agent.pinCodeRequested("/bt/2", 9);
        const pin = findChild(t.item, "bluetoothPin");
        tryCompare(pin, "activeFocus", true);
        compare(pin.maximumLength, data.passkey ? 6 : 16);
        keyClick(Qt.Key_1);
        keyClick(Qt.Key_2);
        verify(pin.length > 0 && pin.canUndo);
        verify(heardText.start(), "accessibility is on");
        data.next(t);
        verify(!heardText.stop(), "the code stays off the accessibility bus");
        verify(pin.length === 0);
        verify(!pin.canUndo);
    }

    // A paired device opens its actions in its row.
    function test_a_paired_device_connects_and_is_forgotten_in_its_row() {
        const t = bluetoothPage();
        const row = findChild(t.item, "bluetoothDevice-/bt/1");
        compare(row.value, "80%");
        mouseClick(row.control);
        const action = findChild(t.item, "bluetoothConfirm");
        compare(action.text, "Disconnect");
        verify(isIn(action, row));
        findChild(t.item, "bluetoothForget").clicked();
        compare(action.text, "Forget");
        verify(findChild(t.item, "bluetoothProblem").visible, "it says what forget does");
        action.clicked();
        compare(t.item.selectedDevice, null);
        verify(!findChild(t.item, "bluetoothCancel").visible);
    }

    function test_the_bluetooth_page_says_what_is_missing() {
        const t = bluetoothPage();
        verify(!findChild(t.item, "bluetoothUnavailable").visible);
        t.host.adapterList = [];
        const message = findChild(t.item, "bluetoothUnavailable");
        verify(message.visible);
        compare(message.text, "This computer has no Bluetooth.");
        verify(!findChild(t.item, "bluetoothSwitch").enabled);
        verify(!findChild(t.item, "bluetoothSearch").visible);
    }

    Component {
        id: soundHostComponent
        QtObject {
            property bool connected: true
            property var defaultSink: null
            property var defaultSource: null
            property var requests: []
            property QtObject connection: QtObject {
                signal operationFailed(string message)
                signal nodeRemoved(var node)
                function setDefaultSink(name) {
                    soundRequests.push("sink:" + name);
                }
                function setDefaultSource(name) {
                    soundRequests.push("source:" + name);
                }
                function setStreamTarget(id, name) {
                    soundRequests.push("stream:" + id + ":" + name);
                }
            }
            function reconnect() {
                soundRequests.push("reconnect");
            }
        }
    }
    property var soundRequests: []
    Component {
        id: nodeComponent
        QtObject {
            property string name
            property string description
            property string nick: ""
            property string iconName: ""
            property string applicationName: ""
            property string mediaName: ""
            property string mediaClass: "Audio/Sink"
            property string targetName: ""
            property string serial: ""
            property int channelCount: 2
            property bool canMove: true
            property bool muted: false
            property var volumes: [0.5]
            property real volumeLevel: 0.5
            signal propsChanged
            function setMuted(value) {
                muted = value;
            }
            function setVolumeLevel(value) {
                volumeLevel = value;
            }
        }
    }
    Component {
        id: soundProbeComponent
        QtObject {
            property bool playing: false
            property bool listening: false
            property real level: 0
            property string played: ""
            signal error(string message)
            function stop() {
                listening = false;
            }
            function playTestSound(name) {
                played = name;
            }
            function startInputTest(name) {
                listening = true;
            }
        }
    }
    Component {
        id: soundPanelComponent
        AudioPanel {}
    }

    function test_the_number_of_channels_has_its_plural_form() {
        const page = createTemporaryObject(soundPanelComponent, testCase.parent);
        const meta = channelCount => page.deviceMeta({
                name: "alsa.speakers",
                channelCount
            });
        compare(meta(6), "Audio device · 6 channels");
        pluralForms.use("AudioPanel");
        compare(meta(2), "Audio device · Stereo");
        compare(meta(4), "Audio device · few: 4 channels");
        compare(meta(6), "Audio device · many: 6 channels");
    }

    function test_the_spoken_percent_has_its_plural_form() {
        const page = createTemporaryObject(soundPanelComponent, testCase.parent);
        const probe = createTemporaryObject(soundProbeComponent, testCase);
        page.audioProbe = probe;
        probe.listening = true;
        const meter = findChild(page, "audioInputLevel");
        verify(meter);
        probe.level = 0.01;
        compare(meter.Accessible.name, "Microphone signal 1 percent");
        pluralForms.use("AudioPanel");
        probe.level = 0.03;
        compare(meter.Accessible.name, "few: Microphone signal 3 percent");
        probe.level = 0.5;
        compare(meter.Accessible.name, "many: Microphone signal 50 percent");

        const line = findChild(panel(powerComponent), "powerBattery");
        const reading = mockBattery.displayDevice;
        const charge = percentage => {
            mockBattery.displayDevice = Object.assign({}, reading, {
                percentage,
                timeToEmpty: 0
            });
            return line.Accessible.name;
        };
        pluralForms.use("phosphorshell");
        compare(charge(3), "few: Battery charge 3 percent");
        compare(charge(50), "many: Battery charge 50 percent");
        mockBattery.displayDevice = reading;
    }

    // The sound page: the outputs with their choice and test, the inputs with
    // their level, and each app with its own volume and output.
    function test_the_sound_page_keeps_its_functions() {
        soundRequests = [];
        // The page is the first of these objects, so that it goes away before
        // the devices that it shows.
        const item = createTemporaryObject(soundPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const speakers = createTemporaryObject(nodeComponent, testCase, {
            name: "alsa.speakers",
            description: "Speakers"
        });
        const headphones = createTemporaryObject(nodeComponent, testCase, {
            name: "bluez.headphones",
            description: "Headphones"
        });
        const microphone = createTemporaryObject(nodeComponent, testCase, {
            name: "alsa.microphone",
            description: "Microphone",
            mediaClass: "Audio/Source"
        });
        // qmlformat reads no property with the name "id", so this node is a text.
        const player = Qt.createQmlObject(`import QtQuick
            QtObject {
                property int id: 7
                property string name: "player"
                property string description
                property string nick
                property string iconName
                property string applicationName: "Player"
                property string mediaClass: "Stream/Output/Audio"
                property string targetName
                property string serial
                property int channelCount: 2
                property bool canMove: true
                property bool muted: false
                property var volumes: [0.5]
                property real volumeLevel: 0.5
                signal propsChanged
                function setMuted(value) { muted = value; }
                function setVolumeLevel(value) { volumeLevel = value; }
            }`, testCase);
        const host = createTemporaryObject(soundHostComponent, testCase, {
            defaultSink: speakers,
            defaultSource: microphone
        });
        const probe = createTemporaryObject(soundProbeComponent, testCase);
        item.sinkModel = createTemporaryObject(listComponent, testCase, {
            list: [speakers, headphones]
        });
        item.sourceModel = createTemporaryObject(listComponent, testCase, {
            list: [microphone]
        });
        item.streamModel = createTemporaryObject(listComponent, testCase, {
            list: [player]
        });
        item.audioProbe = probe;
        item.serviceHost = host;
        waitForRendering(item);
        verify(findChild(item, "audioDevice-alsa.speakers").selected);
        const other = findChild(item, "audioDevice-bluez.headphones");
        mouseClick(other.control);
        compare(soundRequests, ["sink:bluez.headphones"]);
        verify(other.busy);
        host.defaultSink = headphones;
        verify(other.selected && !other.busy);
        findChild(item, "audioTestSound").clicked();
        compare(probe.played, "bluez.headphones");

        const tabs = findChild(item, "audioTabs");
        tabs.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        compare(item.tab, "input");
        verify(findChild(item, "audioDevice-alsa.microphone").selected);
        findChild(item, "audioTestMicrophone").clicked();
        verify(probe.listening);
        keyClick(Qt.Key_Right);
        compare(item.tab, "apps");
        verify(!probe.listening, "the test stops with its tab");
        verify(!findChild(item, "audioVolume").visible);
        const app = findChild(item, "audioApp-Player");
        findChild(app, "detailVolumeMute").clicked();
        compare(player.muted, true);
        // The outputs of an app are closed until its button opens them.
        const outputs = findChild(app, "audioAppOutputs");
        const route = findChild(app, "audioAppRoute");
        verify(route.visible && !outputs.visible);
        route.clicked();
        verify(outputs.visible);
        verify(findChild(app, "audioAppOutput-0").selected);
        compare(findChild(app, "audioAppOutput-1").icon, "headphones");
        findChild(app, "audioAppOutput-2").control.clicked();
        compare(soundRequests[1], "stream:7:alsa.speakers");
        verify(!findChild(app, "audioAppOutputGone").shown);
        player.targetName = "gone";
        verify(findChild(app, "audioAppOutputGone").shown);
        route.clicked();
        compare(route.text, "Output of Player, disconnected");
        compare(route.iconName, "warning");
        route.clicked();
        const first = findChild(app, "audioAppOutput-0");
        first.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Up);
        verify(findChild(app, "audioAppOutput-2").activeFocus);
        keyClick(Qt.Key_Down);
        verify(first.activeFocus);
        player.canMove = false;
        verify(!first.enabled);
        player.canMove = true;

        // A second app that starts leaves the open outputs and the focus.
        first.forceActiveFocus(Qt.TabFocusReason);
        const alert = createTemporaryObject(nodeComponent, testCase, {
            name: "alert",
            applicationName: "Alert",
            mediaClass: "Stream/Output/Audio"
        });
        item.streamModel = createTemporaryObject(listComponent, testCase, {
            list: [alert, player]
        });
        verify(findChild(item, "audioApp-Alert") !== null);
        compare(findChild(item, "audioApp-Player"), app);
        verify(outputs.visible && first.activeFocus);
        tryVerify(() => findChild(item, "audioApp-Alert").y < app.y, 5000, "the rows have the order of their names");
        item.streamModel = createTemporaryObject(listComponent, testCase, {
            list: [player]
        });
        compare(findChild(item, "audioApp-Alert"), null);
        verify(outputs.visible && first.activeFocus);

        // With one output there is a choice only while the output of the app is gone.
        item.sinkModel = createTemporaryObject(listComponent, testCase, {
            list: [speakers]
        });
        verify(route.visible && outputs.visible);
        findChild(app, "audioAppOutput-0").forceActiveFocus(Qt.TabFocusReason);
        player.targetName = "";
        verify(!route.visible && !outputs.visible && !app.open);
        verify(findChild(app, "detailVolumeSlider").activeFocus, "the slider has the focus");

        host.connected = false;
        const message = findChild(item, "audioUnavailable");
        verify(message.visible);
        compare(message.text, "The sound service does not run.");
        verify(!tabs.visible);
    }

    // A device or an app that comes or goes leaves the focus in its list.
    function test_the_sound_page_keeps_the_focus_when_devices_change() {
        const item = createTemporaryObject(soundPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const list = nodes => createTemporaryObject(listComponent, testCase, {
                list: nodes
            });
        const sink = name => createTemporaryObject(nodeComponent, testCase, {
                name,
                description: name
            });
        const stream = name => createTemporaryObject(nodeComponent, testCase, {
                name,
                applicationName: name,
                mediaClass: "Stream/Output/Audio"
            });
        const speakers = sink("speakers");
        const display = sink("display");
        const buds = sink("buds");
        const music = stream("Music");
        const film = stream("Film");
        item.sinkModel = list([speakers, display]);
        item.sourceModel = list([]);
        item.streamModel = list([music, film]);
        item.audioProbe = createTemporaryObject(soundProbeComponent, testCase);
        item.serviceHost = createTemporaryObject(soundHostComponent, testCase);
        waitForRendering(item);

        const device = findChild(item, "audioDevice-display");
        device.forceActiveFocus(Qt.TabFocusReason);
        item.sinkModel = list([buds, speakers, display]);
        verify(device.activeFocus, "a new device leaves the focus");
        item.sinkModel = list([buds, speakers]);
        verify(findChild(item, "audioDevice-speakers").activeFocus, "the row at its place has the focus");
        item.sinkModel = list([]);
        verify(findChild(item, "audioTabs").activeFocus, "the tabs have the focus with no device");

        item.sinkModel = list([speakers, display]);
        findChild(item, "audioDevice-display").forceActiveFocus(Qt.TabFocusReason);
        soundRequests = [];
        item.tab = "apps";
        verify(findChild(item, "audioTabs").activeFocus, "a hidden device has no focus");
        keyClick(Qt.Key_Down);
        compare(soundRequests, []);
        item.tab = "apps";
        const app = findChild(item, "audioApp-Music");
        findChild(app, "audioAppRoute").clicked();
        const second = findChild(app, "audioAppOutput-2");
        second.forceActiveFocus(Qt.TabFocusReason);
        item.sinkModel = list([buds, speakers, display]);
        verify(second.activeFocus, "a new output leaves the focus");
        compare(second.objectName, "audioAppOutput-3");
        speakers.description = "Television";
        compare(second.text, "Television");
        verify(second.activeFocus, "a new name leaves the focus");
        item.sinkModel = list([buds, display]);
        verify(findChild(app, "audioAppOutput-0").activeFocus, "the default output has the focus");
        item.sinkModel = list([speakers]);
        verify(!app.open);
        const slider = findChild(app, "detailVolumeSlider");
        verify(slider.activeFocus, "the slider has the focus");

        // The focus is on a real output when the choice goes away.
        item.sinkModel = list([speakers, display]);
        findChild(app, "audioAppRoute").clicked();
        findChild(app, "audioAppOutput-2").forceActiveFocus(Qt.TabFocusReason);
        item.sinkModel = list([speakers]);
        verify(slider.activeFocus, "the slider has the focus again");

        item.streamModel = list([film]);
        verify(findChild(findChild(item, "audioApp-Film"), "detailVolumeSlider").activeFocus, "the next app has the focus");
        item.tab = "output";
        verify(findChild(item, "audioTabs").activeFocus, "a different tab has the focus on the tabs");
        item.tab = "apps";
        findChild(findChild(item, "audioApp-Film"), "detailVolumeSlider").forceActiveFocus(Qt.TabFocusReason);
        item.streamModel = list([]);
        verify(findChild(item, "audioTabs").activeFocus, "the tabs have the focus with no app");
    }

    function test_the_sound_page_with_no_device_says_so() {
        const item = createTemporaryObject(soundPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        item.sinkModel = createTemporaryObject(listComponent, testCase);
        item.sourceModel = createTemporaryObject(listComponent, testCase);
        item.streamModel = createTemporaryObject(listComponent, testCase);
        item.audioProbe = createTemporaryObject(soundProbeComponent, testCase);
        item.serviceHost = createTemporaryObject(soundHostComponent, testCase);
        const none = findChild(item, "audioNone");
        verify(none.visible);
        compare(none.text, "No output devices");
        verify(!findChild(item, "audioVolume").visible);
        item.tab = "apps";
        compare(none.text, "No app plays sound");
    }

    Component {
        id: scrollComponent
        PanelScroll {
            property alias above: aboveRepeater
            property alias rows: rowsRepeater
            width: 300
            height: 200
            Column {
                width: parent.width
                Repeater {
                    id: aboveRepeater
                    model: 0
                    PanelRow {
                        text: "Above"
                    }
                }
            }
            Column {
                width: parent.width
                Repeater {
                    id: rowsRepeater
                    model: 0
                    PanelRow {
                        required property int index
                        text: "Row " + index
                    }
                }
            }
        }
    }

    // A list that is made again has no positions before the next frame. The
    // focus still brings its row into view.
    function test_the_focus_on_a_new_row_scrolls_to_it() {
        const scroll = createTemporaryObject(scrollComponent, testCase.parent);
        waitForRendering(scroll);
        scroll.above.model = 10;
        scroll.rows.model = 20;
        const last = scroll.rows.itemAt(19);
        last.forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => scroll.contentHeight > 2 * scroll.height);
        waitForRendering(scroll);
        const top = last.mapToItem(scroll, 0, 0).y;
        verify(top >= 0 && top + last.height <= scroll.height, "the row is in view");
    }

    function test_two_streams_of_one_app_have_different_names() {
        const item = createTemporaryObject(soundPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        item.sinkModel = createTemporaryObject(listComponent, testCase);
        item.sourceModel = createTemporaryObject(listComponent, testCase);
        item.streamModel = createTemporaryObject(listComponent, testCase, {
            list: ["Radio", "Film"].map(media => createTemporaryObject(nodeComponent, testCase, {
                    name: media,
                    applicationName: "Browser",
                    mediaName: media,
                    mediaClass: "Stream/Output/Audio"
                }))
        });
        item.audioProbe = createTemporaryObject(soundProbeComponent, testCase);
        item.serviceHost = createTemporaryObject(soundHostComponent, testCase);
        item.tab = "apps";
        verify(findChild(item, "audioApp-Browser, Radio") !== null);
        verify(findChild(item, "audioApp-Browser, Film") !== null);
    }

    // The rows of a list from the top to the bottom.
    function namesOf(item: Item, prefix: string): var {
        const found = [];
        const search = parent => {
            for (const child of parent.children) {
                if (child.objectName.startsWith(prefix) && child.visible)
                    found.push([child.mapToItem(item, 0, 0).y, child.objectName.slice(prefix.length)]);
                search(child);
            }
        };
        search(item);
        return found.sort((a, b) => a[0] - b[0]).map(row => row[1]);
    }

    function test_the_sound_page_sorts_by_name() {
        const item = createTemporaryObject(soundPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const list = nodes => createTemporaryObject(listComponent, testCase, {
                list: nodes
            });
        const device = (name, description) => createTemporaryObject(nodeComponent, testCase, {
                name,
                description
            });
        const ten = device("a", "Output 10");
        const two = device("b", "Output 2");
        const small = device("c", "analog");
        // Two devices with one name keep one order, whatever the service gives.
        const twinB = device("twin.b", "Output 3");
        const twinA = device("twin.a", "Output 3");
        item.sinkModel = list([ten, two, twinB, small, twinA]);
        item.sourceModel = list([device("m10", "Input 10"), device("m1", "Input 1")]);
        const streams = [["Player 10", ""], ["player 2", ""], ["Browser", "Radio"], ["Browser", "Film"]].map(([applicationName, mediaName]) => createTemporaryObject(nodeComponent, testCase, {
                name: applicationName,
                applicationName,
                mediaName,
                mediaClass: "Stream/Output/Audio"
            }));
        item.streamModel = list(streams);
        item.audioProbe = createTemporaryObject(soundProbeComponent, testCase);
        item.serviceHost = createTemporaryObject(soundHostComponent, testCase);
        tryVerify(() => JSON.stringify(namesOf(item, "audioDevice-")) === JSON.stringify(["c", "b", "twin.a", "twin.b", "a"]), 5000, "outputs");
        compare(item.sink, ten, "with no default, the page has the output of the volume slider of the main page");

        // A new name moves its row, and the row keeps the focus.
        const row = findChild(item, "audioDevice-b");
        row.forceActiveFocus(Qt.TabFocusReason);
        two.description = "Output 11";
        tryVerify(() => JSON.stringify(namesOf(item, "audioDevice-")) === JSON.stringify(["c", "twin.a", "twin.b", "a", "b"]), 5000, "a new name");
        verify(row.activeFocus);

        item.tab = "input";
        tryVerify(() => JSON.stringify(namesOf(item, "audioDevice-")) === JSON.stringify(["m1", "m10"]), 5000, "inputs");

        // The streams of one app keep the order of the service, so that a new track moves no row.
        item.tab = "apps";
        tryVerify(() => JSON.stringify(namesOf(item, "audioApp-")) === JSON.stringify(["Browser, Radio", "Browser, Film", "player 2", "Player 10"]), 5000, "apps");
        streams[2].mediaName = "Zebra";
        waitForRendering(item);
        compare(namesOf(item, "audioApp-"), ["Browser, Zebra", "Browser, Film", "player 2", "Player 10"]);
    }

    // The slider of the main page sets the first output then, and so does the
    // sound page.
    function test_the_sound_page_with_no_default_uses_the_first_device() {
        const item = createTemporaryObject(soundPanelComponent, testCase.parent, {
            width: 410,
            height: 760
        });
        const speakers = createTemporaryObject(nodeComponent, testCase, {
            name: "alsa.speakers",
            description: "Speakers"
        });
        item.sinkModel = createTemporaryObject(listComponent, testCase, {
            list: [speakers]
        });
        item.sourceModel = createTemporaryObject(listComponent, testCase);
        item.streamModel = createTemporaryObject(listComponent, testCase);
        item.audioProbe = createTemporaryObject(soundProbeComponent, testCase);
        item.serviceHost = createTemporaryObject(soundHostComponent, testCase);
        verify(findChild(item, "audioDevice-alsa.speakers").selected);
        const volume = findChild(item, "audioVolume");
        verify(volume.visible);
        compare(volume.node, speakers);
        verify(waitForPolish(testCase.Window.window), "the row has its place");
        // The service makes the first device the default: `sink` is the same.
        mouseClick(findChild(item, "audioDevice-alsa.speakers").control);
        compare(item.requestedDevice, "alsa.speakers");
        item.serviceHost.defaultSink = speakers;
        compare(item.requestedDevice, "", "the choice is done");
        // One more press asks for nothing.
        mouseClick(findChild(item, "audioDevice-alsa.speakers").control);
        compare(item.requestedDevice, "");
        // The user takes back a choice before the service made it.
        const display = createTemporaryObject(nodeComponent, testCase, {
            name: "alsa.display",
            description: "Display"
        });
        item.sinkModel = createTemporaryObject(listComponent, testCase, {
            list: [speakers, display]
        });
        soundRequests = [];
        item.selectDevice(display);
        item.selectDevice(speakers);
        compare(soundRequests, ["sink:alsa.display", "sink:alsa.speakers"]);
        item.tab = "input";
        compare(item.device, null);
    }

    // A page has no line above its name and no sentence that explains it. The
    // battery line has only numbers.
    function test_a_page_has_only_its_name_in_its_header() {
        const item = panel(powerComponent);
        waitForRendering(item);
        const texts = [];
        const walk = node => {
            if (node.visible === false)
                return;
            if (typeof node.text === "string" && node.lineCount !== undefined && typeof node.clicked !== "function" && node.text !== "")
                texts.push(node.text);
            for (const child of node.children || [])
                walk(child);
        };
        walk(item);
        compare(texts, ["Power", "82%", "3 h 20 min", "Balanced", "Power saver", "Performance", "Battery details", "82%"]);
    }
}
