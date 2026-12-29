// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import QtQuick.Templates as T
import Phosphor.Design
import Phosphor.Style as Style

// The rows of a dialog, each with [name, text, exact] for a FactRow. More rows can come below them as content.
//
// When `card` is higher than `maximumHeight`, only these rows scroll, so the title and the buttons always show. The
// rows are then a stop for Tab, and the arrow keys, Page Up, Page Down, Home and End scroll them.
Rectangle {
    id: root

    required property Item card
    property var rows: []
    property real maximumHeight: 10000
    // For a screen reader.
    property string listName
    default property alias more: group.rows

    // The height of all but the rows.
    property real _rest: 0
    readonly property Item _focused: Window.activeFocusItem

    function toTop(): void {
        view.contentY = 0;
    }

    function _measure(): void {
        _rest = card.implicitHeight - height;
    }

    // A control in the rows shows when it gets the keyboard, and it stays in view when the size changes.
    function _show(item: Item): void {
        let top = item;
        while (top !== null && top !== group)
            top = top.parent;
        if (top === null)
            return;
        const y = item.mapToItem(group, 0, 0).y;
        view.scrollTo(Math.max(y + item.height + Metrics.space16 - view.height, Math.min(view.contentY, y - Metrics.space16)));
    }

    function _showFocused(): void {
        if (_focused !== null)
            _show(_focused);
    }

    height: Math.min(group.height, Math.max(Metrics.rowHeight, maximumHeight - _rest))
    radius: Metrics.radiusCard
    color: Theme.card
    on_FocusedChanged: _showFocused()
    Component.onCompleted: _measure()

    Connections {
        function onImplicitHeightChanged(): void {
            root._measure();
        }

        target: root.card
    }

    Flickable {
        id: view

        readonly property bool _scrolls: contentHeight > height

        function scrollTo(y: real): void {
            contentY = Math.max(0, Math.min(contentHeight - height, y));
        }

        objectName: "rows"
        anchors.fill: parent
        contentHeight: group.height
        interactive: _scrolls
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        onHeightChanged: Qt.callLater(root._showFocused)
        onContentHeightChanged: Qt.callLater(root._showFocused)
        activeFocusOnTab: _scrolls
        Accessible.role: Accessible.List
        Accessible.name: root.listName
        Keys.onPressed: event => {
            const page = Math.max(Metrics.rowHeight, height - Metrics.rowHeight);
            const steps = {
                [Qt.Key_Up]: -Metrics.rowHeight,
                [Qt.Key_Down]: Metrics.rowHeight,
                [Qt.Key_PageUp]: -page,
                [Qt.Key_PageDown]: page,
                [Qt.Key_Home]: -contentHeight,
                [Qt.Key_End]: contentHeight
            };
            if (steps[event.key] === undefined)
                return;
            scrollTo(contentY + steps[event.key]);
            event.accepted = true;
        }

        T.ScrollBar.vertical: Style.ScrollBar {
            objectName: "bar"
            policy: view._scrolls ? T.ScrollBar.AlwaysOn : T.ScrollBar.AlwaysOff
        }

        SettingGroup {
            id: group

            width: view.width
            color: "transparent"

            Repeater {
                model: root.rows

                FactRow {
                    required property var modelData

                    label: modelData[0]
                    value: modelData[1]
                    exact: modelData[2] === true
                }
            }
        }
    }

    FocusRing {
        objectName: "rowsRing"
        around: Metrics.radiusCard
        visible: view.activeFocus
    }
}
