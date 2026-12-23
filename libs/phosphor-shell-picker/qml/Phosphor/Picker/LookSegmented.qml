// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// A choice from a small number of options that follows `current`, also after a press. The owner
// changes `current` when it takes the choice.
Design.Segmented {
    id: root
    property var current
    signal chosen(var value)
    value: current
    // The control gives a screen reader its label only.
    Accessible.description: (options.find(option => option.value === current) || {}).text || ""
    onPicked: next => {
        // The press replaced the binding, and the owner can refuse the change.
        value = Qt.binding(() => root.current);
        root.chosen(next);
    }
}
