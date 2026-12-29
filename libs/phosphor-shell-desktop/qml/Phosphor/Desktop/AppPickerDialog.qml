// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Widgets as Widgets

// The dialog that selects one app. Each of `apps` has `id`, `name` and `icon`. The names must be safe to show. The
// list is in the order of the names.
//
// The field has the keyboard. The Up and Down keys move the current app, and Return takes it. Escape first clears the
// field. `alwaysText` is the text of the switch that keeps the app. With no text, the switch is absent. The app makes a
// new dialog for each question.
DesktopDialog {
    id: root

    property var apps: []
    property string alwaysText

    signal picked(string appId, bool always)

    readonly property var _sorted: Array.from(apps ?? []).sort(_order)
    readonly property var _found: {
        const query = field.text.trim().toLowerCase();
        return _sorted.filter(app => app.name.toLowerCase().includes(query));
    }
    // The app and not its row, because the list can change while the dialog is open.
    property string _appId
    property string _query
    readonly property int _current: _found.findIndex(app => app.id === _appId)

    // With no locale, localeCompare() puts each capital letter before each small one. So it gets only small letters. Two
    // apps can have one name, and their order must not change either.
    function _order(a: var, b: var): int {
        const byCode = (x, y) => x < y ? -1 : x > y ? 1 : 0;
        return a.name.toLowerCase().localeCompare(b.name.toLowerCase()) || byCode(a.name, b.name) || byCode(a.id, b.id);
    }

    // A new search starts at the first app. When another program removes the current app, the user must first see which
    // one is current now.
    function _keepCurrent(): void {
        const isNew = field.text !== _query;
        _query = field.text;
        // Not `_current`, which can still have the value for the list before.
        if (isNew || !_found.some(app => app.id === _appId)) {
            if (!isNew)
                _ask();
            _appId = _found[0]?.id ?? "";
        }
        Qt.callLater(_show);
    }

    function _show(): void {
        if (_current >= 0)
            list.positionViewAtIndex(_current, ListView.Contain);
    }

    function _move(by: int): void {
        if (_found.length > 0)
            _appId = _found[Math.max(0, Math.min(_found.length - 1, _current + by))].id;
    }

    width: 440
    defaultAnswer: "accept"
    acceptEnabled: _current >= 0
    // The field takes the focus of the card, so with the card as a Tab stop, Shift+Tab could not leave the field.
    activeFocusOnTab: false
    onActiveFocusChanged: if (activeFocus)
        field.forceActiveFocus()
    on_FoundChanged: _keepCurrent()
    on_CurrentChanged: Qt.callLater(_show)
    Component.onCompleted: _keepCurrent()
    onAccepted: if (_isCalm && _current >= 0)
        picked(_found[_current].id, alwaysText !== "" && always.checked)

    SearchField {
        id: field

        width: parent.width
        placeholderText: qsTr("Search apps")
        Accessible.name: placeholderText
        Accessible.description: root._found[root._current]?.name ?? qsTr("No apps")
        Keys.onUpPressed: root._move(-1)
        Keys.onDownPressed: root._move(1)
    }

    // The height stays the same while the user types.
    Item {
        width: parent.width
        height: 5 * Metrics.listRowHeight

        ListView {
            id: list

            objectName: "apps"
            anchors.fill: parent
            clip: true
            model: root._found
            currentIndex: root._current
            highlightFollowsCurrentItem: false
            boundsBehavior: Flickable.StopAtBounds
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Apps")

            delegate: ListRow {
                id: row

                required property var modelData
                required property int index

                width: list.width
                text: modelData.name
                tabStop: false
                highlighted: index === root._current
                onClicked: root._appId = modelData.id
                art: Component {
                    Item {
                        DesktopAppIcon {
                            id: picture

                            anchors.fill: parent
                            icon: row.modelData.icon ?? ""
                        }

                        Icon {
                            objectName: "noIcon"
                            anchors.centerIn: parent
                            visible: picture.status !== Widgets.ThemeIcon.Ready
                            name: "window"
                            color: Theme.muted
                        }
                    }
                }
            }
        }

        EmptyState {
            anchors.centerIn: parent
            visible: root._found.length === 0
            iconName: "search"
            text: qsTr("No apps")
        }
    }

    SettingGroup {
        width: parent.width
        visible: root.alwaysText !== ""

        SwitchRow {
            id: always

            label: root.alwaysText
        }
    }
}
