// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQml.Models
import Phosphor.Service.UPower

// What the battery of the computer reports, for the pages that show it. The
// page can give the service. If not, the reading makes one.
QtObject {
    id: root

    property var serviceHost: null
    readonly property var service: serviceHost || _local.object
    readonly property bool available: !!service && service.available
    readonly property bool pending: !!service && service.pending
    readonly property var display: service ? service.displayDevice : null
    readonly property bool present: available && display !== null && display.isPresent
    readonly property bool validCharge: present && Number.isFinite(display.percentage)
    readonly property int percentage: validCharge ? Math.round(Math.max(0, Math.min(100, display.percentage))) : 0
    readonly property bool charging: present && display.state === UPowerDevice.Charging
    readonly property bool discharging: present && display.state === UPowerDevice.Discharging
    readonly property bool low: validCharge && percentage <= 15 && discharging
    // The time that is left, or "" when it is not known.
    readonly property string time: charging && display.timeToFull > 0 ? i18n("Full in %1").arg(duration(display.timeToFull)) : discharging && display.timeToEmpty > 0 ? duration(display.timeToEmpty) : ""

    property Instantiator _local: Instantiator {
        active: root.serviceHost === null
        delegate: UPowerHost {}
    }

    function duration(seconds: real): string {
        const minutes = Math.max(1, Math.round(seconds / 60));
        const hours = Math.floor(minutes / 60);
        return hours > 0 ? i18n("%1 h %2 min").arg(hours).arg(minutes % 60) : i18n("%1 min").arg(minutes);
    }
}
