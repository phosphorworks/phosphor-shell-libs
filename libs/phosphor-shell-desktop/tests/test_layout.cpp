// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "layout.h"

#include <QTest>

#include <vector>

using namespace PhosphorShellDesktop;

namespace {

DesktopMonitor monitor(const char* identity, const char* name, int columns, int rows, bool primary = false)
{
    return {QString::fromLatin1(identity), QString::fromLatin1(name), columns, rows, primary};
}

/// One case: the entries are a, b, c and so on.
struct Case
{
    std::vector<DesktopMonitor> monitors;
    PlaceBook book;
    std::vector<QByteArray> entries;
    std::vector<Placement> before;
    bool align = true;
    bool gridsChanged = true;

    [[nodiscard]] Layout run() const
    {
        return placeEntries({monitors, entries, book, before, align, gridsChanged});
    }
};

const SavedMonitor kA{QStringLiteral("A"), QStringLiteral("DP-1"), false};
const SavedMonitor kB{QStringLiteral("B"), QStringLiteral("DP-2"), false};

} // namespace

namespace QTest {
template<>
char* toString(const PhosphorShellDesktop::Placement& place)
{
    return qstrdup(
        qPrintable(QStringLiteral("%1:%2,%3").arg(place.monitor).arg(place.cell.column).arg(place.cell.row)));
}
} // namespace QTest

