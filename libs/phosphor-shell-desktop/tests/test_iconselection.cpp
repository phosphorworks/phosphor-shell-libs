// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellDesktop/IconSelection.h>

#include "desk.h"

#include <QRandomGenerator>
#include <QSet>
#include <QSignalSpy>
#include <QTest>

#include <array>

#include <set>

using namespace Qt::StringLiterals;

/// The selection, and the steps of the keys on the grid.
class TestIconSelection : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void onlyIconsCanBeSelected()
    {
        FilesModel files({"a"_ba, "b"_ba, "c"_ba});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.select({"a"_ba});
        QCOMPARE(selection.count(), 0);
        selection.setPlaces(desk.places.get());
        QSignalSpy changes(&selection, &IconSelection::changed);
        selection.select({"b"_ba, QStringLiteral("a"), "b"_ba, "gone"_ba});
        QCOMPARE(selection.names(), (QByteArrayList{"b"_ba, "a"_ba}));
        QVERIFY(selection.contains(QStringLiteral("b")));
        QCOMPARE(changes.count(), 1);
        selection.select({"b"_ba, "a"_ba});
        QCOMPARE(changes.count(), 1);
        selection.toggle("a"_ba);
        selection.toggle("c"_ba);
        QCOMPARE(selection.names(), (QByteArrayList{"b"_ba, "c"_ba}));
        selection.setCurrent("gone"_ba);
        QVERIFY(!selection.currentForQml().isValid());
        selection.setCurrent("a"_ba);
        QVERIFY(selection.isCurrent("a"_ba));
        selection.selectAll();
        QCOMPARE(selection.count(), 3);
        QCOMPARE(selection.values(QStringLiteral("label")).size(), 3);
        QVERIFY(selection.values(QStringLiteral("label")).contains(QStringLiteral("C")));
        selection.clear();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.isCurrent("a"_ba));
    }

    void theBytesAreTheName()
    {
        FilesModel files({"a\xff"_ba, "a\xfe"_ba});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a\xff"_ba});
        QVERIFY(selection.contains("a\xff"_ba));
        QVERIFY(!selection.contains("a\xfe"_ba));
    }

    void aFileThatGoesLeavesTheSelection()
    {
        FilesModel files({"a"_ba, "b"_ba});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba, "b"_ba});
        selection.setCurrent("a"_ba);
        files.remove("a"_ba);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"b"_ba});
        QVERIFY(selection.current().isEmpty());
        // Another file with the same name is not the selected one.
        files.add("a"_ba);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"b"_ba});
    }

    void aRenameKeepsTheSelection_data()
    {
        QTest::addColumn<int>("order");
        QTest::newRow("the app tells it first") << 0;
        QTest::newRow("the folder shows it first") << 1;
        QTest::newRow("both at once") << 2;
    }
    void aRenameKeepsTheSelection()
    {
        QFETCH(const int, order);
        FilesModel files({"a"_ba, "b"_ba});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba, "b"_ba});
        selection.setCurrent("a"_ba);
        const auto rename = [&] {
            files.remove("a"_ba);
            files.add("z"_ba);
        };
        if (order == 1) {
            rename();
            Desk::settle();
            QCOMPARE(selection.count(), 1);
        }
        desk.places->rename("a"_ba, "z"_ba);
        if (order == 0) {
            Desk::settle();
            QCOMPARE(selection.count(), 2);
        }
        if (order != 1) {
            rename();
        }
        Desk::settle();
        QVERIFY(selection.contains("z"_ba));
        QVERIFY(selection.contains("b"_ba));
        QCOMPARE(selection.count(), 2);
        QCOMPARE(selection.current(), "z"_ba);
    }

    // The app answers after a new file took the old name. Nobody knows then
    // which file is the selected one.
    void aRenameOverAnotherIconLosesTheSelection()
    {
        for (const QByteArray& selected : {"a"_ba, "b"_ba}) {
            FilesModel files({"a"_ba, "b"_ba, "c"_ba});
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.select({selected, "c"_ba});
            selection.setCurrent(selected);
            desk.places->rename("a"_ba, "b"_ba);
            Desk::settle();
            QCOMPARE(selection.names(), QByteArrayList{"c"_ba});
            QVERIFY(selection.current().isEmpty());
            files.remove("a"_ba);
            Desk::settle();
            QCOMPARE(selection.names(), QByteArrayList{"c"_ba});
            QVERIFY(selection.current().isEmpty());
        }
    }

    // The source is faster than the app. The user selects the new file `b`, and
    // then the app tells that the first one has its old name again.
    void aRenameBackAfterANewFile()
    {
        FilesModel files({"a", "c"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        desk.places->rename("a"_ba, "b"_ba);
        files.add("b");
        Desk::settle();
        selection.select({"b"_ba});
        selection.setCurrent("b"_ba);
        QCOMPARE(selection.count(), 1);
        desk.places->rename("b"_ba, "a"_ba);
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // The source showed the new name before the app told it. Then the file goes
    // away, and a file that has this name later is another one.
    void aRenamedFileThatGoesAtOnce()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        files.remove("a");
        files.add("z");
        Desk::settle();
        desk.places->rename("a"_ba, "z"_ba);
        files.remove("z");
        Desk::settle();
        QVERIFY(!desk.places->hasFile("z"));
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // The source is ahead of the app: `a` is `f` now, `e` is `a`, and a new
    // file `e` is there. The user selects it, and then the app tells the two.
    void twoLateRenames()
    {
        FilesModel files({"a", "e"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        files.add("f");
        Desk::settle();
        selection.select({"e"_ba});
        selection.setCurrent("e"_ba);
        desk.places->rename("a"_ba, "f"_ba);
        desk.places->rename("e"_ba, "a"_ba);
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // The source is late, and names are used again. Each icon has the last name
    // of its file, so a selection now goes to this file.
    void aLateSourceShowsTheLastNames()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        desk.places->rename("a"_ba, "f"_ba);
        desk.places->rename("c"_ba, "e"_ba);
        desk.places->rename("f"_ba, "c"_ba);
        Desk::settle();
        QVERIFY(desk.places->hasIcon("c"));
        QVERIFY(!desk.places->hasIcon("f"));
        QVERIFY(!desk.places->hasIcon("a"));
        selection.select({"c"_ba});
        files.remove("a");
        files.add("e");
        files.add("f");
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"c"});
        QCOMPARE(desk.picture().size(), 4U);
    }

    // The file has its first name again and goes away. A new file with the name
    // is another one.
    void aRenameBackOfAFileThatGoes()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        desk.places->rename("a"_ba, "z"_ba);
        desk.places->rename("z"_ba, "a"_ba);
        files.remove("a");
        Desk::settle();
        files.add("a");
        Desk::settle();
        QVERIFY(desk.places->hasIcon("a"));
        QCOMPARE(selection.count(), 0);
    }

    // The source shows neither name for a moment, and the file has its first
    // name again.
    void aRenameBackWhileNoNameIsThere()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        desk.places->rename("a"_ba, "z"_ba);
        files.remove("a");
        Desk::settle();
        desk.places->rename("z"_ba, "a"_ba);
        Desk::settle();
        QVERIFY(desk.places->hasFile("a"));
        files.add("a");
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"a"});
    }

    // The source shows `a` before the app tells the way of the file `b` over
    // `a` to `e`. Then a new file `a` is there.
    void aFileThatIsRenamedOn()
    {
        FilesModel files({"b", "c"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        desk.places->setEntriesComplete(false);
        files.add("e");
        Desk::settle();
        files.remove("b");
        files.add("a");
        Desk::settle();
        desk.places->rename("b"_ba, "a"_ba);
        desk.places->rename("e"_ba, "d"_ba);
        desk.places->rename("a"_ba, "e"_ba);
        desk.places->setEntriesComplete(true);
        Desk::settle();
        QVERIFY(!desk.places->hasIcon("a"));
        QVERIFY(desk.places->hasIcon("e"));
    }

    // The old name is gone from the source, and the new one is not there yet. A
    // new file with the old name is not the renamed one.
    void anOldNameThatWasGone()
    {
        for (const bool isFolderFirst : {false, true}) {
            FilesModel files({"a", "b"});
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.select({"a"_ba});
            if (isFolderFirst) {
                files.remove("a");
                Desk::settle();
            }
            desk.places->rename("a"_ba, "z"_ba);
            Desk::settle();
            if (!isFolderFirst) {
                files.remove("a");
                Desk::settle();
            }
            files.add("a");
            Desk::settle();
            QVERIFY(desk.places->hasIcon("a"));
            QVERIFY(!desk.places->hasIcon("z"));
            QCOMPARE(selection.count(), 0);
            files.add("z");
            Desk::settle();
            QCOMPARE(selection.names(), QByteArrayList{"z"});
            QCOMPARE(desk.picture().size(), 3U);
        }
    }

    // The same with a late timer, and with another rename that uses the old
    // name before the next update.
    void aLateTimerAndAnotherRename()
    {
        for (const bool isToTheOldName : {false, true}) {
            FilesModel files({"a", "b"});
            const Desk desk(&files, {kLaptop});
            desk.places->setPatience(20ms);
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.select({"a"_ba});
            selection.setCurrent("a"_ba);
            files.remove("a");
            desk.places->rename("a"_ba, "z"_ba);
            Desk::settle();
            QTest::qSleep(40);
            if (isToTheOldName) {
                files.remove("b");
                files.add("a");
                desk.places->rename("b"_ba, "a"_ba);
            } else {
                files.add("c");
                desk.places->rename("a"_ba, "c"_ba);
            }
            files.add("z");
            Desk::settle();
            QVERIFY(desk.places->hasIcon("z"));
            QCOMPARE(selection.count(), 0);
            QVERIFY(selection.current().isEmpty());
        }
    }

    // The source shows the renamed file and a new one with its old name. Then
    // the file gets a third name, and the source is late.
    void aNewFileWithTheOldNameOfARenamedOne()
    {
        FilesModel files({"b", "c"});
        const Desk desk(&files, {kLaptop});
        desk.places->rename("c"_ba, "f"_ba);
        files.add("f"); // the new file has the row of the old one
        Desk::settle();
        desk.places->rename("f"_ba, "g"_ba);
        files.remove("f");
        Desk::settle();
        QVERIFY(desk.places->hasIcon("c"));
        QVERIFY(!desk.places->hasIcon("g"));
        files.add("g");
        Desk::settle();
        QCOMPARE(desk.places->iconData("g", "fileName").toByteArray(), "g"_ba);
        QCOMPARE(desk.picture().size(), 3U);
    }

    // The source showed the name between the two before the app told it.
    void aLateSourceAndARenameBack()
    {
        FilesModel files({"b", "f"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"f"_ba});
        files.remove("f");
        files.add("d");
        Desk::settle();
        desk.places->rename("f"_ba, "d"_ba);
        desk.places->rename("d"_ba, "f"_ba);
        Desk::settle();
        Desk::settle();
        QVERIFY(desk.places->hasIcon("f"));
        QVERIFY(!desk.places->hasIcon("d"));
        QCOMPARE(selection.names(), QByteArrayList{"f"});
    }

    // The event loop stands still until the wait is over. Then a new file with
    // the name is there at the same time.
    void aLateTimer()
    {
        for (const bool wasShown : {false, true}) {
            FilesModel files({"a", "b"});
            const Desk desk(&files, {kLaptop});
            desk.places->setPatience(20ms);
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.select({"a"_ba});
            selection.setCurrent("a"_ba);
            if (!wasShown) {
                files.remove("a");
            }
            desk.places->rename("a"_ba, "z"_ba);
            Desk::settle();
            QTest::qSleep(40);
            if (wasShown) {
                files.remove("a");
            }
            files.add("z");
            Desk::settle();
            QVERIFY(desk.places->hasIcon("z"));
            QCOMPARE(selection.count(), 0);
            QVERIFY(selection.current().isEmpty());
        }
    }

    // As below, while the folder loads. The places do not show `h` then.
    void aNameThatWasBesideTheIconWhileTheFolderLoads()
    {
        for (const bool isLate : {false, true}) {
            FilesModel files({"a", "b"});
            const Desk desk(&files, {kLaptop});
            desk.places->setPatience(isLate ? 20ms : 5000ms);
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            desk.places->setEntriesComplete(false);
            files.add("h");
            Desk::settle();
            selection.select({"a"_ba});
            files.remove("a");
            Desk::settle();
            if (isLate) {
                QTest::qWait(40);
            }
            desk.places->rename("a"_ba, "h"_ba);
            desk.places->setEntriesComplete(true);
            Desk::settle();
            QVERIFY(desk.places->hasIcon("h"));
            QCOMPARE(selection.count(), 0);
        }
    }

    // The app tells the rename of an older file `a` late. The selected one was
    // there beside `h`, so it is not that file.
    void aNameThatWasBesideTheIcon()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        files.remove("a");
        files.add("h");
        Desk::settle();
        files.add("a");
        Desk::settle();
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        files.remove("a");
        Desk::settle();
        desk.places->rename("a"_ba, "h"_ba);
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // The app tells both renames after the source showed the last name. No file
    // comes with the name between them any more.
    void aNameThatNeverShows()
    {
        FilesModel files({"a", "c"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        const Spot place = desk.at("a");
        desk.places->rename("a"_ba, "f"_ba);
        files.remove("a");
        files.add("g");
        Desk::settle();
        desk.places->rename("f"_ba, "g"_ba);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"g"});
        QCOMPARE(desk.at("g"), place);
        // A new file has the old name. It is not the one with the name `f`.
        files.add("a");
        Desk::settle();
        QVERIFY(desk.places->hasIcon("a"));
        QVERIFY(!desk.places->hasFile("f"));
        QCOMPARE(selection.names(), QByteArrayList{"g"});
    }

    // A file `a` gets the name `z`, and a new file has the name `a` at once.
    void anOldNameThatIsUsedAgain()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(30ms);
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        files.remove("a");
        files.add("z");
        files.add("a");
        desk.places->rename("a"_ba, "z"_ba);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"z"});
        QCOMPARE(selection.current(), "z");
        QTest::qWait(60);
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        files.remove("a");
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // The row of the old name stays, because a program wrote a new file there.
    void aRenameThatIsOverWithBothNames()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(30ms);
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        const Spot place = desk.at("a");
        desk.places->rename("a"_ba, "z"_ba);
        Desk::settle();
        files.add("z");
        Desk::settle();
        QTRY_COMPARE(desk.picture().size(), 3U);
        QCOMPARE(selection.names(), QByteArrayList{"z"});
        QCOMPARE(desk.at("z"), place);
        selection.setCurrent("z"_ba);
        files.remove("z");
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // The source showed the new name, so a file that has it later is another
    // one. The row of the old name stays here too.
    void aNewFileWithTheNewName()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        desk.places->rename("a"_ba, "z"_ba);
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"z"});
        files.remove("z");
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.count(), 0);
    }

    // The renamed file goes away, and a new file has the old name.
    void aRenameThatNeverShows()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(30ms);
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        desk.places->rename("a"_ba, "z"_ba);
        files.remove("a");
        files.add("a");
        Desk::settle();
        QTRY_VERIFY(desk.picture().contains("a"));
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    void namesThatAreUsedAgainInOnePass_data()
    {
        // Each rename is two letters: from and to.
        QTest::addColumn<QByteArrayList>("renames");
        // The names of the files a, b and c after them.
        QTest::addColumn<QByteArrayList>("names");
        QTest::newRow("shift") << QByteArrayList{"cd", "bc", "ab"} << QByteArrayList{"b", "c", "d"};
        QTest::newRow("swap") << QByteArrayList{"at", "ba", "tb"} << QByteArrayList{"b", "a", "c"};
        QTest::newRow("circle") << QByteArrayList{"at", "ca", "bc", "tb"} << QByteArrayList{"b", "c", "a"};
        QTest::newRow("chain") << QByteArrayList{"ad", "de", "ef"} << QByteArrayList{"f", "b", "c"};
        QTest::newRow("there and back") << QByteArrayList{"ad", "da"} << QByteArrayList{"a", "b", "c"};
    }
    void namesThatAreUsedAgainInOnePass()
    {
        QFETCH(const QByteArrayList, renames);
        QFETCH(const QByteArrayList, names);
        const QByteArrayList before{"a", "b", "c"};
        for (int file = 0; file < 3; ++file) {
            FilesModel files(before);
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.select({before[file]});
            selection.setCurrent(before[file]);
            MonitorIconsModel* const model = desk.places->iconsOn(kLaptopName);
            QSignalSpy removed(model, &QAbstractItemModel::rowsRemoved);
            const int row = model->rowOf(before[file]);
            for (const QByteArray& rename : renames) {
                desk.places->rename(rename.first(1), rename.last(1));
            }
            for (const QByteArray& name : before) {
                if (!names.contains(name)) {
                    files.remove(name);
                }
            }
            for (const QByteArray& name : names) {
                if (!before.contains(name)) {
                    files.add(name);
                }
            }
            Desk::settle();
            QCOMPARE(selection.names(), QByteArrayList{names[file]});
            QCOMPARE(selection.current(), names[file]);
            // The field of a rename is on the row, so it stays with its file.
            QCOMPARE(model->rowOf(names[file]), row);
            QCOMPARE(removed.count(), 0);
        }
    }

    void theSourceShowsNeitherName()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        desk.places->rename("a"_ba, "z"_ba);
        Desk::settle();
        files.remove("a");
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"z"});
        QCOMPARE(selection.current(), "z");
        // The old name goes away before the app tells the new one.
        files.remove("z");
        Desk::settle();
        desk.places->rename("z"_ba, "y"_ba);
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        files.add("y");
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"y"});
        QCOMPARE(selection.current(), "y");
    }

    void aNewFileWithNoCell()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {resized(kLaptop, 1, 1)});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        QCOMPARE(selection.count(), 1);
        files.remove("a");
        Desk::settle();
        files.add("a");
        Desk::settle();
        QCOMPARE(desk.places->rest(), QByteArrayList{"a"});
        files.remove("b");
        Desk::settle();
        QVERIFY(desk.places->hasIcon("a"));
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // A new file has the name of one that went away, and gets another name.
    void aRenameOfANewFile()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        files.remove("a");
        Desk::settle();
        files.add("a");
        Desk::settle();
        desk.places->rename("a"_ba, "z"_ba);
        files.remove("a");
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // The name of a selected file goes to another file.
    void aFileTakesTheNameOfASelectedOne()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"b"_ba});
        selection.setCurrent("b"_ba);
        files.remove("b");
        Desk::settle();
        desk.places->rename("a"_ba, "b"_ba);
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        desk.places->rename("b"_ba, "c"_ba);
        files.remove("a");
        files.add("c");
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    void aStandInWhileTheModelsChange()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop, kScreen});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        connect(desk.places->iconsOn(kLaptopName), &QAbstractItemModel::rowsRemoved, &selection, [&selection] {
            selection.standIn("b"_ba);
        });
        QVERIFY(desk.move({"a"_ba}, kScreenName, 3, 3));
        QCOMPARE(selection.names(), QByteArrayList{"a"});
        QCOMPARE(selection.current(), "a");
        // The current icon is on the other monitor, so this is a choice.
        selection.standIn("b"_ba);
        QCOMPARE(selection.current(), "b");
    }

    void aFolderThatLoadsAgain()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"b"_ba, "a"_ba});
        selection.setCurrent("a"_ba);
        desk.places->setEntriesComplete(false);
        files.replaceAll({});
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        // The file "b" goes away in the meantime.
        files.replaceAll({"a", "c"});
        desk.places->setEntriesComplete(true);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"a"});
        QCOMPARE(selection.current(), "a");
    }

    // The source shows a new file while it loads, and the places wait with it.
    void aRenameOfANewFileWhileTheFolderLoads_data()
    {
        QTest::addColumn<bool>("isFolderFirst");
        QTest::newRow("the app tells it first") << false;
        QTest::newRow("the folder shows it first") << true;
    }
    void aRenameOfANewFileWhileTheFolderLoads()
    {
        QFETCH(const bool, isFolderFirst);
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        files.remove("a");
        Desk::settle();
        desk.places->setEntriesComplete(false);
        files.add("a");
        Desk::settle();
        QVERIFY(!desk.places->hasIcon("a"));
        QVERIFY(desk.places->hasFile("a"));
        files.remove("a");
        files.add("z");
        if (isFolderFirst) {
            Desk::settle();
        }
        desk.places->rename("a"_ba, "z"_ba);
        desk.places->setEntriesComplete(true);
        Desk::settle();
        QVERIFY(desk.places->hasIcon("z"));
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // While the folder loads, the icon of a file that went away stays. A file
    // that gets its name has this icon at once.
    void aRenameToANameThatWentWhileTheFolderLoads()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        desk.places->setEntriesComplete(false);
        files.remove("b");
        Desk::settle();
        desk.places->rename("a"_ba, "b"_ba);
        Desk::settle();
        QVERIFY(!desk.places->hasIcon("a"));
        QVERIFY(desk.places->hasIcon("b"));
    }

    // The file whose name is taken goes first. Nothing waits for its name.
    void aReplacedFileThatGoesFirst()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        desk.places->rename("a"_ba, "b"_ba);
        files.remove("b");
        Desk::settle();
        QVERIFY(!desk.places->hasFile("b"));
        QVERIFY(desk.places->hasIcon("a"));
    }

    // Nobody knows what happened to a name that was away for a long time.
    void aRenameAfterALongTime()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(5ms);
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        desk.places->setEntriesComplete(false);
        files.remove("a");
        Desk::settle();
        QTest::qWait(20);
        files.add("c");
        Desk::settle();
        desk.places->rename("a"_ba, "z"_ba);
        files.add("z");
        desk.places->setEntriesComplete(true);
        Desk::settle();
        QVERIFY(desk.places->hasIcon("z"));
        QCOMPARE(selection.count(), 0);
    }

    // The current icon is there again, so its stand-in is over.
    void anOldStandInDoesNotComeBack()
    {
        for (const int action : {0, 1, 2, 3}) {
            FilesModel files({"a", "b", "c"});
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.setCurrent("a"_ba);
            desk.places->rename("a"_ba, "z"_ba);
            files.remove("a");
            Desk::settle();
            selection.standIn("b"_ba);
            QCOMPARE(selection.current(), "b"_ba);
            files.add("z");
            Desk::settle();
            QCOMPARE(selection.current(), "z"_ba);
            if (action == 0) {
                selection.selectAll();
            } else if (action == 1) {
                selection.toggle("z"_ba);
            } else if (action == 2) {
                selection.clear();
            } else {
                files.remove("z");
                Desk::settle();
            }
            QCOMPARE(selection.current(), action == 3 ? QByteArray() : "z"_ba);
        }
    }

    // `a` is `f` now and `c` is `a`, and the source shows it later.
    void aShiftWithALateSource()
    {
        for (const bool isInTwoPasses : {false, true}) {
            FilesModel files({"a", "b", "c"});
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.select({"a"_ba, "c"_ba});
            const Spot first = desk.at("a");
            const Spot last = desk.at("c");
            desk.places->rename("a"_ba, "f"_ba);
            if (isInTwoPasses) {
                Desk::settle();
            }
            desk.places->rename("c"_ba, "a"_ba);
            Desk::settle();
            files.remove("c");
            files.remove("a");
            files.add("a");
            files.add("f");
            Desk::settle();
            // After an update that still shows `a`, nobody knows whether that is
            // a new file, so the one that takes the name leaves the selection.
            QCOMPARE(selection.names(), isInTwoPasses ? QByteArrayList{"f"} : (QByteArrayList{"f", "a"}));
            QCOMPARE(desk.at("f"), first);
            QCOMPARE(desk.at("a"), last);
        }
    }

    // The renamed file goes before the source shows it, and a new file has the
    // old name in another row.
    void aNewFileInAnotherRow()
    {
        FilesModel files({"a", "c"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"c"_ba});
        desk.places->rename("c"_ba, "f"_ba);
        files.remove("c");
        files.add("c");
        Desk::settle();
        QVERIFY(desk.places->hasIcon("c"));
        QVERIFY(!desk.places->hasIcon("f"));
        QCOMPARE(selection.count(), 0);
    }

    // A slot gives other places while the selection takes new ones.
    void otherPlacesInASlot()
    {
        FilesModel files({"a", "b"});
        const Desk first(&files, {kLaptop});
        const Desk second(&files, {kLaptop});
        const Desk third(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(first.places.get());
        selection.select({"a"_ba});
        const auto once = static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection);
        connect(
            &selection, &IconSelection::changed, &selection,
            [&] {
                selection.setPlaces(third.places.get());
            },
            once);
        selection.setPlaces(second.places.get());
        QCOMPARE(selection.places(), third.places.get());
        selection.select({"b"_ba});
        second.places->rename("b"_ba, "q"_ba);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"b"});
    }

    // The same name in another folder is another file.
    void anotherSourceHasOtherFiles()
    {
        FilesModel files({"a", "b"});
        FilesModel others({"a", "b"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        desk.places->setSource(&others);
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    void aLateRenameDoesNotUndoANewSelection()
    {
        FilesModel files({"a"_ba, "b"_ba});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        files.remove("a"_ba);
        files.add("z"_ba);
        Desk::settle();
        selection.select({"b"_ba});
        selection.setCurrent("b"_ba);
        desk.places->rename("a"_ba, "z"_ba);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"b"_ba});
        QCOMPARE(selection.current(), "b"_ba);
    }

    void twoRenamesAreFollowed()
    {
        FilesModel files({"a"_ba});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        desk.places->rename("a"_ba, "b"_ba);
        desk.places->rename("b"_ba, "c"_ba);
        files.remove("a"_ba);
        files.add("c"_ba);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"c"_ba});
    }

    // The view of the icon stays, with its field and its focus.
    void aRenameKeepsTheRow()
    {
        FilesModel files({"a"_ba, "b"_ba});
        const Desk desk(&files, {kLaptop});
        MonitorIconsModel* const model = desk.places->iconsOn(kLaptopName);
        QSignalSpy removed(model, &QAbstractItemModel::rowsRemoved);
        QSignalSpy inserted(model, &QAbstractItemModel::rowsInserted);
        const int row = model->rowOf("a"_ba);
        desk.places->rename("a"_ba, "z"_ba);
        Desk::settle();
        files.remove("a"_ba);
        files.add("z"_ba);
        Desk::settle();
        QCOMPARE(model->rowOf("z"_ba), row);
        QCOMPARE(model->index(row).data(FilesModel::LabelRole).toString(), QStringLiteral("Z"));
        QCOMPARE(removed.count() + inserted.count(), 0);
    }

    void anotherMonitorKeepsTheSelection()
    {
        FilesModel files({"a"_ba, "b"_ba});
        const Desk desk(&files, {kLaptop, kScreen});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        QSignalSpy changes(&selection, &IconSelection::changed);
        QVERIFY(desk.move({"a"_ba}, kScreenName, 3, 3));
        QCOMPARE(desk.at("a"_ba).monitor, kScreenName);
        desk.setMonitors({kLaptop});
        QCOMPARE(desk.at("a"_ba).monitor, kLaptopName);
        QCOMPARE(selection.names(), QByteArrayList{"a"_ba});
        QCOMPARE(selection.current(), "a"_ba);
        QCOMPARE(changes.count(), 0);
    }

    void aRenameKeepsTheOrder()
    {
        for (const bool isFolderFirst : {false, true}) {
            FilesModel files({"a", "b", "c"});
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.select({"a"_ba, "b"_ba, "c"_ba});
            if (isFolderFirst) {
                files.remove("b");
                files.add("z");
                Desk::settle();
            }
            desk.places->rename("b"_ba, "z"_ba);
            Desk::settle();
            QCOMPARE(selection.names(), (QByteArrayList{"a", "z", "c"}));
        }
    }

    // With an id, the new name is selected only when the source shows this file.
    void aRenameWithAnId()
    {
        FilesModel files({"a", "b"});
        files.setIds({{"a", "1"}, {"b", "2"}, {"z", "9"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba, "b"_ba});
        selection.setCurrent("a"_ba);
        desk.places->rename("a"_ba, "z"_ba, u"1"_s);
        Desk::settle();
        // The row still has the old name. The keys stay on this icon.
        QCOMPARE(selection.names(), QByteArrayList{"b"});
        QCOMPARE(selection.current(), "z"_ba);
        files.remove("a");
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"b"});
        QVERIFY(selection.current().isEmpty());
        // The source was from before the rename.
        files.setIds({{"b", "2"}, {"z", "1"}});
        files.remove("z");
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.names(), (QByteArrayList{"z", "b"}));
        QCOMPARE(selection.current(), "z"_ba);
        // From now on, the name counts: a program saves the file as a new one.
        files.setIds({{"b", "2"}, {"z", "3"}});
        files.remove("z");
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.names(), (QByteArrayList{"z", "b"}));
        QCOMPARE(selection.current(), "z"_ba);
    }

    // The icon has its new name, and the source shows the old one. The user means the file of this icon. Another file
    // can have the new name when the source shows it.
    void aChoiceBeforeTheSourceShowsTheName_data()
    {
        QTest::addColumn<int>("way");
        QTest::addColumn<bool>("isTheFile");
        QTest::addColumn<bool>("isOneStep");
        const QList<const char*> ways{"select", "add", "toggle", "all", "current", "standIn", "select and add"};
        for (int way = 0; way < ways.size(); ++way) {
            for (const bool isFile : {true, false}) {
                for (const bool isOne : {true, false}) {
                    QTest::addRow("%s, %s file, %s", ways[way], isFile ? "the" : "another", isOne ? "one step" : "two")
                        << way << isFile << isOne;
                }
            }
        }
    }
    void aChoiceBeforeTheSourceShowsTheName()
    {
        QFETCH(const int, way);
        QFETCH(const bool, isTheFile);
        QFETCH(const bool, isOneStep);
        FilesModel files({"a", "b", "c", "d"});
        files.setIds({{"a", "1"}, {"b", "2"}, {"c", "3"}, {"d", "4"}, {"y", "2"}, {"z", isTheFile ? "1" : "9"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        if (way == 5) {
            selection.setCurrent("d"_ba);
            files.remove("d");
            Desk::settle();
        }
        desk.places->rename("a"_ba, "z"_ba, u"1"_s);
        desk.places->rename("b"_ba, "y"_ba, u"2"_s);
        Desk::settle();
        switch (way) {
        case 0:
            selection.select({"z"_ba, "y"_ba});
            break;
        case 1:
            selection.add("z"_ba);
            selection.add("y"_ba);
            break;
        case 2:
            selection.toggle("z"_ba);
            selection.toggle("y"_ba);
            break;
        case 3:
            selection.selectAll();
            break;
        case 4:
            selection.setCurrent("z"_ba);
            break;
        case 5:
            selection.standIn("z"_ba);
            break;
        default:
            selection.select({"z"_ba});
            selection.setCurrent("z"_ba);
            selection.add("c"_ba);
        }
        const bool isCurrent = way >= 4;
        const bool isSelected = way < 4 || way == 6;
        QCOMPARE(selection.contains("z"_ba), isSelected);
        QCOMPARE(selection.isCurrent("z"_ba), isCurrent);
        const bool hasOther = selection.contains("y"_ba);
        // A picture of the places with the old names changes nothing.
        desk.setMonitors({resized(kLaptop, 9, 5)});
        QCOMPARE(selection.contains("z"_ba), isSelected);
        QCOMPARE(selection.isCurrent("z"_ba), isCurrent);
        for (const char* const name : {"a", "b"}) {
            files.remove(name);
        }
        if (!isOneStep) {
            Desk::settle();
        }
        files.add("z");
        files.add("y");
        Desk::settle();
        QVERIFY(desk.places->hasIcon("z"));
        QCOMPARE(selection.contains("z"_ba), isSelected && isTheFile);
        QCOMPARE(selection.isCurrent("z"_ba), isCurrent && isTheFile);
        QCOMPARE(selection.contains("y"_ba), hasOther);
        // The keys do not go to the other file, which is in the same place.
        if (isCurrent && !isTheFile) {
            selection.standIn("z"_ba);
            QVERIFY(selection.current().isEmpty());
        }
        // From now on, the name counts for the one that stays. The selection has lost the other one, and the keys can
        // go back to the renamed file.
        files.setIds({{"c", "3"}, {"y", "2"}, {"z", isTheFile ? "7" : "1"}});
        files.remove("z");
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.contains("z"_ba), isSelected && isTheFile);
        QCOMPARE(selection.isCurrent("z"_ba), isCurrent);
    }

    // The source is late and still shows the old file at a name that is the one of another file on the disk. An action
    // with the name would reach that file, so nobody can choose the icon until the source follows.
    void aChoiceOfTheFileThatLosesItsName_data()
    {
        using Names = QHash<QByteArray, QByteArray>;
        using Renames = QList<std::array<QByteArray, 3>>;
        QTest::addColumn<Names>("before");
        QTest::addColumn<Renames>("renames");
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<Names>("after");
        const Names two{{"a", "1"}, {"b", "2"}};
        QTest::newRow("a shift") << two << Renames{{"b", "c", "2"}, {"a", "b", "1"}} << "b"_ba
                                 << Names{{"b", "1"}, {"c", "2"}};
        QTest::newRow("another shift") << Names{{"a", "1"}, {"c", "3"}} << Renames{{"a", "f", "1"}, {"c", "a", "3"}}
                                       << "a"_ba << Names{{"a", "3"}, {"f", "1"}};
        QTest::newRow("an exchange") << two << Renames{{"a", "t", "1"}, {"b", "a", "2"}, {"t", "b", "1"}} << "a"_ba
                                     << Names{{"a", "2"}, {"b", "1"}};
        QTest::newRow("a replaced file") << two << Renames{{"a", "b", "1"}} << "b"_ba << Names{{"b", "1"}};
        QTest::newRow("the old name") << two << Renames{{"a", "b", "1"}} << "a"_ba << Names{{"b", "1"}};
        const Names four{{"a", "1"}, {"b", "2"}, {"d", "4"}};
        const Names after{{"a", "9"}, {"c", "1"}};
        QTest::newRow("two renames of one file") << two << Renames{{"a", "b", "1"}, {"b", "c", "1"}} << "a"_ba << after;
        QTest::newRow("the second one has no id") << two << Renames{{"a", "b", "1"}, {"b", "c", ""}} << "a"_ba << after;
        QTest::newRow("another file gets the new name")
            << four << Renames{{"a", "b", "1"}, {"d", "b", "4"}} << "a"_ba << Names{{"a", "9"}, {"b", "4"}};
        QTest::newRow("a file that comes back to its row")
            << Names{{"a", "1"}, {"c", "3"}} << Renames{{"a", "b", "1"}, {"c", "a", "3"}, {"a", "d", "3"}} << "c"_ba
            << Names{{"b", "1"}, {"c", "9"}, {"d", "3"}};
        QTest::newRow("the name goes first")
            << two << Renames{{"a", "b", "1"}, {}} << "a"_ba << Names{{"a", "9"}, {"b", "1"}};
        QTest::newRow("a new file with the old name")
            << two << Renames{{"a", "b", "1"}} << "a"_ba << Names{{"a", "9"}, {"b", "1"}};
    }
    void aChoiceOfTheFileThatLosesItsName()
    {
        using Names = QHash<QByteArray, QByteArray>;
        using Renames = QList<std::array<QByteArray, 3>>;
        QFETCH(const Names, before);
        QFETCH(const Renames, renames);
        QFETCH(const QByteArray, name);
        QFETCH(const Names, after);
        for (const bool isLoadedAgain : {false, true}) {
            FilesModel files(before.keys());
            files.setIds(before);
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            for (const auto& [from, to, id] : renames) {
                if (from.isEmpty()) {
                    files.remove("b"); // an older picture of the folder
                } else {
                    desk.places->rename(from, to, id);
                }
                Desk::settle();
            }
            QVERIFY(desk.places->hasIcon(name));
            const auto tryAll = [&selection, &name] {
                selection.select({name});
                selection.add(name);
                selection.toggle(name);
                selection.selectAll();
                selection.setCurrent(name);
                selection.standIn(name);
            };
            tryAll();
            QVERIFY(!selection.contains(name));
            QVERIFY(!selection.isCurrent(name));
            // The source changes for something else first.
            desk.setMonitors({resized(kLaptop, 9, 5)});
            tryAll();
            QVERIFY(!selection.contains(name));
            QVERIFY(!selection.isCurrent(name));
            files.setIds(after);
            if (isLoadedAgain) {
                files.replaceAll(after.keys());
            } else {
                for (const QByteArrayList shown = files.names(); const QByteArray& old : shown) {
                    files.remove(old);
                }
                for (const QByteArray& now : after.keys()) {
                    files.add(now);
                }
            }
            Desk::settle();
            QVERIFY(!selection.contains(name));
            QVERIFY(!selection.isCurrent(name));
            if (after.contains(name)) {
                selection.select({name});
                selection.setCurrent(name);
                QCOMPARE(selection.names(), QByteArrayList{name});
                QCOMPARE(selection.current(), name);
            }
        }
    }

    // Another program renames the file and puts another one at an old name. The icon then has the row of that one.
    void aChoiceOfARowThatNoRenameExplains()
    {
        FilesModel files({"d", "e"});
        files.setIds({{"d", "1"}, {"e", "2"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        desk.places->rename("d"_ba, "g"_ba, u"1"_s);
        desk.places->rename("g"_ba, "f"_ba, u"1"_s);
        Desk::settle();
        desk.places->rename("h"_ba, "c"_ba, u"1"_s); // the other program renamed f to h
        files.setIds({{"c", "1"}, {"g", "2"}, {"f", "3"}});
        files.remove("d");
        files.remove("e");
        files.add("c");
        files.add("g");
        Desk::settle();
        QCOMPARE(desk.places->iconData("f"_ba, "fileName").toByteArray(), "g"_ba);
        selection.select({"c"_ba});
        QCOMPARE(selection.names(), QByteArrayList{"c"});
        selection.select({"f"_ba});
        QVERIFY(selection.names().isEmpty());
        files.add("f");
        Desk::settle();
        QVERIFY(selection.names().isEmpty());
    }

    // The folder was read during the rename, so the file has two rows for a moment.
    void aChoiceOfTheOldRowBesideTheNewOne()
    {
        for (const bool isReplaced : {false, true}) {
            FilesModel files(isReplaced ? QByteArrayList{"a", "b"} : QByteArrayList{"a"});
            files.setIds({{"a", "1"}, {"b", "2"}});
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            files.setIds({{"a", "1"}, {"b", "1"}});
            if (isReplaced) {
                files.remove("b");
            }
            files.add("b");
            Desk::settle();
            desk.places->rename("a"_ba, "b"_ba, u"1"_s);
            Desk::settle();
            if (desk.places->hasIcon("a"_ba)) {
                selection.select({"a"_ba});
                QVERIFY(selection.names().isEmpty());
            }
            files.setIds({{"b", "1"}});
            files.remove("a");
            Desk::settle();
            selection.select({"b"_ba});
            QCOMPARE(selection.names(), QByteArrayList{"b"});
        }
    }

    // The source has shown the rename. After that, a program saves the file as a new one, and the name counts again.
    void aChoiceOfASavedFileAfterItsRename()
    {
        FilesModel files({"a"});
        files.setIds({{"a", "1"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        desk.places->rename("a"_ba, "b"_ba, u"1"_s);
        files.setIds({{"b", "1"}});
        files.remove("a");
        files.add("b");
        Desk::settle();
        files.setIds({{"b", "3"}});
        files.remove("b");
        files.add("b");
        Desk::settle();
        selection.select({"b"_ba});
        QCOMPARE(selection.names(), QByteArrayList{"b"});
    }

    // The renamed files with the ring do not come. After the wait too, the ring does not go to the files that have
    // their names.
    void theRingAfterARenameThatWaitsForTooLong()
    {
        FilesModel files({"a", "b"});
        files.setIds({{"a", "1"}, {"b", "2"}});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(100ms);
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.setCurrent("a"_ba);
        const auto replace = [&files, &desk](const QByteArray& from, const QByteArray& to, const QString& id) {
            desk.places->rename(from, to, id);
            files.remove(from);
            files.add(to);
            Desk::settle();
        };
        files.setIds({{"b", "2"}, {"y", "8"}, {"z", "9"}});
        replace("a"_ba, "z"_ba, u"1"_s);
        selection.standIn("b"_ba);
        QCOMPARE(selection.current(), "b"_ba);
        replace("b"_ba, "y"_ba, u"2"_s);
        QVERIFY(selection.current().isEmpty());
        QTest::qWait(150);
        selection.standIn("z"_ba);
        QVERIFY(selection.current().isEmpty());
        selection.standIn("y"_ba);
        QVERIFY(selection.current().isEmpty());
    }

    // Two links of one file have the same id. The one that keeps its name stays selected, but a new choice of it must
    // wait for the source.
    void aRenameOfOneOfTwoLinks()
    {
        FilesModel files({"a", "b", "c"});
        files.setIds({{"a", "1"}, {"b", "1"}, {"c", "3"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba, "b"_ba});
        desk.places->rename("a"_ba, "z"_ba, u"1"_s);
        Desk::settle();
        selection.add("c"_ba);
        QVERIFY(selection.contains("b"_ba));
        QVERIFY(selection.contains("c"_ba));
        selection.select({"b"_ba});
        QVERIFY(selection.names().isEmpty());
    }

    // The app does not know the id at the second rename.
    void aChoiceAfterARenameWithNoId()
    {
        FilesModel files({"a"});
        files.setIds({{"a", "1"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        desk.places->rename("a"_ba, "b"_ba, u"1"_s);
        desk.places->rename("b"_ba, "c"_ba, QString());
        Desk::settle();
        files.setIds({{"c", "1"}});
        files.remove("a");
        files.add("c");
        Desk::settle();
        selection.select({"c"_ba});
        QCOMPARE(selection.names(), QByteArrayList{"c"});
    }

    // Two renames give the file its old name back. The icon is the right one then.
    void aChoiceAfterARenameBack()
    {
        FilesModel files({"a", "b"});
        files.setIds({{"a", "1"}, {"b", "2"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        for (const bool isSettled : {false, true}) {
            desk.places->rename("a"_ba, "z"_ba, u"1"_s);
            if (isSettled) {
                Desk::settle();
            }
            desk.places->rename("z"_ba, "a"_ba, u"1"_s);
            Desk::settle();
            selection.selectAll();
            QCOMPARE(selection.names(), (QByteArrayList{"a", "b"}));
        }
    }

    // A new file has the old name before the source shows the renamed one, and the icon is on its row. Nobody knows
    // which of the two the user means.
    void aChoiceOfARowWithAnotherFile()
    {
        FilesModel files({"a", "b"});
        files.setIds({{"a", "1"}, {"b", "2"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        desk.places->rename("a"_ba, "z"_ba, u"1"_s);
        Desk::settle();
        files.setIds({{"a", "5"}, {"b", "2"}});
        Desk::settle();
        QVERIFY(desk.places->hasIcon("z"));
        selection.selectAll();
        selection.setCurrent("z"_ba);
        QCOMPARE(selection.names(), QByteArrayList{"b"});
        QVERIFY(selection.current().isEmpty());
    }

    // The user adds an icon before the places take the last change of the source. The others stay the files that they
    // were.
    void aSecondChoiceInTheSameMoment()
    {
        for (const bool isToggle : {false, true}) {
            FilesModel files({"a", "b"});
            files.setIds({{"a", "1"}, {"b", "2"}});
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            desk.places->rename("a"_ba, "z"_ba, u"1"_s);
            Desk::settle();
            selection.select({"z"_ba});
            files.setIds({{"b", "2"}, {"z", "9"}});
            files.remove("a");
            files.add("z");
            if (isToggle) {
                selection.toggle("b"_ba);
            } else {
                selection.add("b"_ba);
            }
            Desk::settle();
            QCOMPARE(selection.names(), QByteArrayList{"b"});
        }
    }

    // The renamed file never comes. After some time the name counts again, and a program can save the file.
    void aRenameThatWaitsForTooLong()
    {
        FilesModel files({"a", "b"});
        files.setIds({{"a", "1"}, {"b", "2"}});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(20ms);
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        desk.places->rename("a"_ba, "b"_ba, u"1"_s);
        Desk::settle();
        QTest::qWait(40);
        selection.select({"b"_ba});
        QCOMPARE(selection.names(), QByteArrayList{"b"});
        files.setIds({{"a", "1"}, {"b", "3"}});
        files.remove("b");
        files.add("b");
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"b"});
    }

    // The source shows the new name with another file. Nobody knows if the source is late, so the user can choose this
    // file only after some time.
    void aChoiceOfTheFileThatTookTheName()
    {
        FilesModel files({"a", "b"});
        files.setIds({{"a", "1"}, {"b", "2"}, {"z", "9"}});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(100ms);
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        desk.places->rename("a"_ba, "z"_ba, u"1"_s);
        files.remove("a");
        files.add("z");
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        selection.select({"z"_ba});
        selection.setCurrent("z"_ba);
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
        QTest::qWait(150);
        selection.select({"z"_ba});
        selection.setCurrent("z"_ba);
        desk.setMonitors({resized(kLaptop, 9, 5)});
        QCOMPARE(selection.names(), QByteArrayList{"z"});
        QCOMPARE(selection.current(), "z"_ba);
    }

    // Both names have an icon. Nobody knows which file the user saw, with an id
    // too, so the selection loses it.
    void aRenameWithAnIdOverAnotherIcon()
    {
        FilesModel files({"a", "b", "c"});
        files.setIds({{"a", "1"}, {"b", "2"}, {"c", "3"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba, "c"_ba});
        desk.places->rename("a"_ba, "b"_ba, u"1"_s);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"c"});
        files.setIds({{"b", "1"}, {"c", "3"}});
        files.remove("a");
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"c"});
        QCOMPARE(desk.picture().size(), 2U);
    }

    // The app is late: `e` is `a` already, and the user selected the new file
    // `e`. The selection does not go to the renamed file.
    void aLateRenameWithAnId()
    {
        FilesModel files({"c", "e"});
        files.setIds({{"c", "1"}, {"e", "2"}});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        files.setIds({{"a", "2"}, {"c", "1"}, {"e", "3"}});
        files.add("a");
        Desk::settle();
        selection.select({"c"_ba, "e"_ba});
        selection.setCurrent("e"_ba);
        desk.places->rename("e"_ba, "a"_ba, u"2"_s);
        Desk::settle();
        QCOMPARE(selection.names(), QByteArrayList{"c"});
        QVERIFY(selection.current().isEmpty());
    }

    // The selection waits for a file that never came to its name. The file that
    // has the name gets another one, and the selection does not follow it.
    void aRenameOfAnotherFileThanTheOneThatWaits()
    {
        for (const QString& id : {u"9"_s, QString()}) {
            FilesModel files({"a", "b"});
            files.setIds({{"a", "1"}, {"b", "2"}, {"x", "9"}, {"y", "9"}});
            const Desk desk(&files, {kLaptop});
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.select({"a"_ba, "b"_ba});
            selection.setCurrent("a"_ba);
            desk.places->rename("a"_ba, "x"_ba, u"1"_s);
            files.remove("a");
            files.add("x");
            Desk::settle();
            QCOMPARE(selection.names(), QByteArrayList{"b"});
            desk.places->rename("x"_ba, "y"_ba, id);
            files.remove("x");
            files.add("y");
            Desk::settle();
            QVERIFY(desk.places->hasIcon("y"));
            QCOMPARE(selection.names(), QByteArrayList{"b"});
            QVERIFY(selection.current().isEmpty());
        }
    }

    // The row gets its old name back. The file with this name can be a new one,
    // so the selection does not follow.
    void aRenameThatDoesNotCome()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(50ms);
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba, "b"_ba});
        selection.setCurrent("a"_ba);
        MonitorIconsModel* const model = desk.places->iconsOn(kLaptopName);
        const int row = model->rowOf("a"_ba);
        QSignalSpy removed(model, &QAbstractItemModel::rowsRemoved);
        QSignalSpy renames(desk.places.get(), &DesktopPlaces::renamed);
        desk.places->rename("a"_ba, "z"_ba);
        Desk::settle();
        QTRY_COMPARE(model->rowOf("a"_ba), row);
        QCOMPARE(renames.count(), 1);
        QCOMPARE(selection.names(), QByteArrayList{"b"});
        QVERIFY(selection.current().isEmpty());
        QCOMPARE(removed.count(), 0);
    }

    void aNameWaitsOnlyForAShortTime()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(20ms);
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"a"_ba});
        selection.setCurrent("a"_ba);
        files.remove("a");
        files.add("z");
        Desk::settle();
        QTest::qWait(40);
        desk.places->rename("a"_ba, "z"_ba);
        Desk::settle();
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
    }

    // The files are there all the time.
    void noMonitorForAMoment()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select({"c"_ba, "a"_ba, "b"_ba});
        selection.setCurrent("a"_ba);
        desk.setMonitors({});
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.current().isEmpty());
        files.remove("b");
        Desk::settle();
        desk.setMonitors({kLaptop});
        QCOMPARE(selection.names(), (QByteArrayList{"c", "a"}));
        QCOMPARE(selection.current(), "a");
        // A new name in the meantime.
        desk.setMonitors({});
        desk.places->rename("a"_ba, "z"_ba);
        Desk::settle();
        files.remove("a");
        files.add("z");
        Desk::settle();
        desk.setMonitors({kLaptop});
        QCOMPARE(selection.names(), (QByteArrayList{"c", "z"}));
        QCOMPARE(selection.current(), "z");
        // A new selection counts, and not the one from before.
        desk.setMonitors({});
        selection.clear();
        desk.setMonitors({kLaptop});
        QCOMPARE(selection.count(), 0);
    }

    void manyIconsComeBackInTheirOrder()
    {
        QByteArrayList names;
        for (int i = 0; i < 18; ++i) {
            names.append(QByteArray::number(i * 7 % 18));
        }
        FilesModel files(names);
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        selection.select(QVariantList(names.begin(), names.end()));
        // Two steps: most icons go first, and the others after them.
        desk.setMonitors({resized(kLaptop, 2, 2)});
        QCOMPARE(selection.count(), 4);
        desk.setMonitors({});
        desk.setMonitors({kLaptop});
        QCOMPARE(selection.names(), names);
    }

    // The user works with the stand-in, or the wait is over. Then it is a
    // current icon as each other one.
    void aStandInBecomesTheCurrentIcon()
    {
        for (const bool isLate : {false, true}) {
            FilesModel files({"a", "b"});
            const Desk desk(&files, {kLaptop});
            desk.places->setPatience(isLate ? 20ms : 5000ms);
            IconSelection selection;
            selection.setPlaces(desk.places.get());
            selection.setCurrent("a"_ba);
            files.remove("a");
            Desk::settle();
            selection.standIn("b"_ba);
            if (isLate) {
                QTest::qWait(40);
                desk.setMonitors({});
                desk.setMonitors({kLaptop});
            } else {
                selection.toggle("b"_ba);
                files.add("z");
                desk.places->rename("a"_ba, "z"_ba);
                Desk::settle();
            }
            QCOMPARE(selection.current(), "b");
        }
    }

    void aStandInIsNotAChoice()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        IconSelection selection;
        selection.setPlaces(desk.places.get());
        for (const bool userMoves : {false, true}) {
            selection.setCurrent("a"_ba);
            files.remove("a");
            files.add("z");
            Desk::settle();
            selection.standIn("b"_ba);
            QCOMPARE(selection.current(), "b");
            if (userMoves) {
                selection.setCurrent("c"_ba);
            }
            desk.places->rename("a"_ba, "z"_ba);
            Desk::settle();
            QCOMPARE(selection.current(), userMoves ? "c"_ba : "z"_ba);
            files.remove("z");
            files.add("a");
            Desk::settle();
        }
    }

    void theSelectionOutlivesThePlaces()
    {
        FilesModel files({"a"_ba});
        IconSelection selection;
        {
            const Desk desk(&files, {kLaptop});
            selection.setPlaces(desk.places.get());
            selection.select({"a"_ba});
        }
        QVERIFY(!selection.places());
        QCOMPARE(selection.count(), 0);
        selection.select({"a"_ba});
        QCOMPARE(selection.count(), 0);
        QVERIFY(selection.values(QStringLiteral("label")).isEmpty());
    }

    // Equal keys need the same bytes and the same id. "\xc3\xa9" is a letter in UTF-8, and "\xe9" is one in Latin 1.
    void theKeyOfAFile()
    {
        const IconSelection selection;
        const QList<std::pair<QByteArray, QString>> files{
            {"a", u"1"_s},    {"a", u"2"_s}, {"a", {}},        {"a1", {}},      {"b", u"1"_s}, {"\xff", u"1"_s},
            {"\xfe", u"1"_s}, {"\xe9", {}},  {"\xc3\xa9", {}}, {"a", u"1/2"_s}, {"A", u"1"_s}};
        QVariantList names;
        QStringList ids;
        for (const auto& [name, id] : files) {
            names.append(name);
            ids.append(id);
        }
        const QStringList keys = selection.keysOf(names, ids);
        QCOMPARE(keys.size(), files.size());
        QCOMPARE(QSet<QString>(keys.begin(), keys.end()).size(), files.size());
        for (qsizetype i = 0; i < files.size(); ++i) {
            QCOMPARE(selection.keyOf(names[i], ids[i]), keys[i]);
        }
        // A name can come as text too.
        QCOMPARE(selection.keyOf(u"\u00e9"_s, {}), selection.keyOf("\xc3\xa9"_ba, {}));
        ids.removeLast();
        QCOMPARE(selection.keysOf(names, ids), QStringList());
    }

    void stepsFollowTheGrid()
    {
        FilesModel files({"a"_ba, "b"_ba, "c"_ba, "d"_ba, "e"_ba, "f"_ba});
        const Desk desk(&files, {kLaptop});
        // Four rows, so "e"_ba and "f"_ba are in the second column.
        QCOMPARE(step(desk, "a"_ba, MonitorIconsModel::Down), "b"_ba);
        QCOMPARE(step(desk, "d"_ba, MonitorIconsModel::Down), "e"_ba);
        QCOMPARE(step(desk, "e"_ba, MonitorIconsModel::Up), "d"_ba);
        QCOMPARE(step(desk, "a"_ba, MonitorIconsModel::Up), "a"_ba);
        QCOMPARE(step(desk, "f"_ba, MonitorIconsModel::Down), "f"_ba);
        QCOMPARE(step(desk, "b"_ba, MonitorIconsModel::Right), "f"_ba);
        QCOMPARE(step(desk, "f"_ba, MonitorIconsModel::Left), "b"_ba);
        // The next column is shorter.
        QCOMPARE(step(desk, "d"_ba, MonitorIconsModel::Right), "f"_ba);
        QCOMPARE(step(desk, "e"_ba, MonitorIconsModel::Right), QByteArray());
        QCOMPARE(step(desk, "a"_ba, MonitorIconsModel::Left), QByteArray());
        QCOMPARE(step(desk, "c"_ba, MonitorIconsModel::Last), "f"_ba);
        QCOMPARE(step(desk, "c"_ba, MonitorIconsModel::First), "a"_ba);
    }

    void stepsSkipEmptyCells()
    {
        FilesModel files({"far"_ba, "near"_ba, "start"_ba});
        const Desk desk(&files, {kScreen});
        desk.places->setAlignToGrid(false);
        QVERIFY(desk.move({"start"_ba}, kScreenName, 0, 0));
        QVERIFY(desk.move({"near"_ba}, kScreenName, 5.5, 0));
        QVERIFY(desk.move({"far"_ba}, kScreenName, 2, 4));
        QCOMPARE(step(desk, "start"_ba, MonitorIconsModel::Right), "near"_ba);
        QCOMPARE(step(desk, "near"_ba, MonitorIconsModel::Left), "start"_ba);
        QCOMPARE(step(desk, "start"_ba, MonitorIconsModel::Down), "far"_ba);
        const MonitorIconsModel* const model = desk.places->iconsOn(kScreenName);
        QCOMPARE(model->nameAt(model->rowNear(2.4, 3.1)).toByteArray(), "far"_ba);
        QCOMPARE(model->namesBetween(5, -1, 6, 1), QVariantList{"near"_ba});
        QCOMPARE(model->namesBetween(5.5, -1, 6, 1), QVariantList());
        QCOMPARE(model->rowBeside(-1, MonitorIconsModel::Right), -1);
        QCOMPARE(model->rowBeside(99, MonitorIconsModel::Down), -1);
        QVERIFY(!model->nameAt(-1).isValid());
        QVERIFY(!model->nameAt(3).isValid());
    }

    void anEmptyMonitorHasNoSteps()
    {
        FilesModel files;
        const Desk desk(&files, {kLaptop});
        const MonitorIconsModel* const model = desk.places->iconsOn(kLaptopName);
        QCOMPARE(model->rowBeside(-1, MonitorIconsModel::First), -1);
        QCOMPARE(model->rowBeside(-1, MonitorIconsModel::Last), -1);
        QCOMPARE(model->rowNear(0, 0), -1);
    }

    // Down reaches each icon from the first one, and Up goes the same way back.
    void theKeysReachEachIcon()
    {
        QRandomGenerator random(7);
        for (int round = 0; round < 50; ++round) {
            QByteArrayList names;
            for (int i = 0; i < 12; ++i) {
                names.append("f"_ba + QByteArray::number(i));
            }
            FilesModel files(names);
            const Desk desk(&files, {kScreen});
            desk.places->setAlignToGrid(round % 2 == 0);
            for (const QByteArray& name : std::as_const(names)) {
                desk.move({name}, kScreenName, random.bounded(7.0), random.bounded(4.0));
            }
            const MonitorIconsModel* const model = desk.places->iconsOn(kScreenName);
            std::vector<int> way{model->rowBeside(-1, MonitorIconsModel::First)};
            for (int i = 1; i < 12; ++i) {
                way.push_back(model->rowBeside(way.back(), MonitorIconsModel::Down));
            }
            QCOMPARE(std::set<int>(way.begin(), way.end()).size(), 12U);
            QCOMPARE(way.back(), model->rowBeside(-1, MonitorIconsModel::Last));
            for (int i = 11; i > 0; --i) {
                QCOMPARE(model->rowBeside(way[i], MonitorIconsModel::Up), way[i - 1]);
            }
        }
    }

private:
    static QByteArray step(const Desk& desk, const QByteArray& from, MonitorIconsModel::Step step)
    {
        for (const MonitorIconsModel* const model : desk.models) {
            if (const int row = model->rowOf(from); row >= 0) {
                return model->nameAt(model->rowBeside(row, step)).toByteArray();
            }
        }
        return "no icon"_ba;
    }
};

QTEST_MAIN(TestIconSelection)
#include "test_iconselection.moc"
