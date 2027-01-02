// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "desk.h"
#include "placefile.h"
#include "testhome.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTest>

#include <algorithm>
#include <map>
#include <vector>

using namespace Qt::StringLiterals;

class TestDesktopPlaces : public QObject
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

private Q_SLOTS:
    /// By monitor, column and row. The first monitor is the one that asks.
    void theOrderOfTheDesktop()
    {
        FilesModel files({"a", "b", "c", "d", "e"});
        const Desk desk(&files, {kLaptop, kScreen});
        desk.places->setAlignToGrid(false);
        QVERIFY(desk.move({"d"}, kScreenName, 2, 0));
        QVERIFY(desk.move({"e"}, kScreenName, 0, 4));
        QVERIFY(desk.move({"a"}, kLaptopName, 1, 0));
        QVERIFY(desk.move({"b"}, kLaptopName, 0, 3));
        // It counts as an icon of the first column.
        QVERIFY(desk.move({"c"}, kLaptopName, 0.3, 1));
        const QVariantList names{"a"_ba, "b"_ba, "gone"_ba, QStringLiteral("c"), "d"_ba, "e"_ba};
        QCOMPARE(desk.places->inDesktopOrder(names, kLaptopName),
                 (QVariantList{"c"_ba, "b"_ba, "a"_ba, "e"_ba, "d"_ba}));
        QCOMPARE(desk.places->inDesktopOrder(names, kScreenName),
                 (QVariantList{"e"_ba, "d"_ba, "c"_ba, "b"_ba, "a"_ba}));
        QCOMPARE(desk.places->inDesktopOrder({"a"_ba, "d"_ba}, QStringLiteral("none")), (QVariantList{"a"_ba, "d"_ba}));
    }

    void newFilesGetPlaces()
    {
        FilesModel files({"a", "b", "c", "d", "e"});
        const Desk desk(&files, {kLaptop, kScreen});
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.at("e"), (Spot{kLaptopName, 1, 0}));
        files.remove("b");
        files.add("0");
        Desk::settle();
        QCOMPARE(desk.at("0"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.resets, 0);
    }

    void rowsHaveTheRolesOfTheSource()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        MonitorIconsModel* const model = desk.models[0];
        const QHash<int, QByteArray> roles = model->roleNames();
        QCOMPARE(roles.value(FilesModel::LabelRole), QByteArray("label"));
        QCOMPARE(roles.key("row"), int(MonitorIconsModel::RowRole));
        QCOMPARE(roles.keys("row").size(), 1);
        const int row = model->rowOf(QStringLiteral("b"));
        QCOMPARE(model->index(row).data(FilesModel::LabelRole).toString(), QStringLiteral("B"));

        QSignalSpy spy(model, &QAbstractItemModel::dataChanged);
        files.touch(1, 1);
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy[0][0].toModelIndex().row(), row);
        QCOMPARE(spy[0][2].value<QList<int>>(), QList<int>{FilesModel::LabelRole});
        files.reverse();
        Desk::settle();
        QCOMPARE(model->index(row).data(FilesModel::LabelRole).toString(), QStringLiteral("B"));

        // A move changes the cell, and the views read nothing else again.
        spy.clear();
        QVERIFY(desk.move({"b"}, kLaptopName, 3, 3));
        Desk::settle();
        QVERIFY(!spy.isEmpty());
        for (const QList<QVariant>& change : std::as_const(spy)) {
            QCOMPARE(change[2].value<QList<int>>(),
                     (QList<int>{MonitorIconsModel::ColumnRole, MonitorIconsModel::RowRole}));
        }
    }

    // `e` goes before the source shows it. Then two files take names again.
    void aNameThatNeverCameIsUsedAgain()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        desk.places->rename(QByteArray("c"), QByteArray("e"));
        files.remove("c");
        Desk::settle();
        desk.places->rename(QByteArray("a"), QByteArray("e"));
        desk.places->rename(QByteArray("b"), QByteArray("a"));
        files.remove("b");
        files.add("e");
        Desk::settle();
        QByteArrayList names = desk.places->iconNames();
        std::ranges::sort(names);
        QCOMPARE(names, (QByteArrayList{"a", "e"}));
    }

    void aShiftOverAnIconKeepsTheCells()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        QVERIFY(desk.move({"b"}, kLaptopName, 4, 0));
        QVERIFY(desk.move({"c"}, kLaptopName, 4, 3));
        desk.places->rename(QByteArray("a"), QByteArray("b"));
        desk.places->rename(QByteArray("c"), QByteArray("a"));
        files.remove("c");
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 4, 3}));
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 3, 3}));
        QCOMPARE(desk.picture().size(), 2U);
    }

    // The source shows neither name for a moment, and then a new file has the
    // old name.
    void aReplaceWhileNoNameIsThere()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        desk.places->rename(QByteArray("a"), QByteArray("b"));
        files.remove("a");
        files.remove("b");
        Desk::settle();
        files.add("a");
        files.add("b");
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 3, 3}));
        QCOMPARE(desk.picture().size(), 2U);
    }

    // A slot of `renamed` renames another file and shows it at once.
    void aRenameInASlotComesLast()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        QByteArrayList told;
        connect(desk.places.get(), &DesktopPlaces::renamed, desk.places.get(),
                [&](const QByteArray& from, const QByteArray& to) {
                    told += from + to;
                    if (told.size() == 1) {
                        desk.places->rename(QByteArray("c"), QByteArray("b"));
                        desk.move({"x"}, kLaptopName, 4, 3);
                    }
                });
        QByteArrayList second;
        connect(desk.places.get(), &DesktopPlaces::renamed, desk.places.get(),
                [&](const QByteArray& from, const QByteArray& to) {
                    second += from + to;
                });
        desk.places->rename(QByteArray("a"), QByteArray("x"));
        desk.places->rename(QByteArray("b"), QByteArray("y"));
        Desk::settle();
        QCOMPARE(told, (QByteArrayList{"ax", "by", "cb"}));
        QCOMPARE(second, told);
    }

    void namesWithTheSameTextAreTwoIcons()
    {
        FilesModel files({"\xff", "\xfe"});
        const Desk exact(&files, {kLaptop});
        QCOMPARE(exact.picture().size(), 2U);
        QVERIFY(exact.at("\xfe") != exact.at("\xff"));

        // A source that has only text gives the same text for both.
        QStandardItemModel texts;
        texts.setItemRoleNames({{Qt::DisplayRole, "name"}});
        texts.appendRow(new QStandardItem(QStringLiteral("\ufffd")));
        texts.appendRow(new QStandardItem(QStringLiteral("\ufffd")));
        DesktopPlaces places;
        MonitorIconsModel* const model = places.iconsOn(kLaptopName);
        places.setSource(&texts);
        places.setMonitors({kLaptop});
        Desk::settle();
        QCOMPARE(model->rowCount(), 2);
        QVERIFY(model->index(0).data(MonitorIconsModel::RowRole) != model->index(1).data(MonitorIconsModel::RowRole));
    }

    void aMonitorGoesAndComesBack()
    {
        const QString path = newPath();
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop, kScreen}, path);
        QVERIFY(desk.move({"a", "b"}, kScreenName, 0, 1));
        const Picture first = desk.picture();
        QCOMPARE(first.at("b"), (Spot{kScreenName, 0, 2}));
        QVERIFY(desk.save());
        const PlaceBook before = bookIn(path);

        desk.setMonitors({kLaptop});
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("c"), first.at("c"));
        QVERIFY(desk.at("b") != desk.at("c"));
        // The save of another icon keeps the places of the monitor.
        QVERIFY(desk.move({"c"}, kLaptopName, 4, 3));
        QVERIFY(desk.save());
        const PlaceBook after = bookIn(path);
        QCOMPARE(after.places.value("a").cell, before.places.value("a").cell);
        QCOMPARE(after.monitors[after.places.value("a").monitor].identity, kScreen.identity);
        QCOMPARE(after.places.value("c").cell, (Cell{4, 3}));

        desk.setMonitors({kLaptop, kScreen});
        QCOMPARE(desk.at("a"), first.at("a"));
        QCOMPARE(desk.at("b"), first.at("b"));
        QCOMPARE(desk.at("c"), (Spot{kLaptopName, 4, 3}));
        QCOMPARE(desk.resets, 0);
    }

    void aGuestThatTheUserMovesStays()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop, kScreen});
        QVERIFY(desk.move({"a", "b"}, kScreenName, 3, 3));
        desk.setMonitors({kLaptop});
        QVERIFY(desk.move({"a"}, kLaptopName, 0, 0));
        desk.setMonitors({kLaptop, kScreen});
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.at("b"), (Spot{kScreenName, 3, 4}));
    }

    void theGridChanges()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        QVERIFY(desk.move({"a"}, kLaptopName, 4, 3));
        QVERIFY(desk.move({"b"}, kLaptopName, 3, 3));
        const Picture first = desk.picture();
        desk.setMonitors({resized(kLaptop, 4, 4)});
        QCOMPARE(desk.at("b"), first.at("b"));
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 2, 3}));
        files.add("new");
        Desk::settle();
        desk.setMonitors({kLaptop});
        QCOMPARE(desk.at("a"), first.at("a"));
        QCOMPARE(desk.at("b"), first.at("b"));
        QCOMPARE(desk.at("c"), first.at("c"));
    }

    void twinsKeepTheirIcons()
    {
        DesktopMonitor left = kScreen;
        DesktopMonitor right = kScreen;
        right.name = QStringLiteral("DP-2");
        FilesModel files({"a", "b"});
        const Desk desk(&files, {left});
        QCOMPARE(desk.at("a"), (Spot{kScreenName, 0, 0}));
        desk.setMonitors({left, right});
        QVERIFY(desk.move({"b"}, right.name, 0, 0));
        desk.setMonitors({right});
        QCOMPARE(desk.at("b"), (Spot{right.name, 0, 0}));
        QCOMPARE(desk.at("a"), (Spot{right.name, 0, 1}));
        desk.setMonitors({left, right});
        QCOMPARE(desk.at("a"), (Spot{kScreenName, 0, 0}));
        QCOMPARE(desk.at("b"), (Spot{right.name, 0, 0}));
    }

    void aMonitorChangesItsConnector()
    {
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop, kScreen});
        QVERIFY(desk.move({"a"}, kScreenName, 6, 2));
        DesktopMonitor moved = kScreen;
        moved.name = QStringLiteral("DP-2");
        desk.setMonitors({kLaptop, moved});
        QCOMPARE(desk.at("a"), (Spot{moved.name, 6, 2}));
    }

    void rename_data()
    {
        QTest::addColumn<QString>("steps");
        QTest::addColumn<bool>("isGuest");
        // T is the call, R the remove, I the insert, and a dot lets the models
        // follow.
        for (const char* const steps : {"TRI", "TIR", "RTI", "ITR", "RIT", "IRT", "T.R.I", "T.I.R", "R.T.I", "I.T.R",
                                        "R.I.T", "I.R.T", "TR.I", "TI.R", "RI.T", "IR.T", "R.TI", "I.TR"}) {
            const QByteArray guest = QByteArray(steps) + ", a guest";
            QTest::newRow(steps) << QString::fromLatin1(steps) << false;
            QTest::newRow(guest.constData()) << QString::fromLatin1(steps) << true;
        }
    }

    void rename()
    {
        QFETCH(const QString, steps);
        QFETCH(const bool, isGuest);
        const QString path = newPath();
        FilesModel files({"a", "b", "c", "old"});
        const Desk desk(&files, {kLaptop, kScreen}, path);
        QVERIFY(desk.move({"b"}, kScreenName, 7, 4));
        QVERIFY(desk.move({"old"}, kScreenName, 6, 4));
        const Picture home = desk.picture();
        if (isGuest) {
            // The guest is not in the cell that it would get now, because
            // another icon was there first.
            QVERIFY(desk.move({"c"}, kLaptopName, 4, 3));
            desk.setMonitors({kLaptop});
            QVERIFY(desk.move({"c"}, kLaptopName, 0, 3));
            QVERIFY(desk.at("old") != (Spot{kLaptopName, 4, 3}));
            QVERIFY(desk.at("b") != (Spot{kLaptopName, 4, 3}));
        }
        const Picture before = desk.picture();
        for (const QChar step : steps) {
            switch (step.toLatin1()) {
            case 'T':
                desk.places->rename(QByteArray("old"), QStringLiteral("0new"));
                break;
            case 'R':
                files.remove("old");
                break;
            case 'I':
                files.add("0new");
                break;
            default:
                Desk::settle();
            }
        }
        Desk::settle();
        QCOMPARE(desk.at("0new"), before.at("old"));
        QCOMPARE(desk.at("a"), before.at("a"));
        QCOMPARE(desk.at("b"), before.at("b"));
        QCOMPARE(desk.picture().size(), 4U);
        desk.setMonitors({kLaptop, kScreen});
        QCOMPARE(desk.at("0new"), home.at("old"));
        QCOMPARE(desk.at("b"), home.at("b"));
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.size(), 4);

        // The old name is free for a new file at once.
        files.add("old");
        Desk::settle();
        QCOMPARE(desk.picture().size(), 5U);
        QVERIFY(desk.at("old") != home.at("old"));
        QCOMPARE(desk.at("0new"), home.at("old"));
    }

    void aRenameKeepsTheCellFree()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        desk.places->rename(QByteArray("a"), QByteArray("z"));
        files.remove("a");
        Desk::settle();
        files.add("n");
        Desk::settle();
        QCOMPARE(desk.at("n"), (Spot{kLaptopName, 0, 2}));
        files.add("z");
        Desk::settle();
        QCOMPARE(desk.at("z"), (Spot{kLaptopName, 0, 0}));
    }

    void renameTwiceAndBack()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        QVERIFY(desk.move({"b"}, kLaptopName, 3, 3));
        desk.places->rename(QByteArray("b"), QByteArray("c"));
        desk.places->rename(QByteArray("c"), QByteArray("d"));
        files.remove("b");
        files.add("d");
        Desk::settle();
        QCOMPARE(desk.at("d"), (Spot{kLaptopName, 3, 3}));
        desk.places->rename(QByteArray("d"), QByteArray("b"));
        desk.places->rename(QByteArray("b"), QByteArray("d"));
        Desk::settle();
        QCOMPARE(desk.at("d"), (Spot{kLaptopName, 3, 3}));
        QCOMPARE(desk.picture().size(), 2U);
    }

    void aRenameThatDoesNotHappen()
    {
        const QString path = newPath();
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop}, path);
        QVERIFY(desk.move({"b"}, kLaptopName, 3, 3));
        desk.places->setPatience(50ms);
        desk.places->rename(QByteArray("b"), QByteArray("c"));
        desk.places->rename(QByteArray("c"), QByteArray("d"));
        Desk::settle();
        QTRY_COMPARE(desk.at("b"), (Spot{kLaptopName, 3, 3}));
        QCOMPARE(desk.picture().size(), 2U);
        QVERIFY(desk.save());
        QVERIFY(bookIn(path).places.contains("b"));
        QCOMPARE(bookIn(path).places.size(), 2);
    }

    void aNewFileGoesWhereTheCallerWants()
    {
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop, kScreen});
        desk.places->expect(QStringLiteral("before"), kScreenName, 4, 2);
        files.add("before");
        Desk::settle();
        QCOMPARE(desk.at("before"), (Spot{kScreenName, 4, 2}));

        files.add("after");
        Desk::settle();
        QCOMPARE(desk.at("after"), (Spot{kLaptopName, 0, 1}));
        desk.places->expect(QStringLiteral("after"), kScreenName, 4, 2);
        Desk::settle();
        QCOMPARE(desk.at("after"), (Spot{kScreenName, 3, 2}));

        // The newer call counts, and a call for no monitor does nothing.
        desk.places->expect(QStringLiteral("c"), kScreenName, 4, 2);
        desk.places->expect(QStringLiteral("c"), kLaptopName, 99, 99);
        desk.places->expect(QStringLiteral("d"), QStringLiteral("nowhere"), 1, 1);
        desk.places->expect(QStringLiteral("e"), kLaptopName, qQNaN(), 1);
        files.add("c");
        files.add("d");
        files.add("e");
        Desk::settle();
        QCOMPARE(desk.at("c"), (Spot{kLaptopName, 4, 3}));
        QCOMPARE(desk.at("d"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("e"), (Spot{kLaptopName, 0, 2}));
    }

    void aWantedPlaceEnds()
    {
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop});
        desk.places->setPatience(20ms);
        desk.places->expect(QStringLiteral("b"), kLaptopName, 4, 2);
        QTest::qWait(40);
        files.add("b");
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
        // This file is not a new one any more, so the call waits for another.
        QTest::qWait(40);
        desk.places->expect(QStringLiteral("b"), kLaptopName, 4, 2);
        desk.places->expect(QStringLiteral("a"), kLaptopName, 4, 2);
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
    }

    void arrangeAutomatically()
    {
        const QString path = newPath();
        FilesModel files({"a", "b", "c", "d", "e", "f"});
        const Desk desk(&files, {kLaptop, kScreen}, path);
        QVERIFY(desk.move({"e"}, kScreenName, 5, 3));
        QVERIFY(desk.move({"f"}, kScreenName, 2, 1));
        QVERIFY(desk.move({"a"}, kLaptopName, 4, 3));
        QVERIFY(desk.save());
        const QByteArray text = readPlaceFile(path).value();
        const Picture first = desk.picture();

        desk.places->setArrangeAutomatically(true);
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.at("d"), (Spot{kLaptopName, 0, 3}));
        QCOMPARE(desk.at("e"), (Spot{kScreenName, 0, 0}));
        QCOMPARE(desk.at("f"), (Spot{kScreenName, 0, 1}));
        files.reverse();
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 3}));
        QVERIFY(!desk.move({"a"}, kLaptopName, 2, 2));
        QVERIFY(!desk.places->sortOnce());
        QVERIFY(!desk.places->cleanUp());
        QVERIFY(desk.save());
        QCOMPARE(readPlaceFile(path).value(), text);

        desk.places->setArrangeAutomatically(false);
        Desk::settle();
        QCOMPARE(desk.picture(), first);

        // A move to another monitor and a new file count for later too.
        desk.places->setArrangeAutomatically(true);
        QVERIFY(desk.move({"b"}, kScreenName, 7, 0));
        QCOMPARE(desk.at("b").monitor, kScreenName);
        desk.places->expect(QStringLiteral("g"), kScreenName, 7, 4);
        files.add("g");
        Desk::settle();
        QCOMPARE(desk.at("g").monitor, kScreenName);
        desk.places->setArrangeAutomatically(false);
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kScreenName, 7, 0}));
        QCOMPARE(desk.at("g"), (Spot{kScreenName, 7, 4}));
        QCOMPARE(desk.at("e"), first.at("e"));
        QCOMPARE(desk.resets, 0);
    }

    void betweenCells()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop});
        QVERIFY(desk.move({"a"}, kLaptopName, 2.4, 1.6));
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 2, 2}));
        desk.places->setAlignToGrid(false);
        QVERIFY(desk.move({"a"}, kLaptopName, 2.4, 1.6));
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 2.4, 1.6}));
        desk.places->setAlignToGrid(true);
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 2, 2}));
        desk.places->setAlignToGrid(false);
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 2.4, 1.6}));
        QVERIFY(desk.places->cleanUp());
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 2, 2}));
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
        desk.places->setAlignToGrid(true);
        desk.places->setAlignToGrid(false);
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 2, 2}));
    }

    void cleanUpKeepsThePlaceOfAGuest()
    {
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop, kScreen});
        desk.places->setAlignToGrid(false);
        QVERIFY(desk.move({"a"}, kScreenName, 6.4, 1.6));
        desk.setMonitors({kLaptop});
        QVERIFY(desk.places->cleanUp());
        desk.setMonitors({kLaptop, kScreen});
        QCOMPARE(desk.at("a"), (Spot{kScreenName, 6.4, 1.6}));
    }

    void sortOnce()
    {
        const QString path = newPath();
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop}, path);
        QVERIFY(desk.move({"b"}, kLaptopName, 4, 3));
        files.reverse();
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 4, 3}));
        QVERIFY(!desk.places->isSorted());
        QVERIFY(desk.places->sortOnce());
        QVERIFY(desk.places->isSorted());
        QCOMPARE(desk.at("c"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 2}));
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.value("b").cell, (Cell{0, 1}));
        files.reverse();
        QVERIFY(!desk.places->isSorted()); // also before the change is in the models
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 2}));
        QVERIFY(!desk.places->isSorted());
        desk.places->setArrangeAutomatically(true);
        QVERIFY(desk.places->isSorted());
    }

    void sortedOnEachMonitor()
    {
        FilesModel files({"a", "b", "c", "d"});
        const Desk desk(&files, {kLaptop, kScreen});
        QVERIFY(desk.places->isSorted());
        QVERIFY(desk.move({"c"}, kScreenName, 0, 0));
        QVERIFY(desk.move({"d"}, kScreenName, 0, 1));
        QVERIFY(desk.places->isSorted());
        QVERIFY(desk.move({"d"}, kScreenName, 3, 1));
        QVERIFY(!desk.places->isSorted());
        QVERIFY(desk.places->sortOnce());
        QVERIFY(desk.places->isSorted());
        desk.places->setAlignToGrid(false);
        QVERIFY(desk.move({"d"}, kScreenName, 0, 1.4));
        QVERIFY(!desk.places->isSorted());
    }

    void locked()
    {
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop});
        desk.places->setLocked(true);
        QVERIFY(!desk.move({"a"}, kLaptopName, 2, 2));
        QVERIFY(!desk.places->sortOnce());
        QVERIFY(!desk.places->cleanUp());
        files.add("b");
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
    }

    void moreIconsThanCells()
    {
        FilesModel files({"a", "b", "c", "d", "e", "f"});
        const DesktopMonitor small = resized(kLaptop, 1, 2);
        const Desk desk(&files, {small, resized(kScreen, 1, 2)});
        QSignalSpy spy(desk.places.get(), &DesktopPlaces::restChanged);
        QCOMPARE(desk.at("c"), (Spot{kScreenName, 0, 0}));
        QCOMPARE(desk.places->rest(), (QByteArrayList{"e", "f"}));
        QCOMPARE(desk.places->restCount(), 2);
        files.remove("a");
        Desk::settle();
        QCOMPARE(desk.at("e"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.places->rest(), QByteArrayList{"f"});
        QCOMPARE(spy.size(), 1);
        desk.setMonitors({});
        QCOMPARE(desk.places->restCount(), 5);
        QVERIFY(desk.picture().empty());
        desk.setMonitors({kLaptop, resized(kScreen, 1, 2)});
        QCOMPARE(desk.at("c"), (Spot{kScreenName, 0, 0}));
        QCOMPARE(desk.at("e"), (Spot{kLaptopName, 0, 0}));
        QCOMPARE(desk.places->restCount(), 0);
    }

    void anEmptyModelDeletesNothing()
    {
        const QString path = newPath();
        FilesModel files({"a", "b", "c"});
        Picture first;
        {
            const Desk desk(&files, {kLaptop}, path);
            QVERIFY(desk.move({"b"}, kLaptopName, 4, 3));
            first = desk.picture();
            QVERIFY(desk.save());
            const QByteArray text = readPlaceFile(path).value();
            desk.places->setEntriesComplete(false);
            files.replaceAll({});
            Desk::settle();
            QVERIFY(desk.picture().empty());
            QCOMPARE(desk.places->restCount(), 0);
            QVERIFY(desk.save());
            QCOMPARE(readPlaceFile(path).value(), text);
            files.replaceAll({"a", "b", "c", "new"});
            Desk::settle();
            QCOMPARE(desk.picture(), first); // a new one waits
            desk.places->setEntriesComplete(true);
            Desk::settle();
            QCOMPARE(desk.at("b"), first.at("b"));
            QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 1}));
            desk.places->setSource(nullptr);
            Desk::settle();
        }
        QCOMPARE(bookIn(path).places.value("b").goneNumber, 0);
    }

    void aFileThatComesBackHasItsPlace()
    {
        const QString path = newPath();
        FilesModel files({"a", "b"});
        {
            const Desk desk(&files, {kLaptop}, path);
            QVERIFY(desk.move({"a"}, kLaptopName, 4, 3));
            files.remove("a");
            Desk::settle();
            QVERIFY(desk.save());
            QVERIFY(bookIn(path).places.value("a").goneNumber > 0);
        }
        const Desk desk(&files, {kLaptop}, path);
        files.add("a");
        Desk::settle();
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 4, 3}));
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.value("a").goneNumber, 0);
    }

    /// During a "Replace", the old file is away for a moment, and another new file can come just then.
    void aNewFileGivesTheCellBack()
    {
        const QString path = newPath();
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop}, path);
        files.remove("b");
        files.add("new");
        Desk::settle();
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 1}));
        files.add("b");
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 3}));
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.value("b").cell, (Cell{0, 1}));
        QCOMPARE(bookIn(path).places.value("new").cell, (Cell{0, 3}));

        // The user put this one there, so it stays.
        files.remove("b");
        files.add("moved");
        Desk::settle();
        QVERIFY(desk.move({"moved"}, kLaptopName, 3, 3));
        QVERIFY(desk.move({"moved"}, kLaptopName, 0, 1));
        files.add("b");
        Desk::settle();
        QCOMPARE(desk.at("moved"), (Spot{kLaptopName, 0, 1}));
    }

    /// The cell that the app wanted is taken, so the new file is only a guest in the cell beside it.
    void aGuestGivesTheCellBack()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        files.remove("b");
        desk.places->expect(QStringLiteral("new"), kLaptopName, 0, 2);
        files.add("new");
        Desk::settle();
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 1}));
        files.add("b");
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 3}));
    }

    /// A new file that waits for its monitor in the cell still goes home.
    void aGuestKeepsItsOwnPlace()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop, kScreen});
        QVERIFY(desk.move({"b"}, kScreenName, 0, 1));
        files.add("new");
        Desk::settle();
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 1}));
        // Without its place, the new file would go to the cell that gets free here.
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        // One update brings both changes.
        files.remove("b");
        desk.places->setMonitors({kScreen});
        Desk::settle();
        QCOMPARE(desk.at("new"), (Spot{kScreenName, 0, 1}));
        files.add("b");
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kScreenName, 0, 1}));
        desk.setMonitors({kLaptop, kScreen});
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 1}));
    }

    /// The new file is away for a moment too.
    void aNewFileThatComesBackGivesTheCellBack()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        files.remove("b");
        files.add("new");
        Desk::settle();
        files.remove("new");
        Desk::settle();
        files.add("new");
        Desk::settle();
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 1}));
        files.add("b");
        Desk::settle();
        QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 3}));
    }

    /// The new file had the cell last, but it is not the one that left it first.
    void theFirstOwnerKeepsTheCell()
    {
        for (const bool isOneUpdate : {false, true}) {
            FilesModel files({"a", "b", "c"});
            const Desk desk(&files, {kLaptop});
            files.remove("b");
            files.add("new");
            Desk::settle();
            QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 1}));
            files.remove("new");
            Desk::settle();
            files.add("b");
            if (!isOneUpdate) {
                Desk::settle();
                QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
            }
            files.add("new");
            Desk::settle();
            QCOMPARE(desk.at("b"), (Spot{kLaptopName, 0, 1}));
            // The free cell that is nearest to its old one.
            QCOMPARE(desk.at("new"), (Spot{kLaptopName, 1, 1}));
        }
    }

    /// The source shows the new name and a new file before the rename is told.
    void aLateRenameGetsTheCellBack()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop});
        files.remove("b");
        files.add("new");
        files.add("y");
        Desk::settle();
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 1}));
        desk.places->rename(QByteArray("b"), QByteArray("y"));
        Desk::settle();
        QCOMPARE(desk.at("y"), (Spot{kLaptopName, 0, 1}));
        QCOMPARE(desk.at("new"), (Spot{kLaptopName, 0, 3}));
    }

    void aFileThatWentAwayBetweenTwoStartsIsGone()
    {
        const QString path = newPath();
        PlaceBook book{{{kLaptop.identity, kLaptop.name, false}}, {}};
        book.places.insert("away", {0, {1, 1}, 0});
        QVERIFY(writePlaceFile(path, placesToText(book)));
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop}, path);
        QVERIFY(desk.save());
        QVERIFY(bookIn(path).places.value("away").goneNumber > 0);
        QCOMPARE(bookIn(path).places.value("a").goneNumber, 0);
    }

    void theFileDoesNotGrowForEver()
    {
        const QString path = newPath();
        PlaceBook book{{{kLaptop.identity, kLaptop.name, false}}, {}};
        for (int i = 1; i <= kMaxSavedPlaces + 10; ++i) {
            book.places.insert(QByteArray::number(i), {0, {1, 1}, i});
        }
        QVERIFY(writePlaceFile(path, placesToText(book)));
        QCOMPARE(bookIn(path).places.size(), kMaxSavedPlaces);
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop}, path);
        QVERIFY(desk.save());
        QCOMPARE(bookIn(path).places.size(), kMaxSavedPlaces);
        QVERIFY(!bookIn(path).places.contains("11"));
        QVERIFY(bookIn(path).places.contains("12"));
        QVERIFY(bookIn(path).places.contains("a"));
    }

    void savesOnlyChanges()
    {
        const QString path = newPath();
        FilesModel files({"a", "b"});
        {
            const Desk desk(&files, {kLaptop}, path);
            QVERIFY(!QFileInfo::exists(path)); // the changes are joined
            QTRY_VERIFY(QFileInfo::exists(path));
        }
        QCOMPARE(QFileInfo(path).permissions() & QFileDevice::Permissions(0x0077), QFileDevice::Permissions());
        // Any write replaces the file.
        QFile open(path);
        QVERIFY(open.open(QIODevice::ReadWrite));
        const QDateTime past = QDateTime::fromSecsSinceEpoch(1'000'000'000);
        QVERIFY(open.setFileTime(past, QFileDevice::FileModificationTime));
        open.close();
        {
            const Desk desk(&files, {kLaptop, kScreen}, path);
            files.remove("a");
            Desk::settle();
            files.add("a");
            Desk::settle();
            QTest::qWait(700);
        }
        QCOMPARE(QFileInfo(path).lastModified(), past);
        {
            const Desk desk(&files, {kLaptop}, path);
            QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        } // the end saves
        QCOMPARE(bookIn(path).places.value("a").cell, (Cell{3, 3}));
    }

    void keepsAFileThatItCannotKnow()
    {
        const QString path = newPath();
        const QByteArray newer = R"({"version":2,"places":"something else"})";
        QVERIFY(writePlaceFile(path, newer));
        FilesModel files({"a"});
        {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("version 2 is newer")));
            const Desk desk(&files, {kLaptop}, path);
            QVERIFY(!desk.places->problem().isEmpty());
            QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
            QVERIFY(!desk.save());
        }
        QCOMPARE(readPlaceFile(path).value(), newer);
    }

    void tellsThatItCannotWrite()
    {
        const QString folder = m_home.path(QStringLiteral("later"));
        FilesModel files({"a"});
        const Desk desk(&files, {kLaptop}, folder + QStringLiteral("/places.json"));
        QCOMPARE(desk.places->problem(), QString());
        QVERIFY(writePlaceFile(folder, "x"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot make its folder")));
        QVERIFY(!desk.save());
        QVERIFY(!desk.places->problem().isEmpty());
        // It writes the same places when the folder can be made.
        QVERIFY(QFile::remove(folder));
        QVERIFY(desk.save());
        QCOMPARE(desk.places->problem(), QString());
        QCOMPARE(desk.at("a"), (Spot{kLaptopName, 0, 0}));
    }

    void anIconIsNeverOnTwoMonitors()
    {
        FilesModel files({"a", "b"});
        const Desk desk(&files, {kLaptop, kScreen});
        int inserts = 0;
        for (const MonitorIconsModel* const model : desk.models) {
            QObject::connect(model, &QAbstractItemModel::rowsInserted, desk.places.get(), [&] {
                ++inserts;
                static_cast<void>(desk.picture()); // stops when an icon is there twice
            });
        }
        QVERIFY(desk.move({"a"}, kScreenName, 0, 0));
        QVERIFY(desk.move({"a"}, kLaptopName, 3, 3));
        QCOMPARE(inserts, 2);
    }

    void aSlotCanCallTheObject()
    {
        FilesModel files({"a", "b", "c"});
        const Desk desk(&files, {kLaptop, kScreen});
        bool isDone = false;
        QObject::connect(desk.models[0], &QAbstractItemModel::rowsRemoved, desk.places.get(), [&] {
            if (!std::exchange(isDone, true)) {
                desk.move({"b", "c"}, kScreenName, 0, 0);
                desk.places->sortOnce();
            }
        });
        QVERIFY(desk.move({"a"}, kScreenName, 0, 0));
        Desk::settle();
        QVERIFY(isDone);
        QCOMPARE(desk.at("a"), (Spot{kScreenName, 0, 0}));
        QCOMPARE(desk.at("c"), (Spot{kScreenName, 0, 2}));
        QCOMPARE(desk.picture().size(), 3U);
    }

    void speed()
    {
        QByteArrayList names;
        for (int i = 0; i < 5000; ++i) {
            names.append("file with a usual name " + QByteArray::number(i));
        }
        FilesModel files(names);
        DesktopPlaces places;
        MonitorIconsModel* const model = places.iconsOn(kLaptopName);
        const DesktopMonitor large = resized(kLaptop, 100, 60);
        const QString path = newPath();
        QElapsedTimer timer;
        const auto measure = [&timer](const char* what, int count, auto&& change) {
            timer.start();
            for (int i = 0; i < count; ++i) {
                change(i);
                QCoreApplication::processEvents();
            }
            const double took = double(timer.nsecsElapsed()) / 1e6 / count;
            qInfo("%s: %.3f ms", what, took);
            return took;
        };
        measure("5000 new entries", 1, [&](int) {
            places.setStateFile(path);
            places.setSource(&files);
            places.setMonitors({large, resized(kScreen, 100, 60)});
        });
        QCOMPARE(model->rowCount(), 5000);
        const double add = measure("one more entry", 50, [&](int i) {
            files.add("added " + QByteArray::number(i));
        });
        const double remove = measure("one entry less", 50, [&](int i) {
            files.remove("added " + QByteArray::number(i));
        });
        measure("a move of 100 icons", 20, [&](int i) {
            QVariantList group;
            for (int n = 0; n < 100; ++n) {
                group.append(names[i * 100 + n]);
            }
            places.move(group, kScreenName, i, i);
        });
        measure("a monitor goes or comes", 10, [&](int i) {
            places.setMonitors(i % 2 == 0 ? QList<DesktopMonitor>{resized(kScreen, 100, 60)}
                                          : QList<DesktopMonitor>{large, resized(kScreen, 100, 60)});
        });
        QCOMPARE(model->rowCount(), 5000 - 2000);
        // A debug build with sanitizers is far slower than a release build.
        QVERIFY(add < 250);
        QVERIFY(remove < 250);
    }

    /// The largest file: 5000 files are there, and the others are gone.
    void speedOfTheLargestFile()
    {
        PlaceBook book{{{kLaptop.identity, kLaptop.name}}, {}};
        QByteArrayList names;
        for (int i = 0; i < kMaxSavedPlaces; ++i) {
            const QByteArray name = "file with a usual name " + QByteArray::number(i);
            const bool isHere = i < 5000;
            book.places.insert(name, {0, {double(i / 60 % 100), double(i % 60)}, isHere ? 0 : i});
            if (isHere) {
                names.append(name);
            }
        }
        const QByteArray text = placesToText(book);
        FilesModel files(names);
        std::map<QByteArray, std::vector<double>> times;
        QElapsedTimer timer;
        const auto measure = [&](const char* what, auto&& step) {
            timer.start();
            step();
            times[what].push_back(double(timer.nsecsElapsed()) / 1e6);
        };
        for (int run = 0; run < 15; ++run) {
            const QString path = newPath();
            QVERIFY(writePlaceFile(path, text));
            DesktopPlaces places;
            measure("1 the read", [&] {
                places.setStateFile(path);
            });
            places.setSource(&files);
            places.setMonitors({resized(kLaptop, 100, 60)});
            measure("2 the first update", [&] {
                QCoreApplication::processEvents();
            });
            measure("3 a move, with the start of the write", [&] {
                QVERIFY(places.move({names[0]}, kLaptopName, 99, 59));
            });
            measure("4 the write in the thread", [&] {
                QVERIFY(places.waitForSaved(10s));
            });
            // Three of the gone files had the cell of the move.
            QCOMPARE(bookIn(path).places.size(), kMaxSavedPlaces - 3);
        }
        for (auto& [what, all] : times) {
            std::ranges::sort(all);
            qInfo("%s: median %.2f ms, worst %.2f ms", what.constData(), all[all.size() / 2], all.back());
        }
    }
};

QTEST_GUILESS_MAIN(TestDesktopPlaces)
#include "test_desktopplaces.moc"
