// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Style as Style

// A setting with too many options for a segmented control. The options are in a list.
Design.SettingRow {
    id: root
    property string setting: ""
    // Each option is { value, text }.
    property var options: []
    property string value: setting ? String(Appearance.settings[setting]) : ""
    signal picked(string value)
    readonly property int _index: options.findIndex(option => String(option.value) === value)

    Style.ComboBox {
        id: input
        width: 230
        model: root.options
        textRole: "text"
        valueRole: "value"
        currentIndex: root._index
        Accessible.name: root.text
        onActivated: index => {
            const next = root.options[index].value;
            // The press replaced the binding, and the store can refuse the change.
            currentIndex = Qt.binding(() => root._index);
            if (root.setting)
                AppearanceStore.setValue(root.setting, next);
            root.picked(String(next));
        }
    }
}
