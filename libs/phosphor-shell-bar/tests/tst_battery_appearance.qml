// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Theme
import Phosphor.Service.UPower

TestCase {
    id: testCase
    name: "BatteryAndAppearanceDetails"
    when: windowShown
    QtObject {
        id: battery
        property bool isPresent: true
        property real percentage: 82
        property int state: UPowerDevice.Discharging
        property real timeToEmpty: 21600
        property real timeToFull: 0
        property real healthPercentage: 92
        property real energyRate: 8.2
        property real energy: 41
        property real energyCapacity: 50
        property string iconName: "battery"
    }
    QtObject {
        id: powerHost
        property bool available: true
        property bool pending: false
        property bool onBattery: true
        property var displayDevice: battery
        function refresh() {
        }
    }
    QtObject {
        id: mockController
        property bool powerAvailable: true
        property string powerProfile: "balanced"
        property var powerProfiles: ["balanced", "power-saver"]
        property bool powerPending: false
        property string powerError: ""
        property string mode: "dark"
        property bool systemAvailable: true
        // As the controller: known only while the mode is "system".
        property bool systemKnown: false
        property bool systemDark: false
        property bool effectiveDark: true
        property bool previewActive: false
        property string error: ""
        property string lastAction: ""
        function setPowerProfile(value) {
            lastAction = value;
        }
        function setMode(value) {
            mode = value;
            lastAction = value;
        }
        function refresh() {
            lastAction = "refresh";
        }
    }
    ListModel {
        id: emptyDevices
    }
    Component {
        id: devicesComponent
        ListModel {
            dynamicRoles: true
        }
    }
    Component {
        id: batteryComponent
        BatteryPanel {
            serviceHost: powerHost
            deviceModel: emptyDevices
            controller: mockController
        }
    }
    Component {
        id: darkComponent
        DarkModePanel {
            controller: mockController
        }
    }
    Component {
        id: wallpaperComponent
        WallpaperPanel {}
    }
    Component {
        id: spyComponent
        SignalSpy {}
    }
    function panel(component, values) {
        const item = createTemporaryObject(component, testCase.parent, Object.assign({
            width: 410,
            height: 760
        }, values || {}));
        verify(item);
        return item;
    }
    function init() {
        battery.isPresent = true;
        battery.percentage = 82;
        battery.state = UPowerDevice.Discharging;
        battery.timeToEmpty = 21600;
        battery.timeToFull = 0;
        powerHost.available = true;
        powerHost.pending = false;
        mockController.powerAvailable = true;
        mockController.powerPending = false;
        mockController.powerProfile = "balanced";
        mockController.powerProfiles = ["balanced", "power-saver"];
        mockController.mode = "dark";
        mockController.systemAvailable = true;
        mockController.systemKnown = false;
        mockController.systemDark = false;
        mockController.lastAction = "";
    }
    function test_the_spoken_charge_has_its_plural_form() {
        const meter = findChild(panel(batteryComponent), "batteryChargeLevel");
        verify(meter);
        compare(meter.Accessible.name, "Battery charge 82 percent");
        pluralForms.use("phosphorshell");
        battery.percentage = 3;
        compare(meter.Accessible.name, "few: Battery charge 3 percent");
        battery.percentage = 50;
        compare(meter.Accessible.name, "many: Battery charge 50 percent");
    }
    function test_battery_service_and_desktop_states_are_distinct() {
        const item = panel(batteryComponent);
        compare(item.resolvedPowerService, powerHost);
        verify(findChild(item, "batteryCharge").visible);
        verify(!findChild(item, "batteryAbsent").visible);
        battery.isPresent = false;
        verify(findChild(item, "batteryAbsent").visible);
        verify(!findChild(item, "batteryCharge").visible);
        powerHost.available = false;
        verify(findChild(item, "batteryUnavailable").visible);
        verify(!findChild(item, "batteryAbsent").visible);
        verify(!findChild(item, "batteryCharge").visible);
    }
    function test_estimates_and_full_charge_do_not_invent_time() {
        const item = panel(batteryComponent);
        const charge = findChild(item, "batteryCharge");
        compare(charge.value, "6 h 0 min");
        compare(charge.description, "");
        battery.timeToEmpty = 0;
        compare(charge.value, "");
        verify(charge.description.indexOf("Calculating") >= 0);
        battery.state = UPowerDevice.Charging;
        verify(charge.description.indexOf("Charging") >= 0);
        compare(charge.status, "Charging");
        battery.timeToFull = 1800;
        compare(charge.value, "Full in 30 min");
        battery.state = UPowerDevice.FullyCharged;
        compare(charge.description, "Fully charged");
        compare(charge.value, "");
    }
    function test_power_saver_requires_supported_service_and_low_battery() {
        const item = panel(batteryComponent);
        const button = findChild(item, "batteryPowerSaver");
        verify(!button.visible);
        battery.percentage = 8;
        verify(button.visible);
        verify(button.enabled);
        button.clicked();
        compare(mockController.lastAction, "power-saver");
        mockController.powerPending = true;
        verify(!button.enabled);
        mockController.powerAvailable = false;
        verify(!button.visible);
        mockController.powerAvailable = true;
        mockController.powerProfiles = ["balanced"];
        verify(!button.visible);
    }
    function test_the_kind_of_a_device_gives_its_icon() {
        const item = panel(batteryComponent);
        for (const [type, model, icon] of [[UPowerDevice.Headset, "Buds", "headphones"], [UPowerDevice.Keyboard, "K3", "keyboard"], [UPowerDevice.GamingInput, "Pad", "game"], [UPowerDevice.BluetoothGeneric, "Mouse M2", "mouse"], [UPowerDevice.Ups, "Tower", "battery"]])
            compare(item.deviceIcon({
                type,
                model,
                iconName: "battery-full-symbolic",
                state: UPowerDevice.Discharging
            }), icon, model);
    }
    Component {
        id: deviceComponent
        QtObject {
            property string model
            property string nativePath
            property bool isPresent: true
            property bool isLaptopBattery: false
            property int type: UPowerDevice.Mouse
            property int state: UPowerDevice.Discharging
            property real percentage: 50
            property real timeToEmpty: 0
            property real timeToFull: 0
            property real healthPercentage: 0
        }
    }
    function test_the_devices_have_the_order_of_their_names() {
        const device = (model, isLaptopBattery) => createTemporaryObject(deviceComponent, testCase, {
                model,
                nativePath: model,
                isLaptopBattery: isLaptopBattery ?? false
            });
        const ten = device("Pad 10");
        const list = createTemporaryObject(devicesComponent, testCase);
        const item = panel(batteryComponent, {
            deviceModel: list
        });
        for (const entry of [ten, device("Pad 2"), device("mouse"), device("Z cell", true), device("B cell", true)])
            list.append({
                device: entry
            });
        const section = findChild(item, "batteryDevices");
        const shown = () => {
            const rows = Array.from(section.children[1].children).filter(row => row.visible && row.device);
            return rows.sort((a, b) => a.y - b.y);
        };
        const names = () => shown().map(row => row.text).join(", ");
        tryVerify(() => names() === "B cell, Z cell, mouse, Pad 2, Pad 10", 5000);
        // An open row moves with its device.
        const row = shown()[4];
        row.clicked();
        verify(row.open);
        // A device can get its name after it is in the list.
        ten.model = "Keyboard";
        tryVerify(() => names() === "B cell, Z cell, Keyboard, mouse, Pad 2", 5000);
        compare(shown()[2], row);
        verify(row.open);
        list.remove(1);
        tryVerify(() => names() === "B cell, Z cell, Keyboard, mouse", 5000);
    }
    function test_battery_links_to_power_profile_detail() {
        const item = panel(batteryComponent);
        const spy = createTemporaryObject(spyComponent, testCase, {
            target: item,
            signalName: "panelRequested"
        });
        findChild(item, "batteryPowerProfile").clicked();
        compare(spy.count, 1);
        compare(spy.signalArguments[0][0], "power");
    }
    function test_dark_mode_keyboard_choices_skip_unavailable_system() {
        const item = panel(darkComponent);
        const dark = findChild(item, "colorMode_dark");
        const system = findChild(item, "colorMode_system");
        dark.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(mockController.lastAction, "system");
        verify(system.activeFocus);
        mockController.systemDark = !mockController.systemDark;
        compare(findChild(item, "colorMode_system"), system);
        verify(system.activeFocus);
        mockController.systemAvailable = false;
        verify(!system.enabled);
        dark.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(mockController.lastAction, "light");
    }
    function test_dark_mode_claims_no_system_mode_that_it_does_not_know() {
        const item = panel(darkComponent);
        const system = findChild(item, "colorMode_system");
        // A mode of its own: the value that the controller holds can be the shell's own, so no
        // mode is claimed, and the choice stays open.
        compare(mockController.mode, "dark");
        compare(system.value, "");
        verify(system.enabled);
        // Following, with the mode of the system known.
        mockController.mode = "system";
        mockController.systemKnown = true;
        compare(system.value, "Light");
        mockController.systemDark = true;
        compare(system.value, "Dark");
        // Following while the read waits: no mode is claimed.
        mockController.systemKnown = false;
        compare(system.value, "");
        verify(system.enabled);
        mockController.systemAvailable = false;
        compare(system.description, "The system preference is unavailable.");
    }
    function test_wallpaper_reads_current_output_and_opens_shared_workspace() {
        const before = AppearanceStore.values;
        const sharedPath = decodeURIComponent(String(Qt.resolvedUrl("../../phosphor-shell-picker/wallpapers/linen.svg")).slice(7));
        const outputPath = decodeURIComponent(String(Qt.resolvedUrl("../../phosphor-shell-picker/wallpapers/graphite.svg")).slice(7));
        const next = Object.assign({}, before, {
            wallpapers: {
                "": {
                    path: sharedPath,
                    fit: "fit"
                },
                "DP-1": {
                    path: outputPath,
                    fit: "fill"
                }
            }
        });
        verify(AppearanceStore.beginPreview());
        verify(AppearanceStore.setValues(next));
        const item = panel(wallpaperComponent, {
            screenName: "DP-1"
        });
        compare(item.imagePath, outputPath);
        compare(item.fit, "fill");
        verify(String(item.imageUrl).startsWith("file:///"));
        item.screenName = "DP-2";
        compare(item.imagePath, sharedPath);
        const spy = createTemporaryObject(spyComponent, testCase, {
            target: item,
            signalName: "appearanceRequested"
        });
        findChild(item, "chooseWallpaper").clicked();
        compare(spy.signalArguments[0][0], "wallpaper");
        AppearanceStore.endPreview();
        compare(AppearanceStore.values, before);
    }
    // At first start the store has no picture, and the desktop shows the
    // default picture of the shell. The page shows the same picture.
    function test_wallpaper_shows_the_default_picture_of_the_shell() {
        const before = AppearanceStore.values;
        verify(AppearanceStore.beginPreview());
        verify(AppearanceStore.setValues(Object.assign({}, before, {
            wallpapers: {}
        })));
        const picture = Qt.resolvedUrl("../../phosphor-shell-picker/wallpapers/linen.svg");
        const item = panel(wallpaperComponent, {
            defaultImage: picture
        });
        compare(item.imagePath, "");
        compare(String(item.imageUrl), String(picture));
        const image = findChild(item, "wallpaperPreview");
        tryCompare(image, "status", Image.Ready);
        verify(!findChild(item, "wallpaperMissing").visible);
        // The two rows are one list, as on the other pages.
        const displays = findChild(item, "wallpaperDisplays");
        tryVerify(() => findChild(item, "wallpaperStyle").y === displays.y + displays.height);
        // The corners of the picture are round.
        if (GraphicsInfo.api !== GraphicsInfo.Software) {
            const shot = grabImage(item);
            const at = image.mapToItem(item, 0, 0);
            const x = Math.round(at.x), y = Math.round(at.y);
            verify(Qt.colorEqual(shot.pixel(x, y), shot.pixel(x - 4, y - 4)), "the corner shows the card");
            verify(!Qt.colorEqual(shot.pixel(x + 12, y + 12), shot.pixel(x - 4, y - 4)));
        }
        item.defaultImage = "";
        verify(findChild(item, "wallpaperMissing").visible);
        AppearanceStore.endPreview();
    }
    function cleanup() {
        pluralForms.drop();
        if (AppearanceStore.editing)
            AppearanceStore.endPreview();
    }
}
