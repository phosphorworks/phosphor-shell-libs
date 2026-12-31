// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Style as Style

// A setting with a switch. With `setting`, the switch shows and changes that key of the store.
Design.SettingRow {
    id: root
    property string setting: ""
    property bool checked: setting ? Boolean(Appearance.settings[setting]) : false
    // `control` of the row is its list of children.
    readonly property Item focusItem: toggle
    signal toggled(bool checked)

    Style.Switch {
        id: toggle
        checked: root.checked
        Accessible.name: root.text
        onToggled: {
            const on = checked;
            // The press replaced the binding, and the store can refuse the change.
            checked = Qt.binding(() => root.checked);
            if (root.setting)
                AppearanceStore.setValue(root.setting, on);
            root.toggled(on);
        }
    }
}
