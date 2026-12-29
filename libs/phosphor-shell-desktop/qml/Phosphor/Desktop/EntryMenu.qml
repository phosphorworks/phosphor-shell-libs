// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick

// A PopupMenu whose entries do their own action: the base of DesktopMenu and IconMenu. Each entry has a function `run`,
// and the menu calls it after closed(). An entry with a submenu has none.
PopupMenu {
    readonly property var _line: ({
            "separator": true
        })

    function _heading(label: string): var {
        return {
            "section": true,
            "label": label
        };
    }

    function _entry(label: string, icon: string, run: var, more: var): var {
        return Object.assign({
            "label": label,
            "icon": icon,
            "run": run
        }, more ?? {});
    }

    function _check(label: string, on: bool, run: var, more: var): var {
        return Object.assign({
            "label": label,
            "checkable": true,
            "checked": on,
            "run": run
        }, more ?? {});
    }

    onTriggered: (id, entry) => entry.run()
}
