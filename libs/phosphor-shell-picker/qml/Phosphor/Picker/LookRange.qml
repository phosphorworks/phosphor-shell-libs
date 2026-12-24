// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Style as Style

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
        readonly property real _shown: Math.max(from, Math.min(to, Appearance.settings[root.setting]))
        value: _shown
        Accessible.name: root.text
        function commit(): void {
            const next = Math.round(value);
            // The move replaced the binding, and the store can refuse the change.
            value = Qt.binding(() => _shown);
            AppearanceStore.setValue(root.setting, next);
        }
        // A screen reader can set the value with no moved signal, also of a disabled slider. Each
        // other value than the shown one comes from the user. `_told` stops a second call when the
        // moved signal comes after it.
        property bool _told: false
        onValueChanged: {
            _told = false;
            if (pressed || value === _shown)
                return;
            if (enabled) {
                commit();
                _told = true;
            } else {
                value = Qt.binding(() => _shown);
            }
        }
        onMoved: if (!pressed && !_told)
            commit()
        onPressedChanged: if (!pressed)
            commit()
    }
}
