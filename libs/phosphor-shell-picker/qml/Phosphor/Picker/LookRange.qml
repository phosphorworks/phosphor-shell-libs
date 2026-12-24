// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Style as Style
import Phosphor.Widgets

// A setting with a number. The store gets the value at the end of a drag and at each key.
Design.SettingRow {
    id: root
    property string setting
    property int minimum: 6
    property int maximum: 30
    property int step: 1
    property string unit: "px"
    // A function that gives the text of a value, in place of the number and the unit.
    property var format: null

    Style.Slider {
        id: slider
        objectName: "lookRangeSlider"
        width: 260
        from: root.minimum
        to: root.maximum
        stepSize: root.step
        snapMode: Style.Slider.SnapAlways
        suffix: root.unit
        format: root.format
        Accessible.name: root.text

        SliderLink {
            slider: slider
            host: Appearance.settings[root.setting]
            subject: root.setting
            live: false
            // The store takes or refuses the value in the call.
            patience: 0
            onAsked: value => AppearanceStore.setValue(root.setting, Math.round(value))
        }
    }
}
