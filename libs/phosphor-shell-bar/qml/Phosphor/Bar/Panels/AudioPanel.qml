// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Service.PipeWire
import "DesignIcons.js" as DesignIcons
import "ListRows.js" as ListRows
import Phosphor.Widgets

QuickDetailFrame {
    id: root
    title: qsTr("Sound")
    property var serviceHost: PipeWireHost
    property var sinkModel: sinks
    property var sourceModel: sources
    property var streamModel: streams
    property var audioProbe: probe
    cancelTask: () => {
        root.audioProbe.stop();
        return false;
    }
    onVisibleChanged: {
        if (!visible)
            root.audioProbe.stop();
    }
    property string tab: "output"
    property int modelRevision: 0
    property string errorText: ""
    property string notice: ""
    property string requestedDevice: ""
    property string requestedKind: ""
    // A session can have devices and no default. Then the first one is in use,
    // as in the volume slider of the main page.
    readonly property var sink: serviceHost.defaultSink ?? root._sinks[0] ?? null
    readonly property var source: serviceHost.defaultSource ?? root._sources[0] ?? null
    readonly property var device: tab === "input" ? source : sink
    // In the order of the service.
    readonly property var _sinks: root.nodes(root.sinkModel)
    readonly property var _sources: root.nodes(root.sourceModel)
    readonly property var outputs: root._sinks.slice().sort(root._deviceOrder)
    readonly property var inputs: root._sources.slice().sort(root._deviceOrder)
    readonly property var applications: root._byApp(root.nodes(root.streamModel).filter(node => node.mediaClass === "Stream/Output/Audio" && node.applicationName !== "Phosphor audio test"))
    readonly property var deviceChoices: tab === "input" ? inputs : outputs
    PwSinkModel {
        id: sinks
        connection: root.serviceHost === PipeWireHost ? PipeWireHost.connection : null
    }
    PwSourceModel {
        id: sources
        connection: root.serviceHost === PipeWireHost ? PipeWireHost.connection : null
    }
    PwStreamModel {
        id: streams
        connection: root.serviceHost === PipeWireHost ? PipeWireHost.connection : null
    }
    PwAudioProbe {
        id: probe
    }
    function nodes(model): var {
        void root.modelRevision;
        const result = [];
        for (let i = 0; i < model.count; ++i) {
            const node = model.nodeAt(i);
            if (node)
                result.push(node);
        }
        return result;
    }
    // Two devices can have one name. sort() does not keep the order of equal ones, so the name of the node decides.
    function _deviceOrder(a: var, b: var): int {
        return NameOrder.compare(root.deviceName(a), root.deviceName(b)) || (a.name < b.name ? -1 : a.name > b.name ? 1 : 0);
    }
    // The streams of one app keep the order of the service. Their titles change with each track, and a row must not
    // move away from the pointer then.
    function _byApp(streams: var): var {
        return streams.map((node, place) => ({
                    node,
                    place
                })).sort((a, b) => NameOrder.compare(root.appName(a.node), root.appName(b.node)) || a.place - b.place).map(entry => entry.node);
    }
    function deviceName(node): string {
        return node ? node.description || node.nick || node.name : "";
    }
    function appName(node): string {
        return node ? node.applicationName || root.deviceName(node) : "";
    }
    function deviceMeta(node): string {
        if (!node)
            return "";
        const connection = node.name.startsWith("bluez") ? qsTr("Bluetooth") : node.name.includes("usb") ? qsTr("USB audio") : qsTr("Audio device");
        return connection + (node.channelCount ? " · " + (node.channelCount === 1 ? qsTr("Mono") : node.channelCount === 2 ? qsTr("Stereo") : qsTr("%1 channels").arg(node.channelCount)) : "");
    }
    function outputIcon(node): string {
        return node ? DesignIcons.named([node.iconName, node.name, root.deviceName(node)].join(" "), "volume") : "volume";
    }
    function selectDevice(node): void {
        if (!node)
            return;
        root.audioProbe.stop();
        root.errorText = "";
        // The service reports no change for the device that it uses now. A
        // request that is still open changes that device.
        const open = root.requestedDevice !== "" && root.requestedKind === root.tab;
        if (!open && node === (root.tab === "input" ? root.serviceHost.defaultSource : root.serviceHost.defaultSink))
            return;
        root.requestedDevice = node.name;
        root.requestedKind = root.tab;
        switchDeadline.restart();
        if (root.tab === "input")
            root.serviceHost.connection.setDefaultSource(node.name);
        else
            root.serviceHost.connection.setDefaultSink(node.name);
    }
    function checkSelection(): void {
        if (!root.requestedDevice)
            return;
        const selected = root.requestedKind === "input" ? root.serviceHost.defaultSource : root.serviceHost.defaultSink;
        if (selected && selected.name === root.requestedDevice) {
            // The row of the device has the check now. A screen reader hears it.
            root.Accessible.announce(qsTr("Using %1.").arg(root.deviceName(selected)), Accessible.Polite);
            root.requestedDevice = "";
            switchDeadline.stop();
        }
    }
    function routeIndex(node): int {
        if (!node.targetName || node.targetName === "-1")
            return 0;
        return root.outputs.findIndex(output => output.name === node.targetName || output.serial === node.targetName) + 1 || -1;
    }
    // The rows of the page. A device or an app that comes or goes leaves the
    // other rows as they are, with their open outputs and the focus.
    ListModel {
        id: deviceNodes
    }
    ListModel {
        id: outputNodes
    }
    ListModel {
        id: appNodes
    }
    // A row that goes away gives its focus to a different item.
    function holdsFocus(row): bool {
        let item = Window.activeFocusItem;
        while (item && item !== row)
            item = item.parent;
        return item !== null;
    }
    onDeviceChoicesChanged: ListRows.sync(deviceNodes, "node", root.deviceChoices)
    onOutputsChanged: ListRows.sync(outputNodes, "node", root.outputs)
    onApplicationsChanged: ListRows.sync(appNodes, "node", root.applications)
    Component.onCompleted: {
        ListRows.sync(deviceNodes, "node", root.deviceChoices);
        ListRows.sync(outputNodes, "node", root.outputs);
        ListRows.sync(appNodes, "node", root.applications);
    }
    onTabChanged: {
        root.audioProbe.stop();
        // A control of the last tab must not get keys while it is hidden.
        if (root.holdsFocus(tabs.parent) && !root.holdsFocus(tabs))
            tabs.forceActiveFocus(Qt.OtherFocusReason);
    }
    onSourceChanged: root.audioProbe.stop()
    onSinkChanged: {
        if (root.audioProbe.playing)
            root.audioProbe.stop();
    }
    Component.onDestruction: root.audioProbe.stop()
    Timer {
        id: switchDeadline
        interval: 5000
        onTriggered: {
            // Two requests can end where they started, with no signal.
            root.checkSelection();
            if (!root.requestedDevice)
                return;
            root.requestedDevice = "";
            root.errorText = qsTr("The sound service did not change the device.");
        }
    }
    Connections {
        target: root.serviceHost
        function onDefaultSinkChanged(): void {
            root.checkSelection();
        }
        function onDefaultSourceChanged(): void {
            root.checkSelection();
        }
        function onConnectedChanged(): void {
            if (!root.serviceHost.connected) {
                root.audioProbe.stop();
                root.requestedDevice = "";
                switchDeadline.stop();
            }
        }
    }
    Connections {
        target: root.serviceHost.connection
        function onOperationFailed(message: string): void {
            root.errorText = message;
            root.requestedDevice = "";
            switchDeadline.stop();
        }
        function onNodeRemoved(node: var): void {
            if (node.mediaClass === "Audio/Sink" || node.mediaClass === "Audio/Source")
                root.notice = qsTr("%1 disconnected.").arg(root.deviceName(node));
        }
    }
    Connections {
        target: root.audioProbe
        function onError(message: string): void {
            root.errorText = message;
        }
    }
    Connections {
        target: root.source
        function onPropsChanged(): void {
            if (root.source && root.source.muted && root.audioProbe.listening)
                root.audioProbe.stop();
        }
    }
    Connections {
        target: root.sinkModel
        ignoreUnknownSignals: true
        function onModelReset(): void {
            root.modelRevision++;
        }
        function onRowsInserted(): void {
            root.modelRevision++;
        }
        function onRowsRemoved(): void {
            root.modelRevision++;
        }
    }
    Connections {
        target: root.sourceModel
        ignoreUnknownSignals: true
        function onModelReset(): void {
            root.modelRevision++;
        }
        function onRowsInserted(): void {
            root.modelRevision++;
        }
        function onRowsRemoved(): void {
            root.modelRevision++;
        }
    }
    Connections {
        target: root.streamModel
        ignoreUnknownSignals: true
        function onModelReset(): void {
            root.modelRevision++;
        }
        function onRowsInserted(): void {
            root.modelRevision++;
        }
        function onRowsRemoved(): void {
            root.modelRevision++;
        }
    }
    PanelMessage {
        objectName: "audioUnavailable"
        kind: "error"
        text: root.serviceHost.connected ? "" : qsTr("The sound service does not run.")
        Design.PushButton {
            text: qsTr("Try again")
            onClicked: root.serviceHost.reconnect()
        }
    }
    PanelMessage {
        objectName: "audioError"
        kind: "error"
        text: root.errorText
        dismissable: true
        onDismissed: root.errorText = ""
    }
    PanelMessage {
        objectName: "audioNotice"
        text: root.notice
        dismissable: true
        onDismissed: root.notice = ""
    }
    Design.Segmented {
        id: tabs
        objectName: "audioTabs"
        visible: root.serviceHost.connected
        label: qsTr("Sound")
        Accessible.description: tabs.options.find(option => option.value === root.tab)?.text ?? ""
        options: [
            {
                value: "output",
                text: qsTr("Output")
            },
            {
                value: "input",
                text: qsTr("Input")
            },
            {
                value: "apps",
                text: qsTr("Apps")
            }
        ]
        onPicked: value => root.tab = value
        // The control writes its own value, so the tab gives it back here.
        Binding {
            target: tabs
            property: "value"
            value: root.tab
        }
    }
    PanelDim {
        objectName: "audioNone"
        visible: root.serviceHost.connected && (root.tab === "apps" ? root.applications.length === 0 : root.deviceChoices.length === 0)
        icon: root.tab === "input" ? "microphone" : root.tab === "apps" ? "music" : "volumeMute"
        text: root.tab === "input" ? qsTr("No input devices") : root.tab === "apps" ? qsTr("No app plays sound") : qsTr("No output devices")
    }
    PanelVolume {
        objectName: "audioVolume"
        visible: root.serviceHost.connected && root.tab !== "apps" && root.deviceChoices.length > 0
        node: root.device
        name: root.tab === "input" ? qsTr("Input volume") : qsTr("Output volume")
        icon: root.tab === "input" ? "microphone" : volume < 0.5 ? "volumeLow" : "volume"
        mutedIcon: root.tab === "input" ? "micOff" : "volumeMute"
    }
    Column {
        visible: root.serviceHost.connected && root.tab !== "apps" && root.deviceChoices.length > 0
        width: parent.width
        Accessible.role: Accessible.Grouping
        Accessible.name: root.tab === "input" ? qsTr("Input device") : qsTr("Output device")
        Repeater {
            id: deviceRows
            model: deviceNodes
            onItemRemoved: (index, item) => {
                if (root.holdsFocus(item))
                    (deviceRows.itemAt(Math.min(index, deviceNodes.count - 1)) ?? tabs).forceActiveFocus(Qt.OtherFocusReason);
            }
            delegate: PanelRow {
                required property int index
                required property var node
                objectName: "audioDevice-" + (node?.name ?? "")
                radio: true
                text: root.deviceName(node)
                description: root.deviceMeta(node)
                icon: root.tab === "input" ? "microphone" : root.outputIcon(node)
                selected: root.device === node
                busy: root.requestedDevice !== "" && root.requestedDevice === node?.name
                onClicked: root.selectDevice(node)
                function moveSelection(step: int): void {
                    const next = (index + step + root.deviceChoices.length) % root.deviceChoices.length;
                    root.selectDevice(root.deviceChoices[next]);
                    deviceRows.itemAt(next).forceActiveFocus(Qt.TabFocusReason);
                }
                Keys.onDownPressed: event => {
                    moveSelection(1);
                    event.accepted = true;
                }
                Keys.onUpPressed: event => {
                    moveSelection(-1);
                    event.accepted = true;
                }
            }
        }
    }
    // The test of the device: a sound for the output, a level for the input.
    PanelExtra {
        shown: root.serviceHost.connected && root.tab === "output" && root.sink !== null
        bottomPadding: 0
        Design.PushButton {
            objectName: "audioTestSound"
            text: root.audioProbe.playing ? qsTr("Playing") : qsTr("Play test sound")
            enabled: root.sink !== null && !root.sink.muted && !root.audioProbe.playing
            onClicked: {
                root.errorText = "";
                root.audioProbe.playTestSound(root.sink.name);
            }
        }
    }
    PanelExtra {
        shown: root.serviceHost.connected && root.tab === "input" && root.deviceChoices.length > 0
        bottomPadding: 0
        Item {
            width: parent.width
            height: micTest.height
            Design.Meter {
                objectName: "audioInputLevel"
                anchors.left: parent.left
                anchors.right: micTest.left
                anchors.rightMargin: Design.Metrics.space12
                anchors.verticalCenter: parent.verticalCenter
                // A decibel scale makes quiet speech readable.
                value: root.audioProbe.listening && root.audioProbe.level > 0 ? Math.max(0, (20 * Math.log(root.audioProbe.level) / Math.LN10 + 60) / 60) : 0
                color: Design.Theme.success
                Accessible.role: Accessible.ProgressBar
                Accessible.name: root.audioProbe.listening ? qsTr("Microphone signal %1 percent").arg(Math.round(root.audioProbe.level * 100)) : qsTr("Microphone test idle")
            }
            Design.PushButton {
                id: micTest
                objectName: "audioTestMicrophone"
                anchors.right: parent.right
                text: root.audioProbe.listening ? qsTr("Stop") : qsTr("Test")
                Accessible.name: root.audioProbe.listening ? qsTr("Stop the microphone test") : qsTr("Test the microphone")
                enabled: root.source !== null && !root.source.muted
                onClicked: {
                    root.errorText = "";
                    if (root.audioProbe.listening)
                        root.audioProbe.stop();
                    else
                        root.audioProbe.startInputTest(root.source.name);
                }
            }
        }
    }
    // Each app that plays. A button opens the outputs of the app, if there is a choice.
    Repeater {
        id: appRows
        model: root.serviceHost.connected && root.tab === "apps" ? appNodes : null
        onItemRemoved: (index, item) => {
            if (!root.serviceHost.connected || !root.holdsFocus(item))
                return;
            // A different tab removes all rows.
            const next = root.tab === "apps" ? appRows.itemAt(Math.min(index, appNodes.count - 1)) : null;
            (next?.slider ?? tabs).forceActiveFocus(Qt.OtherFocusReason);
        }
        delegate: Column {
            id: app
            required property var node
            readonly property string appName: root.appName(node)
            // Two streams of one app need more than the name of the app.
            readonly property bool twin: root.applications.filter(other => root.appName(other) === appName).length > 1
            readonly property string title: twin && node?.mediaName ? qsTr("%1, %2").arg(appName).arg(node.mediaName) : appName
            // 0 is the default output, and -1 is an output that is gone.
            readonly property int route: node ? root.routeIndex(node) : 0
            readonly property bool routable: root.outputs.length > 1 || route < 0
            property bool open: false
            readonly property Item slider: volume.control
            // Without a choice the outputs close, and the slider takes their focus.
            onRoutableChanged: {
                if (routable)
                    return;
                const focused = root.holdsFocus(routeButton) || root.holdsFocus(outputList);
                open = false;
                if (focused)
                    slider.forceActiveFocus(Qt.OtherFocusReason);
            }
            objectName: "audioApp-" + title
            width: parent.width
            spacing: Design.Metrics.space4
            PanelVolume {
                id: volume
                node: app.node
                name: qsTr("%1 volume").arg(app.title)
                label: app.title
                icon: DesignIcons.named((app.node?.iconName ?? "") + " " + app.title, "music")
                Design.IconButton {
                    id: routeButton
                    objectName: "audioAppRoute"
                    visible: app.routable
                    iconName: app.open ? "chevronUp" : app.route < 0 ? "warning" : "chevronDown"
                    text: app.open ? qsTr("Hide the outputs for %1").arg(app.title) : app.route < 0 ? qsTr("Output of %1, disconnected").arg(app.title) : qsTr("Output of %1").arg(app.title)
                    color: app.route < 0 ? Design.Theme.warning : enabled && hovered ? Design.Theme.text : Design.Theme.muted
                    onClicked: app.open = !app.open
                }
            }
            Column {
                id: outputList
                objectName: "audioAppOutputs"
                visible: app.routable && app.open
                width: parent.width
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("%1 output").arg(app.title)
                PanelExtra {
                    objectName: "audioAppOutputGone"
                    shown: app.route < 0
                    DetailText {
                        width: parent.width
                        text: qsTr("The output of this app is disconnected.")
                        muted: true
                        size: Design.Metrics.textLabel
                    }
                }
                function focusRow(position: int, reason: int): void {
                    const count = outputRows.count + 1;
                    const next = (position + count) % count;
                    (next === 0 ? defaultRow : outputRows.itemAt(next - 1)).forceActiveFocus(reason);
                }
                PanelRow {
                    id: defaultRow
                    objectName: "audioAppOutput-0"
                    radio: true
                    text: qsTr("Default output")
                    icon: "volume"
                    selected: app.route === 0
                    enabled: app.node?.canMove ?? false
                    onClicked: root.serviceHost.connection.setStreamTarget(app.node.id, "")
                    Keys.onDownPressed: outputList.focusRow(1, Qt.TabFocusReason)
                    Keys.onUpPressed: outputList.focusRow(-1, Qt.BacktabFocusReason)
                }
                Repeater {
                    id: outputRows
                    model: outputNodes
                    onItemRemoved: (index, item) => {
                        if (root.holdsFocus(item))
                            defaultRow.forceActiveFocus(Qt.OtherFocusReason);
                    }
                    delegate: PanelRow {
                        required property int index
                        required property var node
                        objectName: "audioAppOutput-" + (index + 1)
                        radio: true
                        text: root.deviceName(node)
                        icon: root.outputIcon(node)
                        selected: app.route === index + 1
                        enabled: app.node?.canMove ?? false
                        onClicked: root.serviceHost.connection.setStreamTarget(app.node.id, node.name)
                        Keys.onDownPressed: outputList.focusRow(index + 2, Qt.TabFocusReason)
                        Keys.onUpPressed: outputList.focusRow(index, Qt.BacktabFocusReason)
                    }
                }
            }
        }
    }
}
