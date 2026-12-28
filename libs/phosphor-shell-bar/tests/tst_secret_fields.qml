// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Service.Network

// The fields of the Wi-Fi page and the Bluetooth page that take a password or a code.
TestCase {
    id: testCase
    name: "SecretFields"
    when: windowShown

    Component {
        id: networkPanelComponent
        NetworkPanel {}
    }
    Component {
        id: bluetoothPanelComponent
        BluetoothPanel {}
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

    // Undo does not bring a password back that the page cleared, also when the user deleted it before. The checks do not
    // compare the text, because a failure would write it to the log.
    function test_no_undo_after_a_password_is_cleared_data() {
        const rows = [];
        for (const way of ["a cancel", "a join", "an other network"]) {
            for (const deleted of [false, true]) {
                rows.push({
                    tag: way + (deleted ? ", deleted before" : ""),
                    way: way,
                    deleted: deleted
                });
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
        const field = findChild(item, "wifiPassword");
        item.choose(home);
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
        else
            item.connectNetwork(null);
        verify(!heardText.stop(), "the password stays off the accessibility bus");
        compare(item.connecting, data.way === "a join");
        verify(field.length === 0);
        verify(!field.canUndo);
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
        t.item.choose(t.keys);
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

    // The field of the PIN hides after the answer and keeps the focus. A second Return, also from a key that stays down,
    // is no answer to the next question of the device.
    function test_return_in_the_hidden_pin_field_does_not_pair() {
        const t = bluetoothPage();
        t.item.choose(t.keys);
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
}
