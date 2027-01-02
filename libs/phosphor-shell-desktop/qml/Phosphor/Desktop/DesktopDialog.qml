// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design
import "focus.js" as Focus

// The card of each dialog of the desktop. The app puts it in the middle of the monitor on which the user started the
// action, with no shade, and calls forceActiveFocus().
//
// Return and Escape never delete a file. A new dialog and a new question wait for the time of a double click before
// they take an answer that replaces, deletes or allows. Thus the second click, which was for another question, does not
// do that.
DialogCard {
    id: root

    property int _calmTime: Application.styleHints.mouseDoubleClickInterval
    readonly property bool _isCalm: !calm.running

    function _wait(): void {
        calm.restart();
    }

    // False for the second press of a double click, and while a held key repeats.
    function _isNewPress(): bool {
        const isNew = _isCalm;
        _wait();
        return isNew;
    }

    // The card takes the keyboard from `holder`, an item in it. It shows the focus ring when `holder` showed one.
    // Not forceActiveFocus(): it would take the keyboard from another item, and an inactive window would keep it at the
    // button.
    function _takeKeyboard(holder: Item): void {
        // The rows that scroll have no `visualFocus`. They show a ring each time that they have the keyboard.
        const ring = holder.visualFocus ?? holder.activeFocus;
        root.focus = true;
        if (ring)
            root.focusReason = Qt.TabFocusReason;
    }

    // A question with new data. The keyboard goes from the buttons back to the card.
    function _ask(): void {
        _wait();
        const holder = Focus.holder(root);
        if (holder !== null && holder !== root)
            _takeKeyboard(holder);
    }

    width: 420
    color: Theme.shellSurface
    defaultAnswer: "reject"
    onVisibleChanged: if (visible)
        calm.restart()

    Timer {
        id: calm

        interval: root._calmTime
        running: true
    }
}
