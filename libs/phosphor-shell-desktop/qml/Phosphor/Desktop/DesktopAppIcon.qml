// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Widgets as Widgets

// The icon of an app, from the loader of the icon theme. The value comes from the file of another program. A URL in it
// could read something else than an icon, so only a name or a path loads.
Widgets.ThemeIcon {
    property string icon

    source: icon.includes(":") ? "" : icon
    fallback: ""
    color: Theme.text
    isMask: false
    smooth: true
}
