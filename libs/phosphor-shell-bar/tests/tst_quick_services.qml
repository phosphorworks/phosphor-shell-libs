// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Service.Network
import "../../../tests/qml/FocusChecks.js" as FocusChecks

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
    Component {
        id: nightLightComponent
        NightLightPanel {
            controller: mockController
        }
    }
    Component {
        id: powerComponent
        PowerProfilesPanel {
            controller: mockController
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

    function init() {
        mockController.nightLightAvailable = true;
        mockController.nightLightScheduleAvailable = true;
        mockController.nightLightEnabled = true;
        mockController.nightLightRunning = true;
        mockController.nightLightInhibited = false;
        mockController.nightLightPaused = false;
        mockController.nightLightTemperature = 4500;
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
        compare(findChild(item, "nightLightSchedule-automatic").enabled, false);
        compare(findChild(item, "nightLightSchedule-custom").enabled, false);
        compare(findChild(item, "nightLightSchedule-manual").enabled, true);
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

    function test_theTemperatureKnobHasARing() {
        const item = panel(nightLightComponent);
        FocusChecks.knobHasARing(testCase, findChild(item, "nightLightTemperature"));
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
        keyClick(Qt.Key_Left);
        compare(mockController.lastAction, "temperature");
        compare(mockController.lastArguments, [4400]);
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
}
