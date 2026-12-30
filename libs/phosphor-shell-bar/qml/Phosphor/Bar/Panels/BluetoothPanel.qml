// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Style as Style
import Phosphor.Widgets
import Phosphor.Service.Bluetooth
import "DesignIcons.js" as DesignIcons

QuickDetailFrame {
    id: root
    title: qsTr("Bluetooth")
    property var serviceHost: btHost
    // The user turns the adapter on or off. The page then does it itself.
    signal adapterRequested(string path, bool enable)
    // The page shows one adapter: the one that the user chose, else one that is on, else the first one.
    property string adapterPath: ""
    // Stays while the adapter is away, so the page goes back to it.
    property string chosenPath: ""
    readonly property int poweredCount: {
        let count = 0;
        for (let i = 0; i < root.serviceHost.adapterCount; ++i)
            count += root.serviceHost.adapterAt(i)?.powered ? 1 : 0;
        return count;
    }
    property int lastPoweredCount: 0
    // The adapters in the order of their names.
    readonly property var _adapters: {
        const result = [];
        for (let i = 0; i < root.serviceHost.adapterCount; ++i) {
            const adapter = root.serviceHost.adapterAt(i);
            if (adapter)
                result.push(adapter);
        }
        return result.sort((a, b) => NameOrder.compare(a.alias, b.alias) || root._pathOrder(a, b));
    }
    // Not from adapterIndex: that binding can be one step behind the list, and a wrong adapter ends the task of a device.
    // Without the chosen one, it is the first one of the service, as in pickAdapter(). Another one would get a scan.
    readonly property var adapter: root._adapters.find(adapter => adapter.dbusPath === root.adapterPath) ?? root.serviceHost.adapterAt(0) ?? null
    readonly property int adapterIndex: Math.max(0, root._adapters.indexOf(root.adapter))
    readonly property bool hasAdapters: serviceHost.adapterCount > 1
    readonly property var agent: serviceHost.agent
    readonly property bool powered: adapter !== null && adapter.powered
    readonly property var deviceList: {
        const result = [];
        for (let i = 0; i < root.serviceHost.deviceCount; ++i) {
            const device = root.serviceHost.deviceAt(i);
            if (device && root.adapter && device.adapter === root.adapter.dbusPath)
                result.push(device);
        }
        return result.sort(root._deviceOrder);
    }
    readonly property var pairedDevices: deviceList.filter(device => device.paired && device.connected).concat(deviceList.filter(device => device.paired && !device.connected))
    readonly property var nearbyDevices: deviceList.filter(device => !device.paired)
    readonly property string searchQuery: deviceSearch.text
    readonly property string _normalizedQuery: searchQuery.trim().toLowerCase()
    // The chosen device stays, because its row has the form.
    readonly property var filteredPairedDevices: {
        if (root._normalizedQuery === "")
            return root.pairedDevices;
        return root.pairedDevices.filter(device => device === root.selectedDevice || root.deviceName(device).toLowerCase().includes(root._normalizedQuery) || String(device.address || "").toLowerCase().includes(root._normalizedQuery));
    }
    readonly property var filteredNearbyDevices: {
        if (root._normalizedQuery === "")
            return root.nearbyDevices;
        return root.nearbyDevices.filter(device => device === root.selectedDevice || root.deviceName(device).toLowerCase().includes(root._normalizedQuery) || String(device.address || "").toLowerCase().includes(root._normalizedQuery));
    }
    readonly property bool searchEmpty: root.deviceList.length > 0 && root._normalizedQuery !== "" && root.filteredPairedDevices.length === 0 && root.filteredNearbyDevices.length === 0
    property var selectedDevice: null
    property string flow: ""
    property string pendingOperation: ""
    property double requestId: 0
    property string requestKind: ""
    property string pairingCode: ""
    property int enteredDigits: 0
    property string errorText: ""
    property string notice: ""
    property bool ready: false
    property var discoveryAdapter: null
    property bool restoreHidden: false
    readonly property bool busy: pendingOperation !== ""
    cancelTask: root.cancel
    BluetoothHost {
        id: btHost
    }

    // Runs when the adapters change or one comes on, not when one goes off. So the page stays on an adapter that goes off.
    function pickAdapter(): void {
        let current = null;
        let powered = null;
        let chosen = null;
        for (let i = 0; i < root.serviceHost.adapterCount; ++i) {
            const adapter = root.serviceHost.adapterAt(i);
            if (adapter?.dbusPath === root.adapterPath)
                current = adapter;
            if (adapter && adapter.dbusPath === root.chosenPath)
                chosen = adapter;
            if (adapter?.powered && !powered)
                powered = adapter;
        }
        if (chosen) {
            root.adapterPath = root.chosenPath;
            return;
        }
        if (current && (current.powered || !powered))
            return;
        root.adapterPath = (powered ?? root.serviceHost.adapterAt(0))?.dbusPath ?? "";
    }
    // Two devices can have one name. sort() does not keep the order of equal ones, so the path decides.
    function _deviceOrder(a: var, b: var): int {
        return NameOrder.compare(root.deviceName(a), root.deviceName(b)) || root._pathOrder(a, b);
    }
    function _pathOrder(a: var, b: var): int {
        return a.dbusPath < b.dbusPath ? -1 : a.dbusPath > b.dbusPath ? 1 : 0;
    }
    function deviceName(device): string {
        return device ? device.alias || device.name || device.address : "";
    }
    function scan(): void {
        if (!root.ready || !root.adapter || !root.powered || root.discoveryAdapter || root.busy)
            return;
        root.errorText = "";
        root.discoveryAdapter = root.adapter;
        root.restoreHidden = !root.adapter.discoverable;
        if (root.restoreHidden)
            root.adapter.setDiscoverable(true);
        root.adapter.startDiscovery();
        scanDeadline.restart();
    }
    function stopScan(): void {
        scanDeadline.stop();
        if (root.discoveryAdapter && root.discoveryAdapter.powered) {
            root.discoveryAdapter.stopDiscovery();
            if (root.restoreHidden)
                root.discoveryAdapter.setDiscoverable(false);
        }
        root.restoreHidden = false;
        root.discoveryAdapter = null;
    }
    function cancel(): bool {
        const hadTask = root.flow !== "";
        const device = root.selectedDevice;
        const operation = root.pendingOperation;
        root.pendingOperation = "";
        root.flow = "";
        if (root.requestId && root.agent)
            root.agent.rejectRequest(root.requestId);
        root.requestId = 0;
        root.requestKind = "";
        root.pairingCode = "";
        pin.forget();
        taskDeadline.stop();
        if (device && operation === "Pair")
            device.cancelPairing();
        else if (device && operation === "Connect")
            device.disconnectDevice();
        root.selectedDevice = null;
        root.errorText = "";
        return hadTask;
    }
    // The service ends the task, and not the user.
    function drop(): void {
        if (pin.activeFocus && (root.flow === "pin" || root.flow === "passkey"))
            devices.holdFocus(null);
        root.cancel();
    }
    function choose(device): void {
        // A hidden row can have the focus while Bluetooth is off.
        if (!root.powered || root.busy || !device)
            return;
        root.cancel();
        root.notice = "";
        root.selectedDevice = device;
        // The task stays on its adapter when another one comes back.
        root.chosenPath = root.adapterPath;
        if (device.paired)
            root.flow = "details";
        else
            root.beginPair();
    }
    function beginPair(): void {
        if (!root.selectedDevice || !root.powered)
            return;
        if (!root.agent || !root.agent.available) {
            root.flow = "error";
            root.errorText = qsTr("The pairing service is not ready.");
            return;
        }
        root.errorText = "";
        root.flow = "connecting";
        root.pendingOperation = "Pair";
        taskDeadline.restart();
        root.selectedDevice.pair();
    }
    function connectSelected(): void {
        if (!root.selectedDevice || root.busy)
            return;
        root.errorText = "";
        root.pendingOperation = root.selectedDevice.connected ? "Disconnect" : "Connect";
        root.flow = "connecting";
        taskDeadline.restart();
        if (root.pendingOperation === "Disconnect")
            root.selectedDevice.disconnectDevice();
        else
            root.selectedDevice.connectDevice();
    }
    function prompt(path, id, kind, code): void {
        // Only a device the user chose may ask this panel for credentials.
        if (!root.selectedDevice || root.selectedDevice.dbusPath !== path || (root.pendingOperation !== "Pair" && root.pendingOperation !== "Connect")) {
            if (id && root.agent)
                root.agent.rejectRequest(id);
            return;
        }
        if (root.requestId && root.requestId !== id)
            root.agent.rejectRequest(root.requestId);
        root.requestId = id;
        root.requestKind = kind;
        root.pairingCode = code;
        root.flow = kind;
        pin.forget();
        // Only in the empty field: Qt sends the text to the accessibility bus when the limit changes.
        pin.maximumLength = kind === "passkey" ? 6 : 16;
        if (kind === "pin" || kind === "passkey")
            pin.forceActiveFocus();
    }
    function respond(accept): void {
        const id = root.requestId;
        if (!id || !root.agent)
            return;
        root.requestId = 0;
        if (!accept) {
            root.agent.rejectRequest(id);
            root.cancel();
            return;
        }
        root.flow = "connecting";
        if (root.requestKind === "pin")
            root.agent.respondPinCode(id, pin.text);
        else if (root.requestKind === "passkey")
            root.agent.respondPasskey(id, Number(pin.text));
        else
            root.agent.respondConfirmation(id, true);
        pin.forget();
    }
    function finish(message): void {
        root.pendingOperation = "";
        root.cancel();
        // The row shows the new state. A screen reader hears it.
        root.Accessible.announce(message, Accessible.Polite);
    }
    onAdapterChanged: {
        if (root.ready) {
            root.drop();
            deviceSearch.clear();
            root.stopScan();
            root.scan();
        }
    }
    onPoweredChanged: {
        if (!root.ready)
            return;
        if (root.powered)
            root.scan();
        else {
            root.drop();
            deviceSearch.clear();
            root.stopScan();
        }
    }
    onSelectedDeviceChanged: if (!root.selectedDevice && root.busy)
        root.drop()
    onServiceHostChanged: root.pickAdapter()
    onPoweredCountChanged: {
        const isMore = root.poweredCount > root.lastPoweredCount;
        root.lastPoweredCount = root.poweredCount;
        if (isMore)
            root.pickAdapter();
    }
    Component.onCompleted: {
        root.pickAdapter();
        root.ready = true;
        root.scan();
    }
    Component.onDestruction: {
        root.cancel();
        root.stopScan();
    }
    Timer {
        id: scanDeadline
        interval: 60000
        onTriggered: root.stopScan()
    }
    Timer {
        id: taskDeadline
        interval: 120000
        onTriggered: {
            const name = root.deviceName(root.selectedDevice);
            root.drop();
            root.errorText = qsTr("%1 did not answer. Put it in pairing mode.").arg(name);
        }
    }
    Connections {
        target: root.serviceHost
        function onAdapterCountChanged(): void {
            root.pickAdapter();
        }
    }
    Connections {
        target: root.adapter
        function onOperationFinished(operation: string, errorName: string): void {
            if (operation === "RemoveDevice") {
                if (!errorName)
                    root.finish(qsTr("Device forgotten."));
                else {
                    root.pendingOperation = "";
                    root.flow = "details";
                }
            }
            if (errorName && !errorName.endsWith("InProgress")) {
                root.errorText = qsTr("The Bluetooth adapter refused the request.");
                if (operation === "StartDiscovery")
                    root.stopScan();
            }
        }
    }
    Connections {
        target: root.selectedDevice
        function onOperationFinished(operation: string, errorName: string): void {
            if (operation !== root.pendingOperation)
                return;
            taskDeadline.stop();
            root.pendingOperation = "";
            if (errorName) {
                if (root.requestId && root.agent)
                    root.agent.rejectRequest(root.requestId);
                root.requestId = 0;
                pin.forget();
                root.flow = "error";
                root.errorText = errorName.includes("Authentication") ? qsTr("The code is not correct.") : qsTr("%1 did not connect.").arg(root.deviceName(root.selectedDevice));
            } else if (operation === "Pair" && root.selectedDevice) {
                root.selectedDevice.setTrusted(true);
                if (root.selectedDevice.connected)
                    root.finish(qsTr("Device paired and connected."));
                else
                    root.connectSelected();
            } else {
                root.finish(operation === "Disconnect" ? qsTr("Device disconnected.") : qsTr("Device connected."));
            }
        }
    }
    Connections {
        target: root.agent
        function onConfirmationRequested(path: string, code: int, id: double): void {
            root.prompt(path, id, "confirm", String(code).padStart(6, "0"));
        }
        function onPinCodeRequested(path: string, id: double): void {
            root.prompt(path, id, "pin", "");
        }
        function onPasskeyRequested(path: string, id: double): void {
            root.prompt(path, id, "passkey", "");
        }
        function onAuthorizationRequested(path: string, id: double): void {
            root.prompt(path, id, "authorize", "");
        }
        function onServiceAuthorizationRequested(path: string, uuid: string, id: double): void {
            root.prompt(path, id, "authorize", uuid);
        }
        function onPinCodeDisplayed(path: string, code: string): void {
            root.prompt(path, 0, "display", code);
        }
        function onPasskeyDisplayed(path: string, code: int, entered: int): void {
            root.prompt(path, 0, "display", String(code).padStart(6, "0"));
            root.enteredDigits = entered;
        }
        function onRequestCancelled(): void {
            if (root.flow === "display") {
                root.flow = "connecting";
                root.pairingCode = "";
            } else if (root.requestId) {
                root.requestId = 0;
                root.drop();
                root.notice = qsTr("The device stopped the pairing.");
            }
        }
        function onReleased(): void {
            root.drop();
            root.errorText = qsTr("The pairing service stopped.");
        }
    }
    headerAction: Component {
        Row {
            spacing: Design.Metrics.space8
            Design.Spinner {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.discoveryAdapter !== null
            }
            Design.IconButton {
                objectName: "bluetoothSearchAgain"
                anchors.verticalCenter: parent.verticalCenter
                visible: root.powered && root.discoveryAdapter === null
                enabled: !root.busy
                iconName: "sync"
                text: qsTr("Search again")
                onClicked: root.scan()
            }
            DetailSwitch {
                objectName: "bluetoothSwitch"
                on: root.powered
                enabled: root.adapter !== null
                note: root.adapter?.alias ? qsTr("Other devices see this computer as %1.").arg(root.adapter.alias) : ""
                Accessible.name: root.hasAdapters ? qsTr("Bluetooth adapter %1").arg(root.adapter?.alias ?? "") : qsTr("Bluetooth")
                onClicked: {
                    root.chosenPath = root.adapterPath;
                    root.adapterRequested(root.adapterPath, !root.powered);
                    root.adapter.setPowered(!root.powered);
                }
            }
        }
    }

    PanelMessage {
        objectName: "bluetoothUnavailable"
        text: root.adapter ? "" : qsTr("This computer has no Bluetooth.")
    }
    Style.ComboBox {
        objectName: "bluetoothAdapter"
        font.pixelSize: Design.Metrics.textBody
        visible: root.hasAdapters
        width: parent.width
        model: root._adapters.map(adapter => adapter.alias)
        currentIndex: root.adapterIndex
        // A new model sets the index to 0.
        onModelChanged: currentIndex = Qt.binding(() => root.adapterIndex)
        Accessible.name: qsTr("Bluetooth adapter")
        onActivated: index => {
            root.chosenPath = root._adapters[index].dbusPath;
            root.adapterPath = root.chosenPath;
        }
    }
    // A problem of one device is in its row.
    PanelMessage {
        objectName: "bluetoothError"
        kind: "error"
        text: root.selectedDevice ? "" : root.errorText
    }
    PanelMessage {
        objectName: "bluetoothNotice"
        text: root.notice
    }
    Design.SearchField {
        id: deviceSearch
        objectName: "bluetoothSearch"
        visible: root.powered && root.deviceList.length > 0
        width: parent.width
        placeholderText: qsTr("Search devices")
        Accessible.name: placeholderText
    }
    Design.EmptyState {
        objectName: "bluetoothNoSearchMatch"
        visible: root.powered && root.searchEmpty
        width: parent.width
        iconName: "search"
        text: qsTr("No matching devices.")
        Design.PushButton {
            text: qsTr("Clear search")
            onClicked: deviceSearch.clear()
        }
    }
    // Paired devices first, then the ones that the search finds.
    Column {
        visible: root.powered
        width: parent.width
        KeyedRepeater {
            id: devices
            entries: root.filteredPairedDevices.concat(root.filteredNearbyDevices)
            keyOf: device => device.dbusPath
            delegate: PanelRow {
                id: device
                required property string key
                readonly property var modelData: devices.entryOf(key)
                readonly property bool chosen: modelData !== null && modelData === root.selectedDevice
                objectName: "bluetoothDevice-" + (modelData?.dbusPath ?? "")
                icon: DesignIcons.named(modelData?.icon, "bluetooth")
                text: root.deviceName(modelData)
                value: (modelData?.batteryPercentage ?? -1) >= 0 ? qsTr("%1%").arg(modelData.batteryPercentage) : ""
                description: modelData?.connected ? qsTr("Connected") : modelData?.paired ? qsTr("Paired") : qsTr("Not paired")
                selected: modelData?.connected ?? false
                busy: chosen && root.busy
                enabled: chosen || !root.busy
                onClicked: {
                    if (chosen)
                        root.cancel();
                    else
                        root.choose(modelData);
                }
                PanelExtra {
                    id: slot
                    shown: device.chosen
                }
                onChosenChanged: place()
                Component.onCompleted: place()
                Component.onDestruction: task.leave(slot, null)
                function place(): void {
                    if (chosen)
                        task.place(slot);
                    else
                        task.leave(slot, device.control);
                }
            }
        }
    }
    PanelDim {
        objectName: "bluetoothNone"
        visible: root.powered && root.deviceList.length === 0 && root.discoveryAdapter === null
        icon: "bluetooth"
        text: qsTr("No devices found")
    }
    PanelDim {
        objectName: "bluetoothOff"
        visible: root.adapter !== null && !root.powered
        icon: "bluetooth"
        // Another adapter can be on.
        text: root.hasAdapters ? qsTr("Bluetooth adapter %1 is off").arg(root.adapter?.alias ?? "") : qsTr("Bluetooth is off")
    }

    // What the chosen device needs now: its actions, or its code. The row of
    // that device shows it.
    PanelForm {
        id: task
        Column {
            width: parent.width
            spacing: Design.Metrics.space8
            Design.InputField {
                id: pin
                objectName: "bluetoothPin"
                // Undo would bring the code back after clear() of Qt. Only a new text ends the history. clear() must
                // come first, because Qt sends the text that a new one replaces to the accessibility bus, in plain text.
                function forget(): void {
                    clear();
                    text = " ";
                    text = "";
                }
                visible: root.flow === "pin" || root.flow === "passkey"
                width: parent.width
                maximumLength: 16
                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                placeholderText: qsTr("Code of the device")
                Accessible.name: qsTr("Device PIN")
                // A hidden field keeps the focus, and must not answer a question that shows only buttons.
                onAccepted: if (visible && pairButton.enabled)
                    root.respond(true)
            }
            PanelProblem {
                objectName: "bluetoothProblem"
                text: root.flow === "error" ? root.errorText : root.flow === "authorize" ? qsTr("The device asks to pair.") : root.flow === "forget" ? qsTr("You must pair the device again to use it.") : root.flow === "details" ? root.errorText : ""
            }
            // The code and its answers are on one line.
            Flow {
                width: parent.width
                spacing: Design.Metrics.space8
                Row {
                    objectName: "bluetoothCode"
                    visible: root.flow === "confirm" || root.flow === "display"
                    height: Design.Metrics.controlHeight
                    spacing: Design.Metrics.space4
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Pairing code %1").arg(root.pairingCode.split("").join(" "))
                    Repeater {
                        model: root.pairingCode.split("")
                        delegate: Design.Keycap {
                            required property string modelData
                            required property int index
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData
                            // The device tells how many digits it has.
                            opacity: root.flow === "display" && index < root.enteredDigits ? Design.Theme.disabled : 1
                        }
                    }
                }
                Design.PushButton {
                    id: pairButton
                    objectName: "bluetoothConfirm"
                    visible: root.flow !== "connecting" && root.flow !== "display"
                    text: root.flow === "forget" ? qsTr("Forget") : root.flow === "details" ? (root.selectedDevice?.connected ? qsTr("Disconnect") : qsTr("Connect")) : root.flow === "error" ? qsTr("Try again") : qsTr("Pair")
                    highlighted: root.flow !== "details" && root.flow !== "error"
                    enabled: root.pendingOperation !== "RemoveDevice" && (root.flow === "passkey" ? /^[0-9]{1,6}$/.test(pin.text) : root.flow !== "pin" || pin.length > 0)
                    Accessible.description: root.flow === "confirm" ? qsTr("Is this the code on the device?") : ""
                    onClicked: {
                        if (root.flow === "forget") {
                            root.pendingOperation = "RemoveDevice";
                            root.adapter.removeDevice(root.selectedDevice.dbusPath);
                        } else if (root.flow === "details")
                            root.connectSelected();
                        else if (root.flow === "error") {
                            if (root.selectedDevice.paired)
                                root.connectSelected();
                            else
                                root.beginPair();
                        } else
                            root.respond(true);
                    }
                }
                Design.PushButton {
                    objectName: "bluetoothForget"
                    visible: root.flow === "details"
                    text: qsTr("Forget")
                    onClicked: root.flow = "forget"
                }
                Design.PushButton {
                    objectName: "bluetoothCancel"
                    visible: root.flow !== "details"
                    text: root.flow === "confirm" ? qsTr("No") : qsTr("Cancel")
                    onClicked: {
                        if (root.flow === "confirm")
                            root.respond(false);
                        else
                            root.cancel();
                    }
                }
            }
            PanelProblem {
                objectName: "bluetoothHelp"
                text: root.flow === "display" ? qsTr("Type the code on the device. Then press Enter.") : ""
            }
        }
    }
}
