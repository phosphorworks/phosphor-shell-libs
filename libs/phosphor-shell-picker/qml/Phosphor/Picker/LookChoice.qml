// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design

// A setting with a small number of options, which all show.
Design.SettingRow {
    id: root
    property string setting: ""
    // Each option is { value, text }.
    property var options: []
    property var value: setting ? Appearance.settings[setting] : undefined
    signal picked(var value)

    LookSegmented {
        label: root.text
        options: root.options
        current: root.value
        opacity: enabled ? 1 : Design.Theme.disabled
        onChosen: next => {
            if (root.setting)
                AppearanceStore.setValue(root.setting, next);
            root.picked(next);
        }
    }
}
