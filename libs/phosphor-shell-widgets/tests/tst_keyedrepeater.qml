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