class TestLayout : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void monitorsHaveOneOrder()
    {
        const std::vector<DesktopMonitor> ordered =
            orderedMonitors({monitor("C", "DP-3", 4, 4), monitor("B", "DP-2", -3, 99999, true),
                             monitor("A", "DP-1", 4, 4, true), monitor("D", "", 4, 4), monitor("E", "DP-3", 9, 9)});
        QCOMPARE(ordered.size(), 3U);
        QCOMPARE(ordered[0], monitor("A", "DP-1", 4, 4, true));
        QCOMPARE(ordered[1], monitor("B", "DP-2", 0, kMaxCells, false));
        QCOMPARE(ordered[2], monitor("C", "DP-3", 4, 4, false));
        QVERIFY(orderedMonitors({}).empty());
        QVERIFY(!orderedMonitors({monitor("", "x", 1, 1)})[0].primary);
    }

    void findsTheMonitor_data()
    {
        QTest::addColumn<QString>("identity");
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("twinIsKnown");
        QTest::addColumn<QList<DesktopMonitor>>("monitors");
        QTest::addColumn<QString>("found");

        const auto row = [](const char* tag, const char* identity, const char* name, bool twinIsKnown,
                            const QList<DesktopMonitor>& monitors, const char* found) {
            QTest::newRow(tag) << QString::fromLatin1(identity) << QString::fromLatin1(name) << twinIsKnown << monitors
                               << QString::fromLatin1(found);
        };
        const QList<DesktopMonitor> twins{monitor("A", "DP-1", 1, 1), monitor("A", "DP-2", 1, 1)};
        row("same", "A", "DP-1", false, {monitor("A", "DP-1", 1, 1)}, "DP-1");
        row("another connector", "A", "DP-1", false, {monitor("B", "DP-1", 1, 1), monitor("A", "DP-7", 1, 1)}, "DP-7");
        row("another monitor there", "A", "DP-1", false, {monitor("B", "DP-1", 1, 1)}, "");
        row("no identity", "", "DP-2", false, {monitor("", "DP-1", 1, 1), monitor("", "DP-2", 1, 1)}, "DP-2");
        row("no identity, not there", "", "DP-3", false, {monitor("", "DP-1", 1, 1)}, "");
        row("identity not told now", "A", "DP-1", false, {monitor("", "DP-1", 1, 1)}, "DP-1");
        row("twins", "A", "DP-2", true, twins, "DP-2");
        row("twins, new names", "A", "DP-5", false, twins, "");
        row("one twin left, the other one", "A", "DP-2", true, {monitor("A", "DP-1", 1, 1)}, "");
        row("one twin left, this one", "A", "DP-1", true, {monitor("A", "DP-1", 1, 1)}, "DP-1");
        row("a third connector, the first twin", "A", "DP-1", true, {monitor("A", "DP-3", 1, 1)}, "DP-3");
        row("one twin left, no icons of the other one", "A", "DP-2", false, {monitor("A", "DP-1", 1, 1)}, "DP-1");
    }

    void findsTheMonitor()
    {
        QFETCH(const QString, identity);
        QFETCH(const QString, name);
        QFETCH(const bool, twinIsKnown);
        QFETCH(const QList<DesktopMonitor>, monitors);
        QFETCH(const QString, found);
        std::vector<SavedMonitor> known{{identity, name}};
        if (twinIsKnown) {
            known.push_back(
                {identity, name == QLatin1String("DP-1") ? QStringLiteral("DP-2") : QStringLiteral("DP-1")});
        }
        const int index = findMonitor(known, 0, monitors);
        QCOMPARE(index < 0 ? QString() : monitors[index].name, found);
    }

    void marksTwins()
    {
        PlaceBook book{{kA}, {}};
        const std::vector<DesktopMonitor> alone{monitor("A", "DP-4", 1, 1)};
        QVERIFY(refreshMonitors(book, alone));
        QCOMPARE(book.monitors[0].name, QStringLiteral("DP-4"));
        QVERIFY(!refreshMonitors(book, alone));

        const std::vector<DesktopMonitor> twins{monitor("A", "DP-1", 1, 1), monitor("A", "DP-4", 1, 1)};
        QVERIFY(refreshMonitors(book, twins));
        QVERIFY(book.monitors[0].hadTwin);
        QCOMPARE(recordMonitor(book, twins, 1), 0);
        QCOMPARE(recordMonitor(book, twins, 0), 1);
        QVERIFY(book.monitors[1].hadTwin);

        // On a third connector, only the icons of the first twin are at home.
        const std::vector<DesktopMonitor> third{monitor("A", "DP-3", 1, 1)};
        QCOMPARE(findMonitor(book.monitors, 0, third), 0);
        QCOMPARE(findMonitor(book.monitors, 1, third), -1);
        QCOMPARE(recordMonitor(book, third, 0), 0);
        QVERIFY(!refreshMonitors(book, third));

        // The other twin alone does not take the icons of this one.
        const std::vector<DesktopMonitor> other{twins[0]};
        QVERIFY(!refreshMonitors(book, other));
        QCOMPARE(findMonitor(book.monitors, 0, other), -1);
    }

    void places_data()
    {
        QTest::addColumn<Case>("given");
        QTest::addColumn<std::vector<Placement>>("places");
        QTest::addColumn<std::vector<int>>("toSave");
        const DesktopMonitor a = monitor("A", "DP-1", 3, 2, true);
        const DesktopMonitor b = monitor("B", "DP-2", 2, 2);
        const Placement none;

        QTest::newRow("new files fill the columns")
            << Case{{a}, {}, {"a", "b", "c"}, {}} << std::vector<Placement>{{0, {0, 0}}, {0, {0, 1}}, {0, {1, 0}}}
            << std::vector<int>{0, 1, 2};
        QTest::newRow("a new file takes the first hole")
            << Case{{a}, {{kA}, {{"a", {0, {0, 0}}}, {"c", {0, {1, 0}}}}}, {"a", "b", "c"}, {}}
            << std::vector<Placement>{{0, {0, 0}}, {0, {0, 1}}, {0, {1, 0}}} << std::vector<int>{1};
        QTest::newRow("saved places") << Case{{a, b},
                                              {{kB, kA}, {{"a", {0, {1, 1}}}, {"b", {1, {2, 0}}}}},
                                              {"a", "b"},
                                              {}}
                                      << std::vector<Placement>{{1, {1, 1}}, {0, {2, 0}}} << std::vector<int>{};
        QTest::newRow("the monitor is away")
            << Case{{a}, {{kB, kA}, {{"a", {0, {1, 1}}}, {"b", {1, {1, 1}}}}}, {"a", "b"}, {}}
            << std::vector<Placement>{{0, {0, 1}}, {0, {1, 1}}} << std::vector<int>{};
        QTest::newRow("the cell is outside")
            << Case{{a}, {{kA}, {{"a", {0, {9, 1}}}, {"b", {0, {2, 1}}}}}, {"a", "b"}, {}}
            << std::vector<Placement>{{0, {1, 1}}, {0, {2, 1}}} << std::vector<int>{};
        QTest::newRow("two files with one cell")
            << Case{{a}, {{kA}, {{"a", {0, {0, 0}}}, {"b", {0, {0, 0}}}}}, {"a", "b"}, {}, true, false}
            << std::vector<Placement>{{0, {0, 0}}, {0, {0, 1}}} << std::vector<int>{};
        QTest::newRow("two files with one cell, the grids changed")
            << Case{{a}, {{kA}, {{"a", {0, {0, 0}}}, {"b", {0, {0, 0}}}}}, {"a", "b"}, {}}
            << std::vector<Placement>{{0, {0, 0}}, {0, {0, 1}}} << std::vector<int>{};
        QTest::newRow("two files with one cell, the second one has it")
            << Case{{a}, {{kA}, {{"a", {0, {0, 0}}}, {"b", {0, {0, 0}}}}}, {"a", "b"}, {none, {0, {0, 0}}}}
            << std::vector<Placement>{{0, {0, 1}}, {0, {0, 0}}} << std::vector<int>{};
        QTest::newRow("a file comes back, a guest has its cell")
            << Case{{a},  {{kA, kB}, {{"a", {0, {0, 0}}}, {"b", {1, {0, 0}}}}}, {"a", "b"}, {none, {0, {0, 0}}}, true,
                    false}
            << std::vector<Placement>{{0, {0, 1}}, {0, {0, 0}}} << std::vector<int>{};
        QTest::newRow("the grid grows again, a guest has the cell")
            << Case{{a},        {{kA, kB}, {{"a", {0, {0, 0}}}, {"b", {1, {0, 0}}}}},
                    {"a", "b"}, {{0, {2, 1}}, {0, {0, 0}}},
                    true,       true}
            << std::vector<Placement>{{0, {0, 0}}, {0, {0, 1}}} << std::vector<int>{};
        QTest::newRow("too many for the primary monitor")
            << Case{{monitor("A", "DP-1", 1, 1, true), monitor("B", "DP-2", 1, 2)}, {}, {"a", "b", "c", "d"}, {}}
            << std::vector<Placement>{{0, {0, 0}}, {1, {0, 0}}, {1, {0, 1}}, none} << std::vector<int>{0, 1, 2};
        QTest::newRow("no monitor") << Case{{}, {{kA}, {{"a", {0, {0, 0}}}}}, {"a", "b"}, {}}
                                    << std::vector<Placement>{none, none} << std::vector<int>{};
        QTest::newRow("a monitor with no cells")
            << Case{{monitor("A", "DP-1", 0, 5, true), b}, {{kA}, {{"a", {0, {0, 0}}}}}, {"a"}, {}}
            << std::vector<Placement>{{1, {0, 0}}} << std::vector<int>{};
        QTest::newRow("between cells, aligned")
            << Case{{a}, {{kA}, {{"a", {0, {0.6, 0.4}}}}}, {"a", "b"}, {}}
            << std::vector<Placement>{{0, {1, 0}}, {0, {0, 0}}} << std::vector<int>{1};
        QTest::newRow("between cells: a new file goes where nothing is covered")
            << Case{{a}, {{kA}, {{"a", {0, {0.4, 0.4}}}}}, {"a", "b"}, {}, false}
            << std::vector<Placement>{{0, {0.4, 0.4}}, {0, {2, 0}}} << std::vector<int>{1};
        QTest::newRow("between cells: a partly covered cell is better than none")
            << Case{{monitor("A", "DP-1", 1, 2, true)}, {{kA}, {{"a", {0, {0, 0.4}}}}}, {"a", "b"}, {}, false}
            << std::vector<Placement>{{0, {0, 0.4}}, {0, {0, 1}}} << std::vector<int>{1};
    }

    void places()
    {
        QFETCH(const Case, given);
        QFETCH(const std::vector<Placement>, places);
        QFETCH(const std::vector<int>, toSave);
        const Layout layout = given.run();
        QCOMPARE(layout.places.size(), places.size());
        for (std::size_t i = 0; i < places.size(); ++i) {
            QCOMPARE(layout.places[i], places[i]);
        }
        QCOMPARE(layout.toSave, toSave);
    }

    void fillsTheColumnsInOrder()
    {
        const std::vector<DesktopMonitor> monitors{monitor("A", "DP-1", 3, 2, true), monitor("B", "DP-2", 2, 1)};
        const std::vector<Placement> places{{0, {2, 1}}, {1, {1, 0}}, {}, {0, {0, 0}}, {0, {1, 1}}};
        const std::vector<Placement> ordered{{0, {0, 0}}, {1, {0, 0}}, {}, {0, {0, 1}}, {0, {1, 0}}};
        QCOMPARE(inOrder(monitors, places), ordered);
    }

    void movesAGroup_data()
    {
        QTest::addColumn<std::vector<Placement>>("before");
        QTest::addColumn<std::vector<int>>("group");
        QTest::addColumn<Placement>("target");
        QTest::addColumn<bool>("align");
        QTest::addColumn<std::vector<Placement>>("after");
        using Places = std::vector<Placement>;
        // The monitors have 6x4 and 2x2 cells.
        QTest::newRow("one") << Places{{0, {0, 0}}, {0, {1, 0}}} << std::vector<int>{0} << Placement{0, {3, 2}} << true
                             << Places{{0, {3, 2}}, {0, {1, 0}}};
        QTest::newRow("onto a taken cell") << Places{{0, {0, 0}}, {0, {3, 2}}} << std::vector<int>{0}
                                           << Placement{0, {3, 2}} << true << Places{{0, {2, 2}}, {0, {3, 2}}};
        QTest::newRow("keeps the shape") << Places{{0, {0, 0}}, {0, {1, 1}}} << std::vector<int>{0, 1}
                                         << Placement{0, {3, 2}} << true << Places{{0, {3, 2}}, {0, {4, 3}}};
        QTest::newRow("over its own cells")
            << Places{{0, {0, 0}}, {0, {1, 0}}, {0, {2, 0}}} << std::vector<int>{0, 1, 2} << Placement{0, {1, 0}}
            << true << Places{{0, {1, 0}}, {0, {2, 0}}, {0, {3, 0}}};
        QTest::newRow("stops at the edge") << Places{{0, {0, 0}}, {0, {1, 1}}} << std::vector<int>{0, 1}
                                           << Placement{0, {99, -5}} << true << Places{{0, {4, 0}}, {0, {5, 1}}};
        QTest::newRow("the last one is the first one")
            << Places{{0, {0, 0}}, {0, {1, 1}}} << std::vector<int>{1, 0} << Placement{0, {0, 0}} << true
            << Places{{0, {0, 0}}, {0, {1, 1}}};
        QTest::newRow("the whole group goes beside a taken cell")
            << Places{{0, {0, 0}}, {0, {1, 0}}, {0, {4, 1}}} << std::vector<int>{0, 1} << Placement{0, {3, 1}} << true
            << Places{{0, {2, 1}}, {0, {3, 1}}, {0, {4, 1}}};
        QTest::newRow("too wide for the other monitor")
            << Places{{0, {0, 0}}, {0, {3, 0}}} << std::vector<int>{0, 1} << Placement{1, {0, 0}} << true
            << Places{{1, {0, 0}}, {1, {1, 0}}};
        QTest::newRow("the other monitor is full")
            << Places{{0, {0, 0}}, {0, {1, 0}}, {1, {0, 0}}, {1, {0, 1}}, {1, {1, 0}}} << std::vector<int>{0, 1}
            << Placement{1, {0, 0}} << true << Places{{1, {1, 1}}, {0, {1, 0}}, {1, {0, 0}}, {1, {0, 1}}, {1, {1, 0}}};
        QTest::newRow("a full monitor keeps its own icons")
            << Places{{0, {0, 0}}, {1, {0, 0}}, {1, {0, 1}}, {1, {1, 0}}, {1, {1, 1}}} << std::vector<int>{0, 1}
            << Placement{1, {0, 0}} << true << Places{{0, {0, 0}}, {1, {0, 0}}, {1, {0, 1}}, {1, {1, 0}}, {1, {1, 1}}};
        QTest::newRow("between cells") << Places{{0, {0, 0}}, {0, {1, 0}}} << std::vector<int>{0, 1}
                                       << Placement{0, {2.25, 1.75}} << false
                                       << Places{{0, {2.25, 1.75}}, {0, {3.25, 1.75}}};
        QTest::newRow("between cells, aligned")
            << Places{{0, {0, 0}}} << std::vector<int>{0} << Placement{0, {2.25, 1.75}} << true << Places{{0, {2, 2}}};
        QTest::newRow("between cells, onto a taken cell")
            << Places{{0, {0, 0}}, {0, {3, 2}}} << std::vector<int>{0} << Placement{0, {3.2, 2.2}} << false
            << Places{{0, {2.2, 2.2}}, {0, {3, 2}}};
        QTest::newRow("from two monitors, the first one from the other monitor")
            << Places{{1, {0, 0}}, {0, {0, 0}}} << std::vector<int>{0, 1} << Placement{0, {5, 3}} << true
            << Places{{0, {5, 3}}, {0, {4, 3}}};
        QTest::newRow("from two monitors, each part keeps its shape")
            << Places{{1, {0, 0}}, {1, {1, 1}}, {0, {0, 0}}, {0, {0, 2}}} << std::vector<int>{0, 2, 1, 3}
            << Placement{0, {3, 1}} << true << Places{{0, {3, 1}}, {0, {4, 2}}, {0, {2, 1}}, {0, {2, 3}}};
        QTest::newRow("from two monitors, only one fits")
            << Places{{0, {0, 0}}, {0, {1, 0}}, {1, {0, 0}}, {1, {0, 1}}, {1, {1, 0}}} << std::vector<int>{0, 2, 1}
            << Placement{1, {1, 1}} << true << Places{{1, {1, 1}}, {0, {1, 0}}, {1, {0, 0}}, {1, {0, 1}}, {1, {1, 0}}};
        QTest::newRow("too wide, the first one is on the right")
            << Places{{0, {5, 0}}, {0, {0, 0}}} << std::vector<int>{0, 1} << Placement{1, {0, 1}} << true
            << Places{{1, {0, 1}}, {1, {0, 0}}};
        QTest::newRow("too wide, not at the left edge")
            << Places{{0, {0, 0}}, {0, {3, 0}}} << std::vector<int>{0, 1} << Placement{1, {1, 0}} << true
            << Places{{1, {1, 0}}, {1, {0, 0}}};
        QTest::newRow("no such monitor") << Places{{0, {0, 0}}} << std::vector<int>{0} << Placement{7, {1, 1}} << true
                                         << Places{{0, {0, 0}}};
        QTest::newRow("no number") << Places{{0, {0, 0}}} << std::vector<int>{0} << Placement{0, {qQNaN(), 1}} << true
                                   << Places{{0, {0, 0}}};
    }

    void movesAGroup()
    {
        QFETCH(const std::vector<Placement>, before);
        QFETCH(const std::vector<int>, group);
        QFETCH(const Placement, target);
        QFETCH(const bool, align);
        QFETCH(const std::vector<Placement>, after);
        const std::vector<DesktopMonitor> monitors{monitor("A", "DP-1", 6, 4, true), monitor("B", "DP-2", 2, 2)};
        const std::vector<Placement> moved = moveGroup(monitors, before, group, target, align);
        for (std::size_t i = 0; i < after.size(); ++i) {
            QCOMPARE(moved[i], after[i]);
        }
    }

    void dropsTheFilesThatWentAwayFirst()
    {
        PlaceBook book{{kA}, {}};
        for (int i = 1; i < kMaxSavedPlaces; ++i) {
            book.places.insert(QByteArray::number(i), {0, {0, 0}, i});
        }
        book.places.insert("last", {0, {0, 0}, kMaxGoneNumber});
        QVERIFY(!pruneGone(book));
        book.places.insert("here", {0, {1, 1}, 0});
        QVERIFY(pruneGone(book));
        QCOMPARE(book.places.size(), kMaxSavedPlaces);
        QVERIFY(book.places.contains("here"));
        QVERIFY(book.places.contains("last"));
        QVERIFY(!book.places.contains("1"));

        // A file that is there never loses its place.
        for (int i = 0; i < kMaxSavedPlaces; ++i) {
            book.places.insert("here " + QByteArray::number(i), {0, {0, 0}, 0});
        }
        QVERIFY(pruneGone(book));
        QCOMPARE(book.places.size(), kMaxSavedPlaces + 1);
        QVERIFY(!pruneGone(book));
    }
};

QTEST_GUILESS_MAIN(TestLayout)
#include "test_layout.moc"
