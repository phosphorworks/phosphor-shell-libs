// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Imports each static module. main.cpp creates it, which resolves every import
// through the linked plugin and the qmldir in its resources.
import QtQuick
import Phosphor.Bar
import Phosphor.ControlCenter
import Phosphor.Dashboard
import Phosphor.Desktop
import Phosphor.FilePicker 1.0
import Phosphor.Launcher
import Phosphor.Lock
import Phosphor.Notifications
import Phosphor.Picker
import Phosphor.Polkit
import Phosphor.Popout
import Phosphor.Power
import Phosphor.Shell
import Phosphor.Theme
import Phosphor.Widgets

Item {
    // A singleton of Phosphor.Theme, which most of the modules read.
    readonly property bool themed: Theme !== null

    // The C++ types that Phosphor.Theme and Phosphor.Popout register for their
    // libraries. An object literal must convert to a popoutRequest.
    readonly property bool typesWork: themeTypes.work && request.popoutId === "probe" && request.anchor === PhosphorPopout.Anchor.ScreenCenter && controller === null
    property popoutRequest request: ({
            popoutId: "probe",
            anchor: PhosphorPopout.Anchor.ScreenCenter
        })
    property PopoutController controller: null

    ThemeTypes {
        id: themeTypes
    }

    NotificationRulesModel {
        id: rulesProbe
    }

    DesktopPlaces {
        id: placesProbe
    }

    IconSelection {
        id: selectionProbe
        places: placesProbe
    }

    DesktopIcons {
        places: placesProbe
        selection: selectionProbe
        monitor: "DP-1"
    }
}
