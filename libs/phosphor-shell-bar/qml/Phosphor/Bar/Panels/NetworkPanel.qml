// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Service.Network
import Phosphor.Widgets

QuickDetailFrame {
    id: root
    title: qsTr("Wi-Fi")
    property var serviceHost: host
    property var pointModel: accessPoints
    property var profileModel: profiles
    property var wifiDevice: {
        for (let i = 0; i < root.serviceHost.deviceCount; ++i) {
            const device = root.serviceHost.deviceAt(i);
            if (device && device.deviceType === NetworkDevice.Wifi && device.managed)
                return device;
        }
        return null;
    }
    readonly property bool radioAvailable: serviceHost.available && serviceHost.networkingEnabled && serviceHost.wirelessHardwareEnabled && wifiDevice !== null
    readonly property bool powered: radioAvailable && serviceHost.wirelessEnabled
    readonly property var activeAp: {
        const path = root.wifiDevice ? root.wifiDevice.activeAccessPointPath : "";
        for (let i = 0; i < root.pointModel.count; ++i) {
            const ap = root.pointModel.accessPointAt(i);
            if (ap && ap.dbusPath === path)
                return ap;
        }
        return null;
    }
    readonly property bool connected: powered && wifiDevice.state === NetworkDevice.Activated && activeAp !== null
    readonly property bool portal: serviceHost.connectivity === NetworkHost.Portal
    readonly property bool limited: serviceHost.connectivity === NetworkHost.Limited || serviceHost.connectivity === NetworkHost.NoConnectivity
    readonly property var availablePoints: {
        const networks = new Map();
        for (let i = 0; i < root.pointModel.count; ++i) {
            const ap = root.pointModel.accessPointAt(i);
            if (!ap || (root.connected && root.activeAp && ap.ssid === root.activeAp.ssid && ap.secured === root.activeAp.secured))
                continue;
            const key = ap.ssid + "\u0000" + ap.security;
            const previous = networks.get(key);
            if (!previous || ap.strength > previous.strength)
                networks.set(key, ap);
        }
        return Array.from(networks.values()).sort((a, b) => b.strength - a.strength || NameOrder.compare(a.ssid, b.ssid) || (a.dbusPath < b.dbusPath ? -1 : 1));
    }
    // The network that the user chose, as plain values. Its access points come
    // and go with each scan.
    property var pendingNetwork: null
    property bool hiddenOpen: false
    property string pendingHiddenSsid: ""
    readonly property string searchQuery: networkSearch.text
    property bool connecting: false
    property bool requestOutstanding: false
    property bool scanning: false
    property double scanStartedAt: -1
    property bool detailsOpen: false
    property bool showPassword: false
    property bool autoConnect: true
    property string errorText: ""
    // Opens the page where the user signs in to the network. The default can
    // hold the thread of the interface while the desktop portal starts, so a
    // shell gives its own function.
    property var openLocation: location => Qt.openUrlExternally(location)
    readonly property string _normalizedQuery: searchQuery.trim().toLowerCase()
    readonly property var filteredPoints: {
        if (root._normalizedQuery === "")
            return root.availablePoints;
        // The network that joins stays, because its row has the form.
        return root.availablePoints.filter(ap => root.sameNetwork(ap, root.pendingNetwork) || String(ap.ssid || "").toLowerCase().includes(root._normalizedQuery));
    }
    readonly property string _pendingName: pendingNetwork?.ssid || pendingHiddenSsid || qsTr("The network")
    readonly property bool _joining: pendingNetwork !== null || hiddenOpen
    readonly property bool editing: pendingNetwork !== null && !connecting
    readonly property bool editingHidden: hiddenOpen && !connecting
    cancelTask: root.cancel
    NetworkHost {
        id: host
    }
    AccessPointModel {
        id: accessPoints
        device: root.serviceHost === host ? root.wifiDevice : null
    }
    NetworkConnectionModel {
        id: profiles
    }

    // A network can have more than one access point. The list shows the
    // strongest one, and that one changes.
    function sameNetwork(a, b): bool {
        return !!a && !!b && a.ssid === b.ssid && a.security === b.security;
    }
    function isActive(network): bool {
        return !!network && !!root.activeAp && network.ssid === root.activeAp.ssid && network.secured === root.activeAp.secured;
    }
    function savedProfile(ap): var {
        if (!ap)
            return null;
        for (let i = 0; i < root.profileModel.count; ++i) {
            const profile = root.profileModel.connectionAt(i);
            if (profile && profile.connectionType === "802-11-wireless" && profile.ssid === ap.ssid && (profile.security !== "") === ap.secured)
                return profile;
        }
        return null;
    }
    function savedProfileBySsid(ssid: string): var {
        if (!ssid)
            return null;
        for (let i = 0; i < root.profileModel.count; ++i) {
            const profile = root.profileModel.connectionAt(i);
            if (profile && profile.connectionType === "802-11-wireless" && profile.ssid === ssid)
                return profile;
        }
        return null;
    }
    function scan(): void {
        if (!root.wifiDevice || !root.powered || root.connecting)
            return;
        root.scanning = true;
        root.scanStartedAt = root.wifiDevice.lastScan;
        root.errorText = "";
        scanDeadline.restart();
        root.serviceHost.scanWifi();
    }
    function isValidWpaPassphrase(value: string): bool {
        return /^[\x20-\x7e]{8,63}$/.test(value) || /^[0-9a-fA-F]{64}$/.test(value);
    }
    function openHidden(): void {
        // A hidden row can have the focus while Wi-Fi is off.
        if (!root.powered || root.connecting || root.requestOutstanding)
            return;
        root.cancel();
        root.errorText = "";
        root.hiddenOpen = true;
        root.autoConnect = true;
        root.showPassword = false;
        hiddenSsid.clear();
        hiddenPassword.forget();
        hiddenSsid.forceActiveFocus();
    }
    function connectHidden(): void {
        if (!root.hiddenOpen || !root.wifiDevice || root.requestOutstanding)
            return;
        const ssid = hiddenSsid.text.trim();
        if (!ssid)
            return;
        root.pendingHiddenSsid = ssid;
        root.connecting = true;
        root.requestOutstanding = true;
        root.errorText = "";
        connectionDeadline.restart();
        root.serviceHost.connectToHiddenNetwork(root.wifiDevice, ssid, hiddenPassword.text, root.autoConnect, root.savedProfileBySsid(ssid));
        hiddenPassword.forget();
        root.showPassword = false;
    }
    function cancel(): bool {
        if (!root.pendingNetwork && !root.hiddenOpen && !root.connecting)
            return false;
        const inHiddenForm = root.hiddenOpen && otherNetwork.activeFocus;
        if (root.connecting && root.wifiDevice)
            root.serviceHost.disconnectDevice(root.wifiDevice);
        connectionDeadline.stop();
        root.connecting = false;
        root.pendingNetwork = null;
        root.hiddenOpen = false;
        root.pendingHiddenSsid = "";
        root.showPassword = false;
        if (inHiddenForm)
            otherNetwork.control.forceActiveFocus(Qt.TabFocusReason);
        password.forget();
        hiddenSsid.clear();
        hiddenPassword.forget();
        root.errorText = "";
        return true;
    }
    function choose(ap): void {
        if (!root.powered || root.connecting || root.requestOutstanding || !ap)
            return;
        if (ap.ssid === "") {
            root.openHidden();
            return;
        }
        root.hiddenOpen = false;
        root.pendingHiddenSsid = "";
        hiddenSsid.clear();
        hiddenPassword.forget();
        root.errorText = "";
        root.pendingNetwork = {
            ssid: ap.ssid,
            security: ap.security,
            secured: ap.secured
        };
        root.showPassword = false;
        password.forget();
        const profile = root.savedProfile(ap);
        root.autoConnect = profile ? profile.autoConnect : true;
        if (profile || !ap.secured) {
            root.connectNetwork(profile);
        } else if (ap.security === "WEP" || ap.security === "802.1X") {
            root.pendingNetwork = null;
            root.errorText = qsTr("%1 needs a setup that this page does not have. Use your network manager.").arg(ap.ssid);
        } else {
            password.forceActiveFocus();
        }
    }
    function connectNetwork(profile): void {
        const ap = root.availablePoints.find(point => root.sameNetwork(point, root.pendingNetwork));
        if (!ap || !root.wifiDevice || root.requestOutstanding)
            return;
        root.connecting = true;
        root.requestOutstanding = true;
        root.errorText = "";
        connectionDeadline.restart();
        if (profile)
            root.serviceHost.activateConnection(profile, root.wifiDevice);
        else
            root.serviceHost.connectToAccessPoint(root.wifiDevice, ap, password.text, root.autoConnect, root.savedProfile(ap));
        password.forget();
        root.showPassword = false;
    }
    function updateConnection(): void {
        if (!root.connecting || !root.wifiDevice)
            return;
        // The service can choose an access point with a newer security.
        const matchedVisible = root.isActive(root.pendingNetwork);
        const matchedHidden = root.hiddenOpen && root.pendingHiddenSsid !== "" && root.activeAp && root.activeAp.ssid === root.pendingHiddenSsid;
        // The state itself: `connected` can follow it after this call.
        if (root.wifiDevice.state === NetworkDevice.Activated && (matchedVisible || matchedHidden)) {
            connectionDeadline.stop();
            root.connecting = false;
            root.pendingNetwork = null;
            root.hiddenOpen = false;
            root.pendingHiddenSsid = "";
            // The row of the network has a check now. A screen reader hears it.
            root.Accessible.announce(qsTr("Connected to %1.").arg(root.activeAp.ssid), Accessible.Polite);
        } else if (root.wifiDevice.state === NetworkDevice.Failed) {
            connectionDeadline.stop();
            const passwordError = root.wifiDevice.state === NetworkDevice.NeedAuth || root.wifiDevice.stateReason === 7;
            root.connecting = false;
            root.serviceHost.disconnectDevice(root.wifiDevice);
            root.errorText = passwordError ? qsTr("The password is not correct.") : qsTr("%1 did not answer.").arg(root._pendingName);
            if (root.hiddenOpen)
                hiddenPassword.forceActiveFocus();
            else
                password.forceActiveFocus();
        }
    }
    function networkMeta(ap): string {
        if (!ap)
            return "";
        const band = ap.frequency >= 5925 ? qsTr("6 GHz") : ap.frequency >= 4900 ? qsTr("5 GHz") : qsTr("2.4 GHz");
        const signal = ap.strength >= 60 ? qsTr("Strong signal") : ap.strength >= 30 ? qsTr("Fair signal") : qsTr("Weak signal");
        return qsTr("%1, %2, %3").arg(band).arg(signal).arg(ap.secured ? ap.security : qsTr("Open network"));
    }
    function _signal(ap): real {
        return 0.3 + 0.7 * Math.max(0, Math.min(100, ap?.strength ?? 0)) / 100;
    }
    onPoweredChanged: {
        if (root.powered)
            root.scan();
        else {
            networks.holdFocus(root.pendingNetwork);
            root.cancel();
            networkSearch.clear();
            scanDeadline.stop();
            root.scanning = false;
        }
    }
    onWifiDeviceChanged: {
        if (root.pendingNetwork)
            networks.holdFocus(root.pendingNetwork);
        root.cancel();
        networkSearch.clear();
        if (root.powered)
            root.scan();
    }
    // The network has no row: its last access point went away, or the computer
    // joined it in a different way.
    onAvailablePointsChanged: {
        if (!root.pendingNetwork || root.connecting && root.isActive(root.pendingNetwork) || root.availablePoints.some(point => root.sameNetwork(point, root.pendingNetwork)))
            return;
        networks.holdFocus(root.pendingNetwork);
        root.cancel();
    }
    Component.onDestruction: root.cancel()
    onActiveApChanged: root.updateConnection()
    Component.onCompleted: if (root.powered)
        root.scan()
    Connections {
        target: root.wifiDevice
        function onStateChanged(): void {
            root.updateConnection();
        }
        function onDetailsChanged(): void {
            if (root.scanning && root.wifiDevice.lastScan !== root.scanStartedAt) {
                root.scanning = false;
                scanDeadline.stop();
            }
        }
    }
    Connections {
        target: root.serviceHost
        function onOperationFinished(operation: string, path: string, errorName: string): void {
            if (operation === "connectToAccessPoint" || operation === "connectToHiddenNetwork" || operation === "activateConnection") {
                root.requestOutstanding = false;
                if (errorName && root.connecting) {
                    root.connecting = false;
                    connectionDeadline.stop();
                    root.errorText = errorName === "InvalidSsid" ? qsTr("Enter a valid network name.") : errorName === "InvalidPassphrase" ? qsTr("Password must be 8 to 63 characters.") : errorName.includes("NotAuthorized") || errorName.includes("PermissionDenied") ? qsTr("You do not have permission to join networks.") : qsTr("%1 did not answer.").arg(root._pendingName);
                    if (root.hiddenOpen) {
                        if (errorName === "InvalidSsid")
                            hiddenSsid.forceActiveFocus();
                        else
                            hiddenPassword.forceActiveFocus();
                    } else {
                        password.forceActiveFocus();
                    }
                }
            } else if (operation === "RequestScan" && errorName) {
                root.scanning = false;
                scanDeadline.stop();
                root.errorText = qsTr("The search for networks did not start.");
            } else if (errorName) {
                root.errorText = qsTr("The network service refused the request.");
            }
        }
    }
    Timer {
        id: scanDeadline
        interval: 10000
        onTriggered: root.scanning = false
    }
    Timer {
        id: connectionDeadline
        interval: 60000
        onTriggered: {
            root.connecting = false;
            root.serviceHost.disconnectDevice(root.wifiDevice);
            root.errorText = qsTr("%1 did not answer.").arg(root._pendingName);
        }
    }
    headerAction: Component {
        Row {
            spacing: Design.Metrics.space8
            Design.Spinner {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.scanning
            }
            Design.IconButton {
                objectName: "wifiSearchAgain"
                anchors.verticalCenter: parent.verticalCenter
                visible: root.powered && !root.scanning
                enabled: !root.connecting
                iconName: "sync"
                text: qsTr("Search again")
                onClicked: root.scan()
            }
            DetailSwitch {
                objectName: "wifiSwitch"
                on: root.serviceHost.wirelessEnabled && root.radioAvailable
                enabled: root.radioAvailable
                Accessible.name: qsTr("Wi-Fi")
                onClicked: root.serviceHost.wirelessEnabled = !root.serviceHost.wirelessEnabled
            }
        }
    }

    // Why the computer has no Wi-Fi now, and the action that looks again.
    PanelMessage {
        objectName: "wifiUnavailable"
        kind: "warning"
        text: root.radioAvailable ? "" : !root.serviceHost.available ? qsTr("The network service does not run.") : !root.serviceHost.wirelessHardwareEnabled ? qsTr("A switch on the computer turns Wi-Fi off.") : !root.serviceHost.networkingEnabled ? qsTr("Networking is off.") : qsTr("This computer has no Wi-Fi.")
        Design.PushButton {
            visible: !root.serviceHost.available
            text: qsTr("Try again")
            onClicked: root.serviceHost.refresh()
        }
    }
    // A problem of one network is in its row.
    PanelMessage {
        objectName: "wifiError"
        kind: "error"
        text: root._joining ? "" : root.errorText
    }
    Design.SearchField {
        id: networkSearch
        objectName: "wifiSearch"
        visible: root.powered && root.availablePoints.length > 0
        width: parent.width
        placeholderText: qsTr("Search networks")
        Accessible.name: placeholderText
    }
    Design.EmptyState {
        objectName: "wifiNoSearchMatch"
        visible: root.powered && root.availablePoints.length > 0 && root.filteredPoints.length === 0
        width: parent.width
        iconName: "search"
        text: qsTr("No matching networks.")
        Design.PushButton {
            text: qsTr("Clear search")
            onClicked: networkSearch.clear()
        }
    }
    Column {
        visible: root.powered
        width: parent.width
        PanelRow {
            id: connectedRow
            objectName: "wifiConnected"
            visible: root.connected
            icon: "wifi"
            iconOpacity: root._signal(root.activeAp)
            text: root.activeAp ? root.activeAp.ssid : ""
            value: root.portal ? qsTr("Sign in") : root.limited ? qsTr("No internet") : ""
            description: qsTr("Connected, %1").arg(root.networkMeta(root.activeAp))
            selected: true
            onClicked: root.detailsOpen = !root.detailsOpen
            PanelExtra {
                shown: root.portal || root.detailsOpen
                PanelProblem {
                    objectName: "wifiSignIn"
                    text: root.portal ? qsTr("This network has a page where you sign in.") : ""
                    action: qsTr("Sign in")
                    onActivated: {
                        const uri = root.serviceHost.connectivityCheckUri;
                        if (/^https?:\/\//i.test(uri))
                            root.openLocation(uri);
                        else
                            root.errorText = qsTr("Open a web page in your browser to sign in to this network.");
                    }
                }
                Column {
                    visible: root.detailsOpen
                    width: parent.width
                    spacing: Design.Metrics.space4
                    PanelFact {
                        visible: value !== ""
                        label: qsTr("Address")
                        value: root.wifiDevice?.ipAddress ?? ""
                    }
                    PanelFact {
                        visible: (root.wifiDevice?.bitrate ?? 0) > 0
                        label: qsTr("Speed")
                        value: qsTr("%1 Mbit/s").arg(Math.round((root.wifiDevice?.bitrate ?? 0) / 1000))
                    }
                    PanelFact {
                        label: qsTr("Security")
                        value: root.activeAp?.secured ? root.activeAp.security : qsTr("None")
                    }
                    PanelFact {
                        label: qsTr("Connect automatically")
                        value: root.savedProfile(root.activeAp)?.autoConnect ? qsTr("On") : qsTr("Off")
                    }
                }
                Design.PushButton {
                    objectName: "wifiDisconnect"
                    visible: root.detailsOpen
                    text: qsTr("Disconnect")
                    onClicked: root.serviceHost.disconnectDevice(root.wifiDevice)
                }
            }
        }
        KeyedRepeater {
            id: networks
            entries: root.filteredPoints
            // The access point of a network changes.
            keyOf: ap => JSON.stringify([ap.ssid, ap.security])
            // A network that the computer joined has its row at the top.
            successorOf: ap => root.connected && root.isActive(ap) ? connectedRow : null
            fallback: otherNetwork
            delegate: PanelRow {
                id: network
                required property string key
                readonly property var modelData: networks.entryOf(key)
                readonly property bool pending: root.sameNetwork(root.pendingNetwork, modelData)
                objectName: "wifiNetwork-" + (modelData?.ssid ?? "")
                icon: "wifi"
                iconOpacity: root._signal(modelData)
                text: modelData?.ssid || qsTr("Hidden network")
                description: root.networkMeta(modelData) + (root.savedProfile(modelData) ? ", " + qsTr("Saved") : "")
                secure: modelData?.secured ?? false
                busy: pending && root.connecting
                // The row of a network that joined goes away next, and keeps the focus until then.
                enabled: pending || root.isActive(modelData) || !root.connecting && !root.requestOutstanding
                onClicked: {
                    if (pending)
                        root.cancel();
                    else
                        root.choose(modelData);
                }
                PanelExtra {
                    id: slot
                    shown: network.pending
                }
                onPendingChanged: place()
                Component.onCompleted: place()
                Component.onDestruction: passwordForm.leave(slot, null)
                function place(): void {
                    if (pending)
                        passwordForm.place(slot);
                    else
                        passwordForm.leave(slot, network.control);
                }
            }
        }
        // A network that does not show its name.
        PanelRow {
            id: otherNetwork
            objectName: "wifiOtherNetwork"
            icon: "plus"
            text: qsTr("Other network")
            busy: root.hiddenOpen && root.connecting
            enabled: root.hiddenOpen || !root.connecting && !root.requestOutstanding
            onClicked: {
                if (root.hiddenOpen)
                    root.cancel();
                else
                    root.openHidden();
            }
            PanelExtra {
                objectName: "wifiHiddenCard"
                shown: root.hiddenOpen
                Design.InputField {
                    id: hiddenSsid
                    objectName: "wifiHiddenSsid"
                    visible: root.editingHidden
                    width: parent.width
                    maximumLength: 32
                    placeholderText: qsTr("Name")
                    Accessible.name: qsTr("Hidden network name")
                    onAccepted: hiddenPassword.forceActiveFocus()
                }
                Secret {
                    id: hiddenPassword
                    objectName: "wifiHiddenPassword"
                    visible: root.editingHidden
                    placeholderText: qsTr("Password, if it has one")
                    Accessible.name: qsTr("Hidden network password")
                    onAccepted: if (hiddenConnectButton.enabled)
                        root.connectHidden()
                }
                PanelProblem {
                    text: root.hiddenOpen ? root.errorText : ""
                }
                JoinRow {
                    visible: root.editingHidden
                    Design.PushButton {
                        id: hiddenConnectButton
                        objectName: "wifiHiddenConnect"
                        text: qsTr("Join")
                        highlighted: true
                        enabled: root.editingHidden && !root.requestOutstanding && hiddenSsid.text.trim().length > 0 && (hiddenPassword.length === 0 || root.isValidWpaPassphrase(hiddenPassword.text))
                        onClicked: root.connectHidden()
                    }
                }
                Design.PushButton {
                    visible: root.hiddenOpen && root.connecting
                    text: qsTr("Cancel")
                    onClicked: root.cancel()
                }
            }
        }
    }
    PanelDim {
        objectName: "wifiNone"
        visible: root.powered && !root.connected && root.availablePoints.length === 0 && !root.scanning
        icon: "wifi"
        text: qsTr("No networks found")
    }
    PanelDim {
        objectName: "wifiOff"
        visible: !root.powered
        icon: "wifiOff"
        text: qsTr("Wi-Fi is off")
    }

    // A password with the button that shows it.
    component Secret: Design.InputField {
        id: secret
        width: parent.width
        rightPadding: eye.width + Design.Metrics.space6
        echoMode: root.showPassword ? TextInput.Normal : TextInput.Password
        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
        maximumLength: 64
        // Undo would bring the password back after clear() of Qt. Only a new text ends the history. clear() must come
        // first, because Qt sends the text that a new one replaces to the accessibility bus, in plain text.
        function forget(): void {
            clear();
            text = " ";
            text = "";
        }
        Design.IconButton {
            id: eye
            anchors.right: parent.right
            anchors.rightMargin: Design.Metrics.space6
            anchors.verticalCenter: parent.verticalCenter
            iconName: root.showPassword ? "eyeOff" : "eye"
            text: root.showPassword ? qsTr("Hide password") : qsTr("Show password")
            onClicked: root.showPassword = !root.showPassword
        }
    }
    component JoinRow: Item {
        default property alias action: action.data
        width: parent ? parent.width : 0
        implicitHeight: Math.max(auto.height, action.childrenRect.height)
        DetailSwitch {
            id: auto
            objectName: "wifiAutoConnect"
            anchors.verticalCenter: parent.verticalCenter
            on: root.autoConnect
            Accessible.name: qsTr("Connect automatically")
            onClicked: root.autoConnect = !root.autoConnect
        }
        DetailText {
            anchors.left: auto.right
            anchors.leftMargin: Design.Metrics.space8
            anchors.right: action.left
            anchors.rightMargin: Design.Metrics.space8
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Connect automatically")
            muted: true
            size: Design.Metrics.textLabel
            Accessible.ignored: true
        }
        Item {
            id: action
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width
            height: childrenRect.height
        }
    }
    // The password of the network in the list that the user chose. The row of
    // that network shows it.
    PanelForm {
        id: passwordForm
        Column {
            width: parent.width
            spacing: Design.Metrics.space8
            Secret {
                id: password
                objectName: "wifiPassword"
                visible: root.editing && (root.pendingNetwork?.secured ?? false)
                placeholderText: qsTr("Password")
                Accessible.name: qsTr("Network password")
                onAccepted: if (connectButton.enabled)
                    root.connectNetwork(null)
            }
            PanelProblem {
                objectName: "wifiProblem"
                text: root.pendingNetwork ? root.errorText : ""
                action: root.pendingNetwork && !root.pendingNetwork.secured ? qsTr("Try again") : ""
                onActivated: {
                    root.errorText = "";
                    root.connectNetwork(root.savedProfile(root.pendingNetwork));
                }
            }
            JoinRow {
                visible: password.visible
                Design.PushButton {
                    id: connectButton
                    objectName: "wifiConnect"
                    text: qsTr("Join")
                    highlighted: true
                    enabled: root.editing && !root.requestOutstanding && root.isValidWpaPassphrase(password.text)
                    onClicked: root.connectNetwork(null)
                }
            }
            Design.PushButton {
                objectName: "wifiCancel"
                visible: root.connecting && root.pendingNetwork !== null
                text: qsTr("Cancel")
                onClicked: root.cancel()
            }
        }
    }
}
