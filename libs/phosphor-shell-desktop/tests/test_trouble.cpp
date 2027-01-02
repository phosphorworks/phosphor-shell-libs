// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "desk.h"
#include "placefile.h"
#include "testhome.h"

#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

/// Sources, files, monitors and callers that do not behave well.
class TestTrouble : public QObject
{
    Q_OBJECT

private:
    TestHome m_home;
    int m_files = 0;

    QString newPath()
    {
        return m_home.path(QStringLiteral("places-%1.json").arg(++m_files));
    }

    static PlaceBook bookIn(const QString& path)
    {
        return parsePlaces(readPlaceFile(path).value()).book;
    }

    static QByteArrayList manyNames()
    {
        QByteArrayList names;
        for (int i = 0; i < 2500; ++i) {
            names.append("f" + QByteArray::number(10000 + i));
        }
        return names;
    }

private Q_SLOTS:
    void aFolderThatCannotBeRead()
    {
        const QString folder = m_home.path(QStringLiteral("shut"));
        const QString path = folder + QStringLiteral("/places.json");
        FilesModel files({"a", "b"});
        {
            const Desk desk(&files, {kLaptop}, path);
            QVERIFY(desk.move({"a"}, kLaptopName, 4, 3));
        }
        QVERIFY(QFile::setPermissions(folder, QFileDevice::Permissions()));
        if (QFileInfo::exists(path)) {
            QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QSKIP("this user can read each folder");
        }
        {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("shut/places.json")));
            const Desk desk(&files, {kLaptop}, path);
            QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QVERIFY(!desk.places->problem().isEmpty());
        }
        QCOMPARE(bookIn(path).places.value("a").cell, (Cell{4, 3}));
    }

    void aFolderThatIsAFile()
    {
        const QString folder = m_home.path(QStringLiteral("file"));
        QVERIFY(writePlaceFile(folder, "x"));
        FilesModel files({"a"});
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("file/places.json")));
        const Desk desk(&files, {kLaptop}, folder + QStringLiteral("/places.json"));
        QVERIFY(!desk.places->problem().isEmpty());
        QVERIFY(!desk.save());
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
    }

    void aSourceThatFillsLate()
    {
        const QString path = newPath();
        const QByteArrayList names = manyNames();
        const DesktopMonitor large = resized(kLaptop, 100, 60);
        Picture first;
        {
            FilesModel files(names);
            const Desk desk(&files, {large}, path);
            for (int i = 0; i < 50; ++i) {
                QVERIFY(desk.move({names[i * 50]}, kLaptopName, 99 - i, 50));
            }
            first = desk.picture();
        }
        FilesModel files;
        const Desk desk(&files, {large}, path);
        QVERIFY(desk.save());
        files.replaceAll(names);
        Desk::settle();
        QVERIFY(desk.picture() == first);
        // The same while the program runs.
        files.replaceAll({});
        Desk::settle();
        QVERIFY(desk.picture().empty());
        QVERIFY(desk.save());
        files.replaceAll(names);
        Desk::settle();
        QVERIFY(desk.picture() == first);
    }

    /// The disk is away at the end of the program and at the next start.
    void aFolderThatIsAwayOverARestart()
    {
        const QString path = newPath();
        const QByteArrayList names = manyNames();
        const DesktopMonitor large = resized(kLaptop, 100, 60);
        Picture first;
        {
            FilesModel files(names);
            const Desk desk(&files, {large}, path);
            for (int i = 0; i < 50; ++i) {
                QVERIFY(desk.move({names[i * 50]}, kLaptopName, 99 - i, 50));
            }
            first = desk.picture();
            desk.places->setPatience(20ms);
            files.replaceAll({});
            Desk::settle();
            QTest::qWait(60);
        }
        FilesModel files;
        {
            const Desk desk(nullptr, {large}, path);
            desk.places->setPatience(20ms);
            desk.places->setSource(&files);
            Desk::settle();
            QTest::qWait(60);
            QVERIFY(desk.save());
            QCOMPARE(bookIn(path).places.size(), names.size());
        }
        const Desk desk(&files, {large}, path);
        files.replaceAll(names);
        Desk::settle();
        QVERIFY(desk.picture() == first);
    }

    /// The disk is away, and the folder below it has one file.
    void aFolderWithOnlyOneStrayFile()
    {
        const QString path = newPath();
        QByteArrayList names = manyNames();
        names.append("stray");
        const DesktopMonitor large = resized(kLaptop, 100, 60);
        FilesModel files(names);
        Picture first;
        {
            const Desk desk(&files, {large}, path);
            for (int i = 0; i < 50; ++i) {
                QVERIFY(desk.move({names[i * 50]}, kLaptopName, 99 - i, 50));
            }
            first = desk.picture();
            files.replaceAll({"stray"});
            Desk::settle();
        }
        QCOMPARE(bookIn(path).places.size(), names.size());
        const Desk desk(&files, {large}, path);
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.size(), names.size());
        files.replaceAll(names);
        Desk::settle();
        QVERIFY(desk.picture() == first);
    }

    /// There is one place too many when the folder gets empty.
    void anEmptyFolderDropsNoPlaceInMemory()
    {
        const QString path = newPath();
        PlaceBook book{{{kLaptop.identity, kLaptop.name}}, {}};
        for (int i = 1; i <= kMaxSavedPlaces; ++i) {
            book.places.insert("old " + QByteArray::number(i), {0, {3, 2}, i});
        }
        QVERIFY(writePlaceFile(path, placesToText(book)));
        FilesModel files;
        const Desk desk(&files, {kLaptop}, path);
        files.add("new");
        Desk::settle();
        files.remove("new");
        Desk::settle();
        files.add("old 1");
        Desk::settle();
        QCOMPARE(desk.at("old 1"), (Spot{kLaptopName, 3, 2}));
    }

    void theLastMoveOfTheUserWins_data()
    {
        QTest::addColumn<bool>("align");
        QTest::addColumn<QByteArrayList>("group");
        QTest::newRow("one icon") << true << QByteArrayList{"b"};
        QTest::newRow("a group") << true << QByteArrayList{"c", "b"};
        QTest::newRow("between cells") << false << QByteArrayList{"b"};
    }

    /// The user gives the cell of a file that is gone to another icon.
    void theLastMoveOfTheUserWins()
    {
        QFETCH(const bool, align);
        QFETCH(const QByteArrayList, group);
        const QString path = newPath();
        FilesModel files({"a", "b", "c"});
        auto desk = std::make_unique<Desk>(&files, QList{kLaptop}, path);
        desk->places->setAlignToGrid(align);
        QVERIFY(desk->move({"a"}, kLaptopName, 3, 2));
        QVERIFY(desk->move({"b"}, kLaptopName, 2, 1));
        QVERIFY(desk->move({"c"}, kLaptopName, 1, 1));
        files.remove("a");
        Desk::settle();
        QVERIFY(desk->move(group, kLaptopName, group.size() == 1 ? (align ? 3 : 3.25) : 2, 2));
        const Spot moved = desk->at("b");
        QCOMPARE(wholeCell({moved.column, moved.row}), (Cell{3, 2}));
        files.add("a");
        Desk::settle();
        const Picture before = desk->picture();
        QCOMPARE(before.at("b"), moved);
        QCOMPARE(before.at("a"), (Spot{kLaptopName, 0, 0})); // as a new file
        QVERIFY(desk->save());
        desk = std::make_unique<Desk>(&files, QList{kLaptop}, path);
        desk->places->setAlignToGrid(align);
        Desk::settle();
        QCOMPARE(desk->picture(), before);
    }

    void whatAMoveDoesNotDrop_data()
    {
        QTest::addColumn<int>("kind");
        int kind = 0;
        for (const char* const name :
             {"another cell", "another monitor", "a guest that is there", "a source that is not complete",
              "an empty folder", "a rename to a new name", "a rename that replaces a file", "an expected file"}) {
            QTest::newRow(name) << kind++;
        }
    }

    /// "a" has the cell 3,2. Then the user moves another icon.
    void whatAMoveDoesNotDrop()
    {
        QFETCH(const int, kind);
        const QString path = newPath();
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop, kScreen}, path);
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 2));
        QVERIFY(desk.move({"b"}, kLaptopName, 1, 1));
        QVERIFY(desk.move({"c"}, kScreenName, 3, 2));
        QByteArray mover = "b";
        QByteArray name = "a";
        QString monitor = kLaptopName;
        int column = 3;
        const auto update = [&files](auto&& change) {
            change(files);
            Desk::settle();
        };
        const auto removeA = [](FilesModel& model) {
            model.remove("a");
        };
        switch (kind) {
        case 0:
            update(removeA);
            column = 2;
            break;
        case 1:
            update(removeA);
            desk.move({"c"}, kScreenName, 0, 0);
            monitor = kScreenName;
            break;
        case 2:
            update(removeA);
            desk.setMonitors({kLaptop}); // "c" takes the cell
            QCOMPARE(desk.at("c"), (Spot{kLaptopName, 3, 2}));
            update([](FilesModel& model) {
                model.add("a");
            });
            desk.move({"c"}, kLaptopName, 0, 3);
            QVERIFY(desk.at("a") != (Spot{kLaptopName, 3, 2}));
            break;
        case 3:
            update(removeA);
            desk.places->setEntriesComplete(false);
            break;
        case 4:
            // Only the icon that waits for its new name is still there.
            update(removeA);
            desk.places->rename(QByteArray("b"), QByteArray("b2"));
            mover = "b2";
            files.replaceAll({});
            break;
        case 5:
            update(removeA);
            desk.places->rename(QByteArray("a"), QByteArray("a2"));
            name = "a2";
            break;
        case 6:
            desk.places->rename(QByteArray("a"), QByteArray("c"));
            update([](FilesModel& model) {
                model.replaceAll({"b"});
            });
            name = "c";
            break;
        default:
            update(removeA);
            desk.places->expect(QByteArray("a"), QStringLiteral("no monitor"), 0, 0);
            break;
        }
        Desk::settle();
        QVERIFY(desk.move({mover}, monitor, column, 2));
        if (kind == 6) {
            update([](FilesModel& model) {
                model.add("c");
            });
        }
        QVERIFY(desk.save());
        const PlaceBook book = bookIn(path);
        QCOMPARE(book.places.value(mover).cell, (Cell{double(column), 2}));
        QVERIFY(book.places.contains(name));
        const SavedPlace place = book.places.value(name);
        QCOMPARE(place.cell, (Cell{3, 2}));
        QCOMPARE(book.monitors[place.monitor].name, kLaptopName);
    }

    /// The folder can be away for a moment, and the trash has a row then too.
    void theTrashIsNoFileOfTheFolder()
    {
        const QString path = newPath();
        FilesModel files({".", "a", "b"});
        files.setKinds({{".", IconKind::Trash}});
        const Desk desk(&files, {kLaptop}, path);
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 2));
        QVERIFY(desk.move({"b"}, kLaptopName, 2, 2));
        files.remove("a");
        files.remove("b");
        Desk::settle();
        QVERIFY(desk.move({"."}, kLaptopName, 3, 2));
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.value(".").cell, (Cell{3, 2}));
        QVERIFY(bookIn(path).places.contains("a"));

        // With a file, the folder is there, so the place of the other one drops.
        files.add("b");
        Desk::settle();
        QVERIFY(desk.move({"."}, kLaptopName, 0, 0));
        QVERIFY(desk.move({"."}, kLaptopName, 3, 2));
        QVERIFY(desk.save());
        QVERIFY(!bookIn(path).places.contains("a"));
    }

    void theTrashAloneDropsNoOldPlace()
    {
        const QString path = newPath();
        PlaceBook book{{{kLaptop.identity, kLaptop.name}}, {}};
        for (int i = 1; i <= kMaxSavedPlaces; ++i) {
            book.places.insert("old " + QByteArray::number(i), {0, {3, 2}, i});
        }
        QVERIFY(writePlaceFile(path, placesToText(book)));
        FilesModel files({"."});
        files.setKinds({{".", IconKind::Trash}});
        const Desk desk(&files, {kLaptop}, path);
        QVERIFY(desk.move({"."}, kLaptopName, 1, 1)); // one place more than the limit
        files.reverse(); // the places read the rows again
        Desk::settle();
        files.add("old 1");
        Desk::settle();
        QCOMPARE(desk.at("old 1"), (Spot{kLaptopName, 3, 2}));
    }

    void onlyTheFilesThatWentAwayFirstAreDropped()
    {
        const QString path = newPath();
        const QByteArrayList names = manyNames();
        const int old = kMaxSavedPlaces - int(names.size());
        PlaceBook book{{{kLaptop.identity, kLaptop.name}}, {}};
        for (int i = 1; i <= old; ++i) {
            book.places.insert("old " + QByteArray::number(i), {0, {1, 1}, i});
        }
        for (int i = 0; i < names.size(); ++i) {
            book.places.insert(names[i], {0, {double(i / 60), double(i % 60)}, 0});
        }
        QVERIFY(writePlaceFile(path, placesToText(book)));
        const DesktopMonitor large = resized(kLaptop, 100, 60);
        FilesModel files(names);
        {
            const Desk desk(&files, {large}, path);
            // The order is not the one of the names.
            files.remove(names[700]);
            Desk::settle();
            files.remove(names[3]);
            Desk::settle();
        }
        const Desk desk(&files, {large}, path);
        QCOMPARE(bookIn(path).places.size(), kMaxSavedPlaces);
        QCOMPARE(bookIn(path).places.value(names[700]).goneNumber, old + 1);
        QCOMPARE(bookIn(path).places.value(names[3]).goneNumber, old + 2);

        files.add("new 1");
        files.add("new 2");
        Desk::settle();
        QVERIFY(desk.save());
        const PlaceBook after = bookIn(path);
        QCOMPARE(after.places.size(), kMaxSavedPlaces);
        QVERIFY(!after.places.contains("old 1"));
        QVERIFY(!after.places.contains("old 2"));
        QVERIFY(after.places.contains("old 3"));
        for (const QByteArray& name : files.names() + QByteArrayList{names[700], names[3]}) {
            QVERIFY(after.places.contains(name));
        }
    }

    void theLastNumberOfAFileThatWentAway()
    {
        const QString path = newPath();
        PlaceBook book{{{kLaptop.identity, kLaptop.name}}, {}};
        book.places.insert("last", {0, {1, 1}, kMaxGoneNumber});
        book.places.insert("a", {0, {2, 1}, 0});
        QVERIFY(writePlaceFile(path, placesToText(book)));
        FilesModel files({"a", "b"});
        {
            const Desk desk(&files, {kLaptop}, path);
            files.remove("a");
            Desk::settle();
        }
        QCOMPARE(bookIn(path).places.value("a").goneNumber, kMaxGoneNumber);
        QCOMPARE(bookIn(path).places.size(), 3);
    }

    void aDesktopThatTheUserEmptied()
    {
        const QString path = newPath();
        FilesModel files({"a", "b"});
        {
            const Desk desk(&files, {kLaptop}, path);
            files.replaceAll({});
            Desk::settle();
            QVERIFY(desk.save());
            QCOMPARE(bookIn(path).places.size(), 2);
            QVERIFY(bookIn(path).places.value("a").goneNumber > 0);
            QCOMPARE(bookIn(path).places.value("b").goneNumber, bookIn(path).places.value("a").goneNumber);
            files.add("a");
            Desk::settle();
        }
        QCOMPARE(bookIn(path).places.value("a").goneNumber, 0);
        QVERIFY(bookIn(path).places.value("b").goneNumber > 0);
    }

    void twoConnectorsForOneMoment()
    {
        const QString path = newPath();
        DesktopMonitor moved = kScreen;
        moved.name = QStringLiteral("DP-2");
        FilesModel files({"a", "b"});
        {
            const Desk desk(&files, {kLaptop, kScreen}, path);
            QVERIFY(desk.move({"a"}, kScreenName, 6, 2));
            // The new connector comes before the old one goes.
            desk.setMonitors({kLaptop, kScreen, moved});
            desk.setMonitors({kLaptop, moved});
            QCOMPARE(desk.at("a"), (Spot{moved.name, 6, 2}));
            QVERIFY(desk.move({"b"}, moved.name, 1, 1));
        }
        const Desk desk(&files, {kLaptop, moved}, path);
        QCOMPARE(desk.at("a"), (Spot{moved.name, 6, 2}));
        QCOMPARE(desk.at("b"), (Spot{moved.name, 1, 1}));
    }

    void aTwinOnTheOldConnector()
    {
        DesktopMonitor moved = kScreen;
        moved.name = QStringLiteral("DP-2");
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop, kScreen});
        QVERIFY(desk.move({"a"}, kScreenName, 6, 2));
        desk.setMonitors({kLaptop, moved});
        desk.setMonitors({kLaptop, moved, kScreen});
        QCOMPARE(desk.at("a"), (Spot{moved.name, 6, 2}));
    }

    void aFailedWriteAtTheEndIsTold()
    {
        const QString folder = m_home.path(QStringLiteral("late"));
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop}, folder + QStringLiteral("/places.json"));
        QVERIFY(writePlaceFile(folder, "x"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot make its folder")));
    }

    /// Two monitors with one identity, then one of them on a third connector,
    /// then both again.
    void twinsOnAThirdConnector_data()
    {
        QTest::addColumn<bool>("restarts");
        QTest::newRow("one run") << false;
        QTest::newRow("a restart after each step") << true;
    }

    void twinsOnAThirdConnector()
    {
        QFETCH(const bool, restarts);
        const QString path = newPath();
        DesktopMonitor right = kScreen;
        right.name = QStringLiteral("DP-2");
        DesktopMonitor third = kScreen;
        third.name = QStringLiteral("DP-3");
        const QList<DesktopMonitor> both{kLaptop, kScreen, right};
        FilesModel files({"a", "b", "c"});
        auto desk = std::make_unique<Desk>(&files, both, path);
        QVERIFY(desk->move({"a"}, kScreenName, 0, 0));
        QVERIFY(desk->move({"b"}, right.name, 0, 0));
        const Picture first = desk->picture();
        QVERIFY(desk->save());
        const PlaceBook before = bookIn(path);
        const auto next = [&](const QList<DesktopMonitor>& monitors) {
            if (restarts) {
                desk.reset();
                desk = std::make_unique<Desk>(&files, monitors, path);
            } else {
                desk->setMonitors(monitors);
            }
        };
        for (int round = 0; round < 2; ++round) {
            next({kLaptop, third});
            // The icons of one twin are there. The others are guests.
            QCOMPARE(desk->picture().size(), 3U);
            files.add("new");
            Desk::settle();
            files.remove("new");
            Desk::settle();
            QVERIFY(desk->save());
            for (const char* const name : {"a", "b", "c"}) {
                const PlaceBook after = bookIn(path);
                QCOMPARE(after.places.value(name).cell, before.places.value(name).cell);
                QCOMPARE(after.monitors[after.places.value(name).monitor].name,
                         before.monitors[before.places.value(name).monitor].name);
            }
            next(both);
            QCOMPARE(desk->picture(), first);
        }
    }

    /// The files come later than the monitors at the restart, so the icon finds
    /// its cell taken by a guest.
    void aGuestHasTheCellAtTheStart()
    {
        const auto monitor = [](const QString& identity, const QString& name, bool isPrimary) {
            return DesktopMonitor{identity, name, 6, 5, isPrimary};
        };
        const QString one = QStringLiteral("One");
        const QString two = QStringLiteral("Two");
        const QString third = QStringLiteral("DP-2");
        const QList<DesktopMonitor> all{monitor(one, kLaptopName, true), monitor(two, kScreenName, false),
                                        monitor({}, third, false)};
        FilesModel files({"a", "b", "c"});
        const QString path = m_home.path(QStringLiteral("guest-at-start.json"));
        auto desk = std::make_unique<Desk>(&files, all, path);
        desk->move({"a"}, third, 1, 1);
        desk->move({"b"}, kScreenName, 0, 1);
        desk->move({"c"}, kScreenName, 1, 1);
        const Picture before = desk->picture();
        const QList<DesktopMonitor> others{monitor(one, QStringLiteral("DP-3"), false), monitor(two, third, false),
                                           monitor({}, kLaptopName, true)};
        desk->setMonitors(others);
        QVERIFY(desk->save());

        desk = std::make_unique<Desk>(nullptr, others, path);
        desk->places->setSource(&files);
        Desk::settle();
        QVERIFY(desk->save());
        desk->setMonitors(all);
        QCOMPARE(desk->picture(), before);
        QVERIFY(desk->save());
        desk = std::make_unique<Desk>(&files, all, path);
        QCOMPARE(desk->picture(), before);
    }

    void allCellsAreFullAndAFileGoesAway()
    {
        const QList<DesktopMonitor> both{resized(kLaptop, 2, 1), resized(kScreen, 1, 1)};
        FilesModel files({"a", "b", "c"});
        const QString path = m_home.path(QStringLiteral("full.json"));
        auto desk = std::make_unique<Desk>(&files, both, path);
        const Picture before = desk->picture();
        QCOMPARE(before.at("a"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(before.at("c"), (Spot{kScreenName, 0, 0}));

        // The icon of the other monitor takes the cell of "a".
        files.remove("a");
        Desk::settle();
        desk->setMonitors({both[0]});
        QCOMPARE(desk->at("c"), (Spot{kLaptopName, 0, 0}));
        files.add("a");
        Desk::settle();
        QCOMPARE(desk->places->rest(), QByteArrayList{"a"});

        // Now "a" gets the cell of "b", as a guest.
        files.remove("b");
        Desk::settle();
        QCOMPARE(desk->at("a"), (Spot{kLaptopName, 1, 0}));
        QVERIFY(desk->save());
        files.add("b");
        desk->setMonitors(both);
        QCOMPARE(desk->picture(), before);
        QVERIFY(desk->save());
        desk = std::make_unique<Desk>(&files, both, path);
        QCOMPARE(desk->picture(), before);
    }

    void aTwinWithNoIconsStaysEmpty()
    {
        DesktopMonitor twin = kScreen;
        twin.name = QStringLiteral("DP-2");
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop, kScreen, twin});
        QVERIFY(desk.move({"a"}, kScreenName, 6, 2));
        desk.setMonitors({kLaptop, twin});
        QCOMPARE(desk.at("a"), (Spot{twin.name, 6, 2}));
        desk.setMonitors({kLaptop, kScreen, twin});
        QCOMPARE(desk.at("a"), (Spot{kScreenName, 6, 2}));
    }

    void aWantedPlaceAndARename_data()
    {
        QTest::addColumn<QString>("steps");
        // E wants a place for the name of the file at this time, T is the
        // rename. P and R add and remove the first name, I adds the new one.
        for (const char* const steps : {"ETI", "E.T.I", "EPTRI", "EP.TRI", "P.E.TRI", "P.TRI.E", "TE.I", "EIT", "E.I.T",
                                        "EP.T.I.R", "EP.R.T.I", "EP.R.I.T", "E.T.P.R.I"}) {
            QTest::newRow(steps) << QString::fromLatin1(steps);
        }
    }

    void aWantedPlaceAndARename()
    {
        QFETCH(const QString, steps);
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop, kScreen});
        bool isRenamed = false;
        for (const QChar step : steps) {
            switch (step.toLatin1()) {
            case 'E':
                desk.places->expect(isRenamed ? QByteArray("x") : QByteArray("x.part"), kScreenName, 4, 2);
                break;
            case 'T':
                desk.places->rename(QByteArray("x.part"), QByteArray("x"));
                isRenamed = true;
                break;
            case 'P':
                files.add("x.part");
                break;
            case 'R':
                files.remove("x.part");
                break;
            case 'I':
                files.add("x");
                break;
            default:
                Desk::settle();
            }
        }
        Desk::settle();
        QCOMPARE(desk.at("x"), (Spot{kScreenName, 4, 2}));
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.picture().size(), 2U);
    }

    void aWantedPlaceComesBackWithTheName()
    {
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop, kScreen});
        desk.places->setPatience(60ms);
        desk.places->expect(QByteArray("x.part"), kScreenName, 4, 2);
        desk.places->rename(QByteArray("x.part"), QByteArray("x"));
        files.add("x.part");
        Desk::settle();
        QTRY_COMPARE(desk.at("x.part"), (Spot{kScreenName, 4, 2}));
        QCOMPARE(desk.picture().size(), 2U);
    }

    void aBackupAndANewFileWithTheOldName_data()
    {
        QTest::addColumn<QString>("steps");
        for (const char* const steps : {"TRIN", "RINT", "TR.I.N", "TRI.N", "T.RIN", "RIN.T"}) {
            QTest::newRow(steps) << QString::fromLatin1(steps);
        }
    }

    /// A program moves `a` to `a~` and writes a new `a`.
    void aBackupAndANewFileWithTheOldName()
    {
        QFETCH(const QString, steps);
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        for (const QChar step : steps) {
            switch (step.toLatin1()) {
            case 'T':
                desk.places->rename(QByteArray("a"), QByteArray("a~"));
                break;
            case 'R':
                files.remove("a");
                break;
            case 'I':
                files.add("a~");
                break;
            case 'N':
                files.add("a");
                break;
            default:
                Desk::settle();
            }
        }
        Desk::settle();
        const Picture now = desk.picture();
        QCOMPARE(now.size(), 3U);
        QCOMPARE(now.at("b"), (Spot{kLaptopName, 0, 1}));
        if (steps != QLatin1String("RINT") && steps != QLatin1String("RIN.T")) {
            QCOMPARE(now.at("a~"), (Spot{kLaptopName, 3, 3}));
            QCOMPARE(now.at("a"), (Spot{kLaptopName, 0, 0}));
        }
    }

    void aRefusedRenameToANameThatExists()
    {
        const QString path = newPath();
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop}, path);
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        QVERIFY(desk.move({"b"}, kLaptopName, 4, 0));
        const Picture before = desk.picture();
        desk.places->setPatience(50ms);
        desk.places->rename(QByteArray("a"), QByteArray("b"));
        Desk::settle();
        QCOMPARE(desk.picture(), before);
        QTest::qWait(120);
        QCOMPARE(desk.picture(), before);
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.value("a").cell, (Cell{3, 3}));
        QCOMPARE(bookIn(path).places.value("b").cell, (Cell{4, 0}));
    }

    // The new name is there, so the rename is done. The other file is a new one.
    void aRenameWithAFileThatKeepsTheOldName()
    {
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop});
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        desk.places->setPatience(50ms);
        desk.places->rename(QByteArray("a"), QByteArray("b"));
        files.add("b");
        Desk::settle();
        QTRY_COMPARE(desk.picture().size(), 2U);
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 3, 3}));
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
    }

    void aRenameThatReplacesAFile_data()
    {
        QTest::addColumn<QString>("steps");
        for (const char* const steps : {"TR", "T.R", "RT", "R.T", "TDRI", "T.DRI", "T.D.R.I", "T.R.D.I"}) {
            QTest::newRow(steps) << QString::fromLatin1(steps);
        }
    }

    /// The file `a` takes the name of the file `b`. A source can show the new
    /// `b` as a remove (D) and an insert (I).
    void aRenameThatReplacesAFile()
    {
        QFETCH(const QString, steps);
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        QVERIFY(desk.move({"b"}, kLaptopName, 4, 0));
        for (const QChar step : steps) {
            switch (step.toLatin1()) {
            case 'T':
                desk.places->rename(QByteArray("a"), QByteArray("b"));
                break;
            case 'R':
                files.remove("a");
                break;
            case 'D':
                files.remove("b");
                break;
            case 'I':
                files.add("b");
                break;
            default:
                Desk::settle();
            }
        }
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 3, 3}));
        QCOMPARE(desk.at("c"), (Spot{kLaptopName, 0, 2}));
        QCOMPARE(desk.picture().size(), 2U);
    }

    void aMoveOfIconsFromTwoMonitors()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop, kScreen});
        QVERIFY(desk.move({"b"}, kScreenName, 0, 0));
        QVERIFY(desk.move({"a", "b"}, kScreenName, 5, 3));
        QCOMPARE(desk.at("a"), (Spot{kScreenName, 5, 3}));
        QCOMPARE(desk.at("b"), (Spot{kScreenName, 4, 3}));
    }

    void aFirstMonitorThatIsNotThePrimaryOne()
    {
        const QString path = newPath();
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kScreen}, path);
        QCOMPARE(desk.at("a"), (Spot{kScreenName, 0, 0}));
        // What the user or a caller decides counts at once.
        QVERIFY(desk.move({"b"}, kScreenName, 5, 1));
        desk.places->expect(QByteArray("d"), kScreenName, 6, 1);
        files.add("d");
        files.add("e");
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kScreenName, 0, 0}));
        QCOMPARE(desk.at("c"), (Spot{kScreenName, 0, 2}));
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.size(), 2);

        // The primary monitor is known, but not yet its grid.
        for (const DesktopMonitor& empty : {resized(kLaptop, 0, 4), resized(kLaptop, 5, 0)}) {
            desk.setMonitors({empty, kScreen});
            QCOMPARE(desk.at("a"), (Spot{kScreenName, 0, 0}));
            QVERIFY(desk.save());
            QCOMPARE(bookIn(path).places.size(), 2);
        }

        desk.setMonitors({kLaptop, kScreen});
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.at("c"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("e"), (Spot{kLaptopName, 0, 2}));
        QCOMPARE(desk.at("b"), (Spot{kScreenName, 5, 1}));
        QCOMPARE(desk.at("d"), (Spot{kScreenName, 6, 1}));
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.size(), 5);
    }

    void aFaultyFileIsKept_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::newRow("cut") << QByteArray(
            R"({"version":1,"monitors":[{"identity":"Laptop","name":"eDP-1"}],"places":{"a":{"column":4,"monitor":0)");
        QTest::newRow("other text") << QByteArray("my notes");
        QTest::newRow("other JSON") << QByteArray(R"({"theme":"dark"})");
        QTest::newRow("version 0") << QByteArray(R"({"version":0,"monitors":[],"places":{}})");
    }

    void aFaultyFileIsKept()
    {
        QFETCH(const QByteArray, text);
        const QString path = newPath();
        const QString broken = path + QStringLiteral(".broken");
        QVERIFY(writePlaceFile(path, text));
        QVERIFY(writePlaceFile(broken, "an older one"));
        FilesModel files({"a"});
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("places-\\d+\\.json: ")));
        const Desk desk(&files, {kLaptop}, path);
        const QString problem = desk.places->problem();
        QVERIFY(!problem.isEmpty());
        QCOMPARE(readPlaceFile(path).value(), text); // no write, no rename
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("\\.json\\.broken")));
        QVERIFY(desk.save());
        QCOMPARE(readPlaceFile(broken).value(), text);
        QCOMPARE(bookIn(path).places.size(), 1);
        QVERIFY(desk.places->problem().contains(QFileInfo(broken).fileName()));

        // Only the first write renames.
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        QVERIFY(desk.save());
        QCOMPARE(readPlaceFile(broken).value(), text);
        QCOMPARE(bookIn(path).places.value("a").cell, (Cell{3, 3}));
    }

    void aFaultyFileThatCannotBeRenamed()
    {
        const QString path = newPath();
        QVERIFY(writePlaceFile(path, "my notes"));
        QVERIFY(QDir().mkpath(path + QStringLiteral(".broken/folder")));
        FilesModel files({"a"});
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("at byte")));
        const Desk desk(&files, {kLaptop}, path);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot keep the faulty file")));
        QVERIFY(!desk.save());
        QCOMPARE(readPlaceFile(path).value(), QByteArray("my notes"));
        QVERIFY(!desk.places->problem().isEmpty());
        // It works as soon as the name is free.
        QVERIFY(QDir(path + QStringLiteral(".broken")).removeRecursively());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("\\.json\\.broken")));
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.size(), 1);
    }

    void aCopyOfAFileWithSomeInvalidPlaces()
    {
        const QString path = newPath();
        const QString broken = path + QStringLiteral(".broken");
        const QByteArray text = R"({"version":1,"monitors":[{"identity":"Laptop","name":"eDP-1"}],"places":{)"
                                R"("a":{"column":4,"monitor":0,"row":3},"b":{"column":2,"monitor":7,"row":2}}})";
        QVERIFY(writePlaceFile(path, text));
        QVERIFY(QDir().mkpath(broken + QStringLiteral("/folder")));
        FilesModel files({"a", "b"});
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("1 of 2 places")));
        const Desk desk(&files, {kLaptop}, path);
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 4, 3}));
        // No write without the copy.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot keep")));
        QVERIFY(!desk.save());
        QCOMPARE(readPlaceFile(path).value(), text);
        QVERIFY(QDir(broken).removeRecursively());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("a copy.*\\.json\\.broken")));
        QVERIFY(desk.save());
        QCOMPARE(readPlaceFile(broken).value(), text);
        QCOMPARE(bookIn(path).places.size(), 2);
        QCOMPARE(bookIn(path).places.value("a").cell, (Cell{4, 3}));
        QVERIFY(desk.places->problem().contains(QFileInfo(broken).fileName()));
        // Only the first write makes a copy.
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        QVERIFY(desk.save());
        QCOMPARE(readPlaceFile(broken).value(), text);
    }

    void twoObjectsWithOneFaultyFile()
    {
        const QString path = newPath();
        QVERIFY(writePlaceFile(path, "my notes"));
        FilesModel files({"a"});
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("at byte")));
        const Desk one(&files, {kLaptop}, path);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("at byte")));
        const Desk two(&files, {kLaptop}, path);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("\\.json\\.broken")));
        QVERIFY(one.save());
        QVERIFY(two.move({"a"}, kLaptopName, 2, 2));
        QVERIFY(two.save());
        QCOMPARE(readPlaceFile(path + QStringLiteral(".broken")).value(), QByteArray("my notes"));
        QCOMPARE(bookIn(path).places.value("a").cell, (Cell{2, 2}));
    }

    /// A program that is killed after the move still has it on the disk.
    void whatTheUserDoesIsWrittenAtOnce()
    {
        const QString path = newPath();
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop}, path);
        desk.places->setAlignToGrid(false);
        QVERIFY(desk.save());
        // No event loop runs from here on, and waitForSaved() starts no write.
        QVERIFY(desk.move({"b"}, kLaptopName, 3.4, 2));
        QVERIFY(desk.places->waitForSaved(10s));
        QCOMPARE(bookIn(path).places.value("b").cell, (Cell{3.4, 2}));
        QVERIFY(desk.places->cleanUp());
        QVERIFY(desk.places->waitForSaved(10s));
        QCOMPARE(bookIn(path).places.value("b").cell, (Cell{3, 2}));
        QVERIFY(desk.places->sortOnce());
        QVERIFY(desk.places->waitForSaved(10s));
        QCOMPARE(bookIn(path).places.value("b").cell, (Cell{0, 1}));
        // A new file waits.
        files.add("c");
        Desk::settle();
        QVERIFY(!desk.places->waitForSaved(0ms));
        QVERIFY(!bookIn(path).places.contains("c"));
    }

    void aFileWithAnUnknownVersionStays_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::newRow("text") << QByteArray(R"({"version":"2","places":{}})");
        QTest::newRow("null") << QByteArray(R"({"version":null,"monitors":[],"places":{}})");
        QTest::newRow("a list") << QByteArray(R"({"version":[1],"monitors":[],"places":{}})");
        QTest::newRow("newer") << QByteArray(R"({"version":1.5,"monitors":[],"places":{}})");
    }

    void aFileWithAnUnknownVersionStays()
    {
        QFETCH(const QByteArray, text);
        const QString path = newPath();
        QVERIFY(writePlaceFile(path, text));
        FilesModel files({"a"});
        {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("stays as it is")));
            const Desk desk(&files, {kLaptop}, path);
            QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
            desk.save();
            QVERIFY(!desk.places->problem().isEmpty());
        }
        QCOMPARE(readPlaceFile(path).value(), text);
        QVERIFY(!QFileInfo::exists(path + QStringLiteral(".broken")));
    }

    void anotherFileGetsItsOwnPlaces()
    {
        const QString one = newPath();
        const QString two = newPath();
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop}, one);
        QVERIFY(desk.move({"a"}, kLaptopName, 1, 1));
        desk.places->setStateFile(two);
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
        QVERIFY(desk.move({"a"}, kLaptopName, 2, 2));
        desk.places->setStateFile(one);
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 1, 1}));
        QCOMPARE(bookIn(two).places.value("a").cell, (Cell{2, 2}));
    }

    void aSourceThatChangesInASlot()
    {
        FilesModel files({"a", "b", "c", "d"});
        const Desk desk(&files, {kLaptop, kScreen});
        int calls = 0;
        for (const MonitorIconsModel* const model : desk.models) {
            QObject::connect(model, &QAbstractItemModel::rowsInserted, desk.places.get(), [&] {
                if (++calls < 6) {
                    files.add("n" + QByteArray::number(calls));
                    files.reverse();
                    files.touch(0, 2);
                    QCoreApplication::processEvents();
                }
            });
        }
        QVERIFY(desk.move({"a", "b"}, kScreenName, 2, 0));
        for (int i = 0; i < 5; ++i) {
            Desk::settle();
        }
        QCOMPARE(qsizetype(desk.picture().size()), files.names().size());
    }
};

QTEST_GUILESS_MAIN(TestTrouble)
#include "test_trouble.moc"
