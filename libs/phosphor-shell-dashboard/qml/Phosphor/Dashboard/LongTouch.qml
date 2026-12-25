// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick

// A long press of a finger on a button, its parent. The button gets a click when the finger goes up, and
// `takesClick()` tells it that the long press already used that press. The button calls `reset()` when a press
// starts, and when one ends with no click.
TapHandler {
    id: root

    property bool _taken: false

    signal held(point position)

    function reset() {
        _taken = false;
    }
    function takesClick(): bool {
        const taken = _taken;
        _taken = false;
        return taken;
    }

    acceptedDevices: PointerDevice.TouchScreen
    onLongPressed: {
        _taken = true;
        held(point.scenePosition);
    }
}
