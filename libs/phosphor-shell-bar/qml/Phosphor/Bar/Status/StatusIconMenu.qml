// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets
import "StatusGlyphs.js" as StatusGlyphs

// The controls of one status indicator.
Column {
    id: root

    required property var controller
    required property var entry
    signal detailRequested(string panelId)

    readonly property string iconId: entry.id || ""
    readonly property var power: controller ? controller.icons.find(item => item.id === "power") : null
    readonly property bool canToggle: !!entry.available && !entry.pending
    readonly property string detailLabel: iconId === "wifi" ? i18n("Choose a network") : iconId === "bluetooth" ? i18n("Connect a device") : iconId === "audio" ? i18n("Sound controls") : iconId === "microphone" ? i18n("Input controls") : iconId === "focus" ? i18n("Notification center") : i18n("%1 details").arg(entry.title || i18n("Indicator"))

    spacing: Design.Metrics.gap

    function focusFirst(reason: int): void {
        const items = focusItems();
        if (items.length)
            items[0].forceActiveFocus(reason);
    }
    // It reads `offered` and not `visible`, because no control is visible before the bar has opened the panel.
    function focusItems(): var {
        const items = [volume, toggle, saver].filter(item => item.offered);
        for (let i = 0; i < outputs.count; ++i)
            items.push(outputs.itemAt(i));
        for (let i = 0; i < profiles.count; ++i)
            items.push(profiles.itemAt(i));
        if (details.offered)
            items.push(details);
        return items.filter(item => item && item.enabled);
    }
    Keys.onPressed: event => {
        if (![Qt.Key_Up, Qt.Key_Down, Qt.Key_Home, Qt.Key_End].includes(event.key))
            return;
        const items = focusItems();
        if (!items.length)
            return;
        const current = items.findIndex(item => item.activeFocus);
        const next = event.key === Qt.Key_Home ? 0 : event.key === Qt.Key_End ? items.length - 1 : (current + (event.key === Qt.Key_Up ? -1 : 1) + items.length) % items.length;
        items[next].forceActiveFocus(Qt.TabFocusReason);
        event.accepted = true;
    }

    PanelMessage {
        kind: "error"
        text: root.entry.error || ""
    }

    Design.BigSlider {
        id: volume

        readonly property bool offered: root.iconId === "audio"
        readonly property bool muted: root.controller !== null && root.controller.muted

        objectName: "statusVolume"
        width: parent.width
        visible: offered
        enabled: root.controller && root.controller.audioAvailable
        opacity: enabled ? 1 : Design.Theme.disabled
        from: 0
        to: 100
        stepSize: 1
        iconName: muted || value === 0 ? "volumeMute" : value < 50 ? "volumeLow" : "volume"
        label: muted ? i18n("Muted") : i18n("%1%").arg(Math.round(value))
        Accessible.name: i18n("Volume")

        // The service tells the cause when it refuses a volume, and it clears it at the next change. An
        // error of another change can also be here. The slider then shows the volume of the service.
        readonly property string failure: root.entry.error || ""
        onFailureChanged: if (failure !== "")
            link.refuse()

        readonly property string output: root.controller?.outputs?.find(output => output.selected)?.id ?? ""

        SliderLink {
            id: link

            slider: volume
            // It can be more than 100 %.
            host: root.controller ? root.controller.volume : 0
            // The controller is the same object for each output. A string, so that a new list with the
            // same output is no new subject.
            subject: volume.output
            tolerance: 0.5
            onAsked: value => {
                if (root.controller.setVolume(Math.round(value)) === false)
                    link.refuse();
            }
        }
    }

    Design.Meter {
        width: parent.width
        visible: root.iconId === "battery" && root.entry.percent >= 0
        value: (root.entry.percent ?? 0) / 100
        color: root.entry.attention ? Design.Theme.danger : Design.Theme.accent
        Accessible.role: Accessible.ProgressBar
        Accessible.name: i18n("Battery charge")
    }

    Column {
        width: parent.width

        PanelRow {
            id: toggle

            readonly property bool offered: root.iconId !== "battery" && root.iconId !== "power" && root.iconId !== ""

            objectName: "statusToggle-" + root.iconId
            visible: offered
            icon: root.iconId === "audio" ? "volumeMute" : root.iconId === "microphone" ? "micOff" : StatusGlyphs.glyph(root.entry)
            text: root.iconId === "audio" ? i18n("Mute sound") : root.iconId === "microphone" ? i18n("Mute microphone") : root.entry.title || ""
            checkable: true
            selected: root.iconId === "audio" || root.iconId === "microphone" ? !!root.entry.off : root.iconId === "wifi" || root.iconId === "bluetooth" ? !root.entry.off : !!root.entry.active
            enabled: root.canToggle
            onClicked: root.controller.toggle(root.iconId)
        }
        PanelRow {
            id: saver

            readonly property bool offered: root.iconId === "battery"

            objectName: "statusUsePowerSaver"
            visible: offered
            icon: "leaf"
            text: i18n("Use Power saver")
            selected: root.controller !== null && root.controller.powerProfile === "power-saver"
            enabled: !!root.power && root.power.available && !root.power.pending && root.controller.powerProfiles.includes("power-saver")
            onClicked: root.controller.setPowerProfile("power-saver")
        }
        KeyedRepeater {
            id: profiles

            entries: root.iconId === "power" && root.controller ? root.controller.powerProfiles : []
            keyOf: profile => profile
            fallback: details

            PanelRow {
                required property string key
                readonly property string modelData: profiles.entryOf(key) ?? ""

                objectName: "statusProfile-" + modelData
                icon: modelData === "power-saver" ? "leaf" : modelData === "performance" ? "bolt" : "tune"
                text: modelData === "power-saver" ? i18n("Power saver") : modelData === "performance" ? i18n("Performance") : i18n("Balanced")
                radio: true
                selected: root.controller.powerProfile === modelData
                enabled: root.canToggle
                onClicked: root.controller.setPowerProfile(modelData)
            }
        }
    }

    DetailText {
        x: Design.Metrics.padRow
        visible: root.iconId === "audio"
        text: outputs.count > 0 ? i18n("Output device") : i18n("No output devices")
        muted: true
        size: Design.Metrics.textCaption
        font.weight: Design.Metrics.weightStrong
    }
    Column {
        width: parent.width
        visible: outputs.count > 0

        KeyedRepeater {
            id: outputs

            entries: root.iconId === "audio" && root.controller ? root.controller.outputs : []
            fallback: details

            PanelRow {
                required property string key
                readonly property var modelData: outputs.entryOf(key)

                objectName: "statusOutput-" + modelData.id
                icon: "volume"
                text: modelData.name
                radio: true
                selected: modelData.selected
                enabled: root.canToggle
                onClicked: root.controller.selectOutput(modelData.id)
            }
        }
    }

    Rectangle {
        width: parent.width
        height: Design.Metrics.lineWidth
        visible: details.visible
        color: Design.Theme.line
    }
    PanelRow {
        id: details

        readonly property bool offered: !!root.entry.detailId

        objectName: "statusDetails"
        visible: offered
        icon: "chevronRight"
        text: root.detailLabel
        onClicked: root.detailRequested(root.entry.detailId)
    }
}
