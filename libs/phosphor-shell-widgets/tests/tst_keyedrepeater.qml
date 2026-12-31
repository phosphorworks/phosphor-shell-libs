// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import QtTest
import Phosphor.Widgets

// The rows of a list that a service makes again at each change. The pages that use it have tests of their own.
TestCase {
    id: tests

    name: "KeyedRepeater"
    when: windowShown
    visible: true
    width: 200
    height: 300

    Component {
        id: listComponent

        Column {
            property alias rows: rows
            property alias last: last

            KeyedRepeater {
                id: rows

                T.Button {
                    required property string key
                    required property int index
                    readonly property var modelData: rows.entryOf(key)

                    width: 100
                    height: 20
                    text: modelData?.text ?? ""
                }
            }
            T.Button {
                id: last

                width: 100
                height: 20
            }
        }
    }
    // Rows that are a scope of their own, and one beside the list with a field.
    component ScopeRow: FocusScope {
        property alias control: button
        property alias field: field

        width: 100
        height: 20

        T.Button {
            id: button

            width: 50
            height: 20
            focus: true
        }
        TextInput {
            id: field

            x: 50
            width: 50
            height: 20
        }
    }
    Component {
        id: scopesComponent

        FocusScope {
            property alias rows: rows
            property alias other: other

            Column {
                KeyedRepeater {
                    id: rows

                    fallback: other

                    ScopeRow {
                        required property string key
                    }
                }
                ScopeRow {
                    id: other
                }
            }
        }
    }
    Window {
        id: otherWindow

        width: 50
        height: 50
    }
    // Rows that take no focus themselves.
    Component {
        id: fieldsComponent

        Column {
            property alias rows: rows

            KeyedRepeater {
                id: rows

                Item {
                    id: row

                    required property string key
                    readonly property Item control: button
                    property alias field: field

                    width: 100
                    height: 20

                    T.Button {
                        id: button

                        width: 50
                        height: 20
                    }
                    TextInput {
                        id: field

                        x: 50
                        width: 50
                    }
                }
            }
        }
    }

    function entries(ids) {
        return ids.map(id => ({
                    id,
                    text: "text of " + id
                }));
    }
    function list(ids) {
        const item = createTemporaryObject(listComponent, tests);
        item.rows.entries = entries(ids);
        return item;
    }
    function texts(rows) {
        return Array.from({
            length: rows.count
        }, (_, i) => rows.itemAt(i).text);
    }

    function test_aRowStaysWithItsEntry() {
        const rows = list(["a", "b", "c"]).rows;
        const row = rows.itemAt(1);
        row.forceActiveFocus();
        rows.entries = [
            {
                id: "c",
                text: "C"
            },
            {
                id: "new",
                text: "New"
            },
            {
                id: "a",
                text: "A"
            },
            {
                id: "b",
                text: "B"
            }
        ];
        compare(texts(rows), ["C", "New", "A", "B"]);
        compare(rows.itemAt(3), row);
        compare(row.index, 3);
        verify(row.activeFocus);
    }

    function test_anEmptyKey() {
        const rows = list(["", "b"]).rows;
        compare(texts(rows), ["text of ", "text of b"]);
        const row = rows.itemAt(0);
        row.forceActiveFocus();
        rows.entries = entries(["b", ""]);
        compare(texts(rows), ["text of b", "text of "]);
        compare(rows.itemAt(1), row);
        verify(row.activeFocus);
        rows.entries = entries(["b"]);
        verify(rows.itemAt(0).activeFocus);
    }

    // No key can tell the two entries apart, so each row shows the entry at its place.
    function test_twoEntriesWithOneKeyChangeTheirOrder_data() {
        return [
            {
                tag: "a name",
                id: "same"
            },
            {
                tag: "empty",
                id: ""
            }
        ];
    }
    function test_twoEntriesWithOneKeyChangeTheirOrder(data) {
        const entry = text => ({
                    id: data.id,
                    text
                });
        const rows = list([]).rows;
        rows.entries = [entry("one"), entry("two")];
        compare(texts(rows), ["one", "two"]);
        const row = rows.itemAt(1);
        row.forceActiveFocus();
        rows.entries = [entry("two"), entry("one")];
        compare(texts(rows), ["two", "one"]);
        verify(row.activeFocus);
        rows.entries = [entry("one")];
        compare(texts(rows), ["one"]);
        verify(rows.itemAt(0).activeFocus);
    }

    // The end that a second row gets can be the key of a different entry.
    function test_aKeyThatEndsAsTheOneOfASecondEntry() {
        const rows = list(["a", "a", "a+"]).rows;
        compare(texts(rows), ["text of a", "text of a", "text of a+"]);
        rows.entries = entries(["a+", "a", "a"]);
        compare(texts(rows), ["text of a+", "text of a", "text of a"]);
    }

    function test_theRowAfterTheLostOneGetsTheFocus_data() {
        return [
            {
                tag: "the next row",
                lost: 1,
                left: ["a", "c", "d"],
                next: "c"
            },
            {
                tag: "the next row that stays",
                lost: 1,
                left: ["new", "d", "a"],
                next: "d"
            },
            {
                tag: "the row before the last one",
                lost: 3,
                left: ["a", "b", "c"],
                next: "c"
            }
        ];
    }
    function test_theRowAfterTheLostOneGetsTheFocus(data) {
        const rows = list(["a", "b", "c", "d"]).rows;
        rows.itemAt(data.lost).forceActiveFocus();
        rows.entries = entries(data.left);
        verify(rows.itemAt(data.left.indexOf(data.next)).activeFocus);
    }

    // A user of the keyboard sees where the focus went. A user of the mouse sees no ring, as before.
    function test_theNextRowShowsTheRingOfTheLostOne_data() {
        return [
            {
                tag: "keyboard",
                reason: Qt.TabFocusReason,
                ring: true
            },
            {
                tag: "mouse",
                reason: Qt.MouseFocusReason,
                ring: false
            }
        ];
    }
    function test_theNextRowShowsTheRingOfTheLostOne(data) {
        const rows = list(["a", "b", "c", "d"]).rows;
        rows.itemAt(1).forceActiveFocus(data.reason);
        compare(rows.itemAt(1).visualFocus, data.ring);
        rows.entries = entries(["a", "c", "d"]);
        compare(rows.itemAt(1).key, "c");
        verify(rows.itemAt(1).activeFocus);
        compare(rows.itemAt(1).visualFocus, data.ring);
        // Also when this row goes away next.
        rows.entries = entries(["a", "d"]);
        compare(rows.itemAt(1).visualFocus, data.ring);
    }

    // Changes `rows` while the user is in a different window, and comes back.
    function changeInactive(rows: var, keys: var): void {
        const own = tests.Window.window;
        otherWindow.show();
        otherWindow.requestActivate();
        tryVerify(() => otherWindow.active && !own.activeFocusItem);
        rows.entries = entries(keys);
        otherWindow.close();
        own.requestActivate();
        tryVerify(() => own.active && own.activeFocusItem);
    }

    function test_aChangeInAnInactiveWindow() {
        const plain = list(["a", "b", "c"]).rows;
        plain.itemAt(1).forceActiveFocus(Qt.TabFocusReason);
        changeInactive(plain, ["a", "c"]);
        verify(plain.itemAt(1).activeFocus);
        // Two times in a row, and with no row left. Tab goes on from the place of the list.
        changeInactive(plain, ["a"]);
        verify(plain.itemAt(0).activeFocus);
        changeInactive(plain, []);
        verify(plain.activeFocus);
        const scopes = createTemporaryObject(scopesComponent, tests).rows;
        scopes.entries = entries(["a", "b", "c"]);
        scopes.itemAt(1).control.forceActiveFocus(Qt.TabFocusReason);
        changeInactive(scopes, ["a", "c"]);
        verify(scopes.itemAt(1).control.activeFocus);
        changeInactive(scopes, ["a"]);
        verify(scopes.itemAt(0).control.activeFocus);
    }

    // The control of a scope keeps its `focus` when the user leaves the scope.
    function test_aRowThatTheUserLeftTakesNoFocus() {
        const item = createTemporaryObject(scopesComponent, tests);
        item.rows.entries = entries(["a"]);
        item.rows.itemAt(0).control.forceActiveFocus(Qt.TabFocusReason);
        item.other.field.forceActiveFocus(Qt.TabFocusReason);
        item.rows.entries = [];
        verify(item.other.field.activeFocus);
    }

    // The event loop deletes a row later, and the row can read its entry until then.
    function test_twoChangesInOneTurnLeaveTheEntryOfALostRow() {
        const rows = list(["a", "b", "c"]).rows;
        rows.entries = entries(["b", "c"]);
        rows.entries = entries(["c"]);
        verify(rows.entryOf("a"));
        verify(rows.entryOf("b"));
        tryVerify(() => !rows.entryOf("a") && !rows.entryOf("b"));
        verify(rows.entryOf("c"));
    }

    function test_noRowIsLeft() {
        const item = list(["a"]);
        item.rows.itemAt(0).forceActiveFocus();
        item.rows.entries = [];
        verify(item.rows.activeFocus, "the focus stays at the place of the list");
        keyClick(Qt.Key_Tab);
        verify(item.last.activeFocus);

        item.rows.entries = entries(["a"]);
        item.rows.fallback = item.last;
        item.rows.itemAt(0).forceActiveFocus();
        item.rows.entries = [];
        verify(item.last.activeFocus);
    }

    // A list that shows only with rows is hidden when the last one goes away.
    function test_anEmptyListIsHidden() {
        const item = list(["a"]);
        item.rows.fallback = item.last;
        item.rows.visible = Qt.binding(() => item.rows.count > 0);
        item.rows.itemAt(0).forceActiveFocus();
        item.rows.entries = [];
        verify(!item.rows.visible);
        verify(item.last.activeFocus);
    }

    // The list of a different message has the same keys, and the next key of the user is not for it.
    function test_theListOfADifferentSubject() {
        const item = list([]);
        let message = 1;
        item.rows.subjectOf = () => message;
        item.rows.fallback = item.last;
        item.rows.entries = entries(["open", "delete"]);
        const row = item.rows.itemAt(1);
        row.forceActiveFocus();
        item.rows.entries = entries(["open", "delete"]);
        verify(row.activeFocus);
        message = 2;
        item.rows.entries = entries(["open", "delete"]);
        verify(item.rows.itemAt(1) !== row);
        verify(item.rows.activeFocus);
        keyClick(Qt.Key_Tab);
        verify(item.last.activeFocus);
        verify(!item.rows.activeFocusOnTab);
    }

    function test_theFocusStaysWithTheUser() {
        const item = list(["a", "b"]);
        item.last.forceActiveFocus();
        item.rows.entries = entries(["b"]);
        verify(item.last.activeFocus);
    }

    function test_theControlOfTheNextRowGetsTheFocus() {
        const rows = createTemporaryObject(fieldsComponent, tests).rows;
        rows.entries = entries(["a", "b", "c"]);
        rows.itemAt(0).control.forceActiveFocus();
        rows.entries = entries(["b", "c"]);
        verify(rows.itemAt(0).control.activeFocus);
        // The user writes, and a space must not press the button of a different row.
        rows.itemAt(0).field.forceActiveFocus();
        rows.entries = entries(["c"]);
        verify(rows.activeFocus);
    }
}
