// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

QuickDetailFrame {
    id: root
    required property var controller
    title: i18n("Night light")
    readonly property bool available: controller.nightLightAvailable
    readonly property bool pending: controller.nightLightPending
    readonly property string schedule: controller.nightLightSchedule
    // The names of the schedules are the ones of the controller.
    readonly property var schedules: [
        {
            value: "automatic",
            text: i18n("Sunset to sunrise")
        },
        {
            value: "custom",
            text: i18n("Your hours")
        },
        {
            value: "manual",
            text: i18n("Always")
        }
    ]
    component TimeField: Design.InputField {
        width: 88
        horizontalAlignment: TextInput.AlignHCenter
        font.family: Design.Metrics.fontMono
        placeholderText: i18n("HH:mm")
        inputMethodHints: Qt.ImhTime
        validator: RegularExpressionValidator {
            regularExpression: /([01][0-9]|2[0-3]):[0-5][0-9]/
        }
    }
    component Hours: Item {
        property string icon: ""
        property string text: ""
        default property alias control: field.data
        width: parent.width
        implicitHeight: Design.Metrics.listRowHeight
        Design.Icon {
            id: glyph
            x: Design.Metrics.padRow
            anchors.verticalCenter: parent.verticalCenter
            name: parent.icon
        }
        DetailText {
            anchors.left: glyph.right
            anchors.leftMargin: Design.Metrics.space12
            anchors.verticalCenter: parent.verticalCenter
            text: parent.text
            size: Design.Metrics.textRow
        }
        Item {
            id: field
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width
            height: childrenRect.height
        }
    }
    headerAction: Component {
        DetailSwitch {
            objectName: "nightLightToggle"
            on: root.controller.nightLightEnabled
            enabled: root.available && !root.pending
            Accessible.name: i18n("Night light")
            onClicked: root.controller.setNightLightEnabled(!on)
        }
    }

    PanelMessage {
        objectName: "nightLightUnavailable"
        text: root.available ? "" : i18n("This screen has no night light.")
        Design.PushButton {
            text: i18n("Try again")
            onClicked: root.controller.refreshNightLight()
        }
    }
    PanelMessage {
        objectName: "nightLightError"
        kind: "error"
        text: root.available ? root.controller.nightLightError : ""
    }
    PanelMessage {
        objectName: "nightLightInhibited"
        text: root.available && root.controller.nightLightEnabled && root.controller.nightLightInhibited && !root.controller.nightLightPaused ? i18n("An app keeps night light off for now.") : ""
    }
    PanelMessage {
        objectName: "nightLightNeedsLocation"
        kind: "warning"
        text: root.available && root.schedule === "automatic" && (root.controller.nightLightNeedsLocation ?? false) ? i18n("Night light does not know where you are. Use your hours.") : ""
    }
    // The slider goes from cold to warm. A lower color temperature is warmer.
    Design.BigSlider {
        id: temperature
        objectName: "nightLightTemperature"
        readonly property int coldest: 6500
        readonly property int warmest: 1000
        readonly property int kelvin: temperature.coldest - Math.round(temperature.value)
        width: parent.width
        iconName: "bulb"
        from: 0
        to: temperature.coldest - temperature.warmest
        stepSize: 100
        value: _shown()
        enabled: root.available && !root.pending
        opacity: enabled && root.controller.nightLightEnabled ? 1 : Design.Theme.disabled
        Accessible.name: i18n("Warmth")
        Accessible.description: i18n("%1 K").arg(temperature.kelvin)
        onPressedChanged: {
            if (!pressed && temperature.kelvin !== root.controller.nightLightTemperature)
                root.controller.setNightLightTemperature(temperature.kelvin);
        }
        // A screen reader can set the value with no moved signal, also of a disabled slider. Each
        // other value than the shown one comes from the user. `_told` stops a second call when the
        // moved signal comes after it.
        property bool _told: false
        // Not a property: a service that refuses a value tells its old temperature again, and a
        // property would not pass that on.
        function _shown(): real {
            return Math.max(from, Math.min(to, temperature.coldest - root.controller.nightLightTemperature));
        }
        onValueChanged: {
            _told = false;
            if (pressed || value === _shown())
                return;
            if (enabled) {
                // `kelvin` can still have the old value here.
                root.controller.setNightLightTemperature(temperature.coldest - Math.round(value));
                _told = true;
            } else {
                value = Qt.binding(() => _shown());
            }
        }
        onMoved: {
            if (!pressed && !_told)
                root.controller.setNightLightTemperature(temperature.kelvin);
        }
    }
    Design.Segmented {
        id: times
        objectName: "nightLightSchedule"
        enabled: root.available && !root.pending
        opacity: enabled && root.controller.nightLightEnabled ? 1 : Design.Theme.disabled
        label: i18n("Time")
        Accessible.description: root.schedules.find(choice => choice.value === root.schedule)?.text ?? ""
        // "Always" works with no schedule service.
        options: root.controller.nightLightScheduleAvailable ? root.schedules : root.schedules.filter(choice => choice.value === "manual")
        value: root.schedule
        onPicked: value => {
            if (value !== root.schedule)
                root.controller.setNightLightSchedule(value);
            // The control wrote its own value. The controller decides it.
            times.value = Qt.binding(() => root.schedule);
        }
    }
    Column {
        objectName: "nightLightHours"
        visible: root.available && root.schedule === "custom" && root.controller.nightLightScheduleAvailable
        width: parent.width
        spacing: Design.Metrics.space4
        Hours {
            icon: "moon"
            text: i18n("Start")
            TimeField {
                id: evening
                objectName: "nightLightEvening"
                text: root.controller.nightLightEvening
                enabled: !root.pending
                Accessible.name: i18n("Night light start time")
                onAccepted: save.trySave()
            }
        }
        Hours {
            icon: "sun"
            text: i18n("End")
            TimeField {
                id: morning
                objectName: "nightLightMorning"
                text: root.controller.nightLightMorning
                enabled: !root.pending
                Accessible.name: i18n("Night light end time")
                onAccepted: save.trySave()
            }
        }
        PanelExtra {
            bottomPadding: 0
            PanelProblem {
                text: evening.acceptableInput && morning.acceptableInput && evening.text === morning.text ? i18n("The start and the end are the same.") : ""
            }
            Design.PushButton {
                id: save
                objectName: "nightLightSaveHours"
                function trySave(): void {
                    if (enabled)
                        clicked();
                }
                visible: evening.text !== root.controller.nightLightEvening || morning.text !== root.controller.nightLightMorning
                text: i18n("Save hours")
                highlighted: true
                enabled: !root.pending && root.controller.nightLightScheduleAvailable && evening.acceptableInput && morning.acceptableInput && evening.text !== morning.text
                onClicked: root.controller.setNightLightTimes(morning.text, evening.text)
            }
        }
    }
    Design.PushButton {
        objectName: "nightLightPause"
        visible: root.available && root.controller.nightLightEnabled
        text: root.controller.nightLightPaused ? i18n("Resume") : root.schedule === "manual" ? i18n("Pause") : i18n("Pause until tomorrow")
        enabled: !root.pending
        onClicked: root.controller.toggleNightLightPause()
    }
}
