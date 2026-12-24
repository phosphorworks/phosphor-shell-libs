// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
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
    function focusItems(): var {
        const items = [volume, toggle, saver];
        for (let i = 0; i < outputs.count; ++i)
            items.push(outputs.itemAt(i));
        for (let i = 0; i < profiles.count; ++i)
            items.push(profiles.itemAt(i));
        items.push(details);
        return items.filter(item => item && item.visible && item.enabled);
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

        readonly property bool muted: root.controller !== null && root.controller.muted

        objectName: "statusVolume"
        width: parent.width
        visible: root.iconId === "audio"
        enabled: root.controller && root.controller.audioAvailable
        opacity: enabled ? 1 : Design.Theme.disabled
        from: 0
        to: 100
        stepSize: 1
        value: _shown()
        iconName: muted || value === 0 ? "volumeMute" : value < 50 ? "volumeLow" : "volume"
        label: muted ? i18n("Muted") : i18n("%1%").arg(Math.round(value))
        Accessible.name: i18n("Volume")
        // A screen reader can set the value with no moved signal, also of a disabled slider. Each
        // other value than the shown one comes from the user. `_told` stops a second call when the
        // moved signal comes after it.
        property bool _told: false
        // The volume can be more than 100 %. Not a property: a service that refuses a value tells its
        // old volume again, and a property would not pass that on.
        function _shown(): real {
            return root.controller ? Math.max(0, Math.min(100, root.controller.volume)) : 0;
        }
        onValueChanged: {
            _told = false;
            if (pressed || value === _shown())
                return;
            if (enabled) {
                root.controller.setVolume(Math.round(value));
                _told = true;
            } else {
                value = Qt.binding(() => _shown());
            }
        }
        onMoved: if (!_told)
            root.controller.setVolume(Math.round(value))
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

            objectName: "statusToggle-" + root.iconId
            visible: root.iconId !== "battery" && root.iconId !== "power" && root.iconId !== ""
            icon: root.iconId === "audio" ? "volumeMute" : root.iconId === "microphone" ? "micOff" : StatusGlyphs.glyph(root.entry)
            text: root.iconId === "audio" ? i18n("Mute sound") : root.iconId === "microphone" ? i18n("Mute microphone") : root.entry.title || ""
            checkable: true
            selected: root.iconId === "audio" || root.iconId === "microphone" ? !!root.entry.off : root.iconId === "wifi" || root.iconId === "bluetooth" ? !root.entry.off : !!root.entry.active
            enabled: root.canToggle
            onClicked: root.controller.toggle(root.iconId)
        }
        PanelRow {
            id: saver

            objectName: "statusUsePowerSaver"
            visible: root.iconId === "battery"
            icon: "leaf"
            text: i18n("Use Power saver")
            selected: root.controller !== null && root.controller.powerProfile === "power-saver"
            enabled: !!root.power && root.power.available && !root.power.pending && root.controller.powerProfiles.includes("power-saver")
            onClicked: root.controller.setPowerProfile("power-saver")
        }
        Repeater {
            id: profiles

            model: root.iconId === "power" && root.controller ? root.controller.powerProfiles : []

            PanelRow {
                required property string modelData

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

        Repeater {
            id: outputs

            model: root.iconId === "audio" && root.controller ? root.controller.outputs : []

            PanelRow {
                required property var modelData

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

        objectName: "statusDetails"
        visible: !!root.entry.detailId
        icon: "chevronRight"
        text: root.detailLabel
        onClicked: root.detailRequested(root.entry.detailId)
    }
}
