// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick

// Tells if the pointer or a key makes the event that runs now. A surface that
// moves the focus gives it the reason of this item, so a ring shows only after
// a key. Put it in the surface as the last item. It is above the controls and
// takes no grab, so it sees each press first and each control still gets it.
Item {
    id: root

    // The control clicks after this item sees the release, so the value stays
    // to the end of the event.
    property bool byPointer: false
    readonly property int reason: byPointer ? Qt.OtherFocusReason : Qt.TabFocusReason

    anchors.fill: parent
    z: 1

    function _end(): void {
        root.byPointer = handler.active;
    }

    PointHandler {
        id: handler

        acceptedButtons: Qt.AllButtons
        onActiveChanged: {
            if (active)
                root.byPointer = true;
            else
                Qt.callLater(root._end);
        }
    }
}
