// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Shell
import Phosphor.Theme
import Phosphor.Widgets

// The load of the computer: one row for each resource. A press opens the row
// and shows its details in the same panel. `page` is "overview", the resource
// whose row is open, or "customize" for the settings of the readings in the
// bar.
FocusScope {
    id: root

    property real railT: 0.8
    property bool inDrawer: false
    property string page: "overview"
    property int minutes: 1
    readonly property bool customizing: page === "customize"
    readonly property real maximumHeight: Math.max(240, (Screen.height || 900) - Appearance.barHeight - 72)
    signal closeRequested
    signal networkSettingsRequested

    implicitWidth: customizing ? 400 : 320
    implicitHeight: Math.min(maximumHeight, customizing ? settings.implicitHeight : list.implicitHeight)
    focus: true
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    // The focus reason of the page that shows.
    property int _reason: Qt.OtherFocusReason

    function open(value: string): void {
        root._reason = watch.reason;
        const previous = root.page;
        root.page = value;
        if (previous === "customize")
            root.focusRow(0, 1, root._reason);
    }
    // Gives the focus to the first visible row from `index` on, in `step`s.
    function focusRow(index: int, step: int, reason: int): void {
        for (let i = index; i >= 0 && i < rows.count; i += step) {
            const row = rows.itemAt(i);
            if (row?.visible) {
                row.control.forceActiveFocus(reason);
                return;
            }
        }
    }
    Keys.onEscapePressed: event => {
        if (root.customizing)
            root.open("overview");
        else
            root.closeRequested();
        event.accepted = true;
    }
    // The panel has the focus when it opens. The first arrow key goes to a row.
    Keys.onDownPressed: event => {
        event.accepted = !root.customizing;
        if (event.accepted)
            root.focusRow(0, 1, Qt.TabFocusReason);
    }
    Keys.onUpPressed: event => {
        event.accepted = !root.customizing;
        if (event.accepted)
            root.focusRow(rows.count - 1, -1, Qt.TabFocusReason);
    }
    onVisibleChanged: SystemStats.watch(root, visible)
    Component.onCompleted: {
        SystemStats.watch(root, visible);
        forceActiveFocus();
    }
    Component.onDestruction: SystemStats.watch(root, false)

    ShellSurface {
        anchors.fill: parent
        visible: !root.inDrawer
        railT: root.railT
    }

    PanelScroll {
        id: list

        objectName: "statsScroll"
        anchors.fill: parent
        visible: !root.customizing
        pad: Design.Metrics.space8
        topPad: Design.Metrics.space6
        spacing: 0

        Repeater {
            id: rows

            model: ["cpu", "gpu", "memory", "network", "storage"]

            StatsRow {
                id: row

                required property string modelData
                required property int index

                objectName: "statsRow-" + modelData
                metric: modelData
                visible: StatsModel.hasReading(modelData)
                open: root.page === modelData
                onClicked: root.open(open ? "overview" : modelData)
                Keys.onUpPressed: root.focusRow(index - 1, -1, Qt.TabFocusReason)
                Keys.onDownPressed: root.focusRow(index + 1, 1, Qt.TabFocusReason)

                Loader {
                    width: parent.width
                    active: row.open
                    visible: active
                    sourceComponent: StatsDetails {
                        metric: row.modelData
                        tint: row.tint
                        minutes: root.minutes
                        onRangeSelected: value => root.minutes = value
                        onNetworkSettingsRequested: root.networkSettingsRequested()
                        onCustomizeRequested: root.open("customize")
                    }
                }
            }
        }

        // The values do not change while the readings are paused, also when
        // no row is open.
        PanelRow {
            objectName: "statsPaused"
            visible: SystemStats.paused && !["cpu", "gpu", "memory", "network", "storage"].includes(root.page)
            icon: "play"
            text: qsTr("Resume live readings")
            onClicked: SystemStats.paused = false
        }
    }

    Loader {
        id: settings

        anchors.fill: parent
        active: root.customizing
        focus: active
        sourceComponent: StatsWidgetSettings {
            embedded: true
            openReason: root._reason
            onBackRequested: root.open("overview")
        }
    }

    PointerWatch {
        id: watch
    }
}
