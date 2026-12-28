// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "desk.h"
#include "placefile.h"
#include "testhome.h"

#include <QFile>
#include <QRandomGenerator>
#include <QTest>

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

/// Random steps with fixed seeds, so that each run is the same.
class TestRandom : public QObject
{
    Q_OBJECT

private:
    TestHome m_home;
    int m_files = 0;

    /// The saved places. The monitor is the identity here.
    using SavedPlaces = std::map<QByteArray, Spot>;

    QString newPath()
    {
        return m_home.path(QStringLiteral("random-%1.json").arg(++m_files));
    }

    static SavedPlaces savedPlaces(const QString& path)
    {
        const PlaceBook book = parsePlaces(readPlaceFile(path).value()).book;
        SavedPlaces places;
        for (auto place = book.places.cbegin(); place != book.places.cend(); ++place) {
            places[place.key()] = {book.monitors[place->monitor].identity, place->cell.column, place->cell.row};
        }
        return places;
    }

    /// True when `now` has each place of `before`, but for the names in `except`.
    static bool hasPlacesOf(const SavedPlaces& now, const SavedPlaces& before, const std::set<QByteArray>& except)
    {
        return std::ranges::all_of(before, [&](const auto& saved) {
            const auto found = now.find(saved.first);
            return except.contains(saved.first) || (found != now.end() && found->second == saved.second);
        });
    }

    static QByteArray text(const Picture& picture)
    {
        QByteArray text;
        for (const auto& [name, spot] : picture) {
            text += ' ' + name + '=' + spot.monitor.toUtf8() + ':' + QByteArray::number(spot.column) + ','
                + QByteArray::number(spot.row);
        }
        return text + '\n';
    }

    static QByteArray text(const QList<DesktopMonitor>& monitors)
    {
        QByteArray text;
        for (const DesktopMonitor& monitor : monitors) {
            text += '[' + monitor.identity.toUtf8() + '@' + monitor.name.toUtf8() + (monitor.primary ? "*]" : "]");
        }
        return text;
    }

private Q_SLOTS:
    void steps_data()
    {
        QTest::addColumn<bool>("align");
        QTest::newRow("aligned") << true;
        QTest::newRow("between cells") << false;
    }

    /// Random steps, with a check of each rule after each step.
    void steps()
    {
        QFETCH(const bool, align);
        QRandomGenerator random(20261228);
        const auto below = [&random](int limit) {
            return int(random.bounded(limit));
        };
        const DesktopMonitor third{QStringLiteral("Third"), QStringLiteral("DP-2"), 4, 3, false};
        for (int round = 0; round < 10; ++round) {
            const QString path = newPath();
            QByteArrayList names;
            for (int i = below(60); i >= 0; --i) {
                names.append("start" + QByteArray::number(i));
            }
            FilesModel files(names);
            QList<DesktopMonitor> all{kLaptop, kScreen, third};
            auto desk = std::make_unique<Desk>(&files, all, path);
            desk->places->setAlignToGrid(align);
            Desk::settle();
            int number = 0;
            QVERIFY(desk->save());
            SavedPlaces saved = savedPlaces(path);
            for (int step = 0; step < 60; ++step) {
                const QByteArray context = "round " + QByteArray::number(round) + " step " + QByteArray::number(step);
                const Picture before = desk->picture();
                const QByteArrayList namesBefore = files.names();
                const QByteArrayList restBefore = desk->places->rest();
                const auto othersStay = [&](const QByteArray& except) {
                    const Picture now = desk->picture();
                    return std::ranges::all_of(before, [&](const auto& icon) {
                        const auto found = now.find(icon.first);
                        return icon.first == except || (found != now.end() && found->second == icon.second);
                    });
                };
                std::set<QByteArray> touched; // by the user
                std::set<QByteArray> moved;
                const int action = below(8);
                if (action == 0) {
                    const QByteArray name = "new" + QByteArray::number(++number);
                    files.add(name);
                    Desk::settle();
                    QVERIFY2(othersStay({}), context.constData());
                } else if (action == 1 && !namesBefore.isEmpty()) {
                    const QByteArray name = namesBefore[below(int(namesBefore.size()))];
                    files.remove(name);
                    Desk::settle();
                    QVERIFY2(othersStay(name), context.constData());
                    if (below(2) == 0) { // a program that saves by a new file
                        files.add(name);
                        Desk::settle();
                        // It is in its cell again when no other icon waited for one.
                        QVERIFY2(othersStay(restBefore.isEmpty() ? QByteArray() : name), context.constData());
                    }
                } else if (action == 2 && !namesBefore.isEmpty()) {
                    const QByteArray name = namesBefore[below(int(namesBefore.size()))];
                    const QByteArray newName = "renamed" + QByteArray::number(++number);
                    desk->places->rename(name, newName);
                    touched.insert(name);
                    files.remove(name);
                    files.add(newName);
                    Desk::settle();
                    QVERIFY2(othersStay(name), context.constData());
                    QCOMPARE(desk->at(newName), before.contains(name) ? before.at(name) : Spot());
                } else if (action == 3 && !before.empty()) {
                    QByteArrayList group;
                    for (int i = below(4); i >= 0; --i) {
                        group.append(std::next(before.begin(), below(int(before.size())))->first);
                    }
                    const DesktopMonitor target = all[below(int(all.size()))];
                    desk->move(group, target.name, below(90) / 10.0, below(60) / 10.0);
                    touched.insert(group.begin(), group.end());
                    const Picture now = desk->picture();
                    for (const auto& [name, spot] : before) {
                        QVERIFY2(group.contains(name) || now.at(name) == spot, context.constData());
                        if (now.at(name) != spot) {
                            moved.insert(name);
                        }
                    }
                } else if (action == 4) {
                    // The same monitors again give the same picture.
                    QList<DesktopMonitor> fewer = desk->places->monitors();
                    const QList<DesktopMonitor> monitors = fewer;
                    if (!fewer.isEmpty()) {
                        fewer.removeAt(below(int(fewer.size())));
                    }
                    desk->setMonitors(fewer);
                    desk->setMonitors(monitors);
                    QVERIFY2(desk->picture() == before, context.constData());
                    QCOMPARE(desk->places->rest(), restBefore);
                } else if (action == 5) {
                    QList<DesktopMonitor> some = all;
                    some[0] = resized(kLaptop, 2 + below(5), 2 + below(4));
                    if (below(2) == 0) {
                        some.removeAt(1 + below(2));
                    }
                    desk->setMonitors(some);
                } else if (action == 6) {
                    desk->places->setArrangeAutomatically(true);
                    Desk::settle();
                    desk->places->setArrangeAutomatically(false);
                    Desk::settle();
                    QVERIFY2(desk->picture() == before, context.constData());
                } else {
                    // The same input gives the same places at each start.
                    QVERIFY(desk->save());
                    desk.reset();
                    const auto start = [&](const QString& file) {
                        auto made = std::make_unique<Desk>(&files, all, file);
                        made->places->setAlignToGrid(align);
                        Desk::settle();
                        return made;
                    };
                    const QString copy = newPath();
                    QFile::copy(path, copy);
                    const Picture other = start(copy)->picture();
                    desk = start(path);
                    QVERIFY2(desk->picture() == other, context.constData());
                }

                // No two icons in one cell, and each one is in one place.
                const Picture now = desk->picture();
                std::set<std::tuple<QString, double, double>> cells;
                for (const auto& [name, spot] : now) {
                    const Cell cell = wholeCell({spot.column, spot.row});
                    QVERIFY2(cells.emplace(spot.monitor, cell.column, cell.row).second, context.constData());
                    QVERIFY(!align || cell == (Cell{spot.column, spot.row}));
                    const QList<DesktopMonitor> monitors = desk->places->monitors();
                    const auto monitor = std::ranges::find(monitors, spot.monitor, &DesktopMonitor::name);
                    QVERIFY(monitor != monitors.end());
                    QVERIFY(spot.column >= 0 && spot.column <= monitor->columns - 1);
                    QVERIFY(spot.row >= 0 && spot.row <= monitor->rows - 1);
                }
                QByteArrayList entries = desk->places->rest();
                int free = 0;
                for (const DesktopMonitor& monitor : desk->places->monitors()) {
                    free += monitor.columns * monitor.rows;
                }
                QVERIFY2(entries.isEmpty() || int(now.size()) == free, context.constData());
                for (const auto& [name, spot] : now) {
                    entries.append(name);
                }
                std::ranges::sort(entries);
                QCOMPARE(entries, files.names());
                QCOMPARE(desk->resets, 0);

                // Only the user changes a saved place. A move drops the place of a
                // file that is gone, when an icon got its cell, and no other one.
                QVERIFY(desk->save());
                const SavedPlaces savedNow = savedPlaces(path);
                for (const auto& [name, spot] : saved) {
                    const bool isGone = !files.names().contains(name) && !touched.contains(name);
                    if (isGone && std::ranges::any_of(moved, [&](const QByteArray& icon) {
                            const Spot now = savedNow.at(icon);
                            return now.monitor == spot.monitor
                                && wholeCell({now.column, now.row}) == wholeCell({spot.column, spot.row});
                        })) {
                        QVERIFY2(!savedNow.contains(name), context.constData());
                        touched.insert(name);
                    }
                }
                QVERIFY2(hasPlacesOf(savedNow, saved, touched), context.constData());
                saved = savedNow;
            }
        }
    }

    void monitorsComeAndGo_data()
    {
        QTest::addColumn<int>("identities");
        QTest::addColumn<bool>("isBlankAtTimes");
        QTest::addColumn<bool>("isSourceLate");
        QTest::addColumn<bool>("hasChanges");
        QTest::addColumn<bool>("isFull");
        const char* const identities[] = {"unique", "equal", "equal or empty"};
        for (int bits = 0; bits < 48; ++bits) {
            const bool isBlankAtTimes = bits & 1;
            const bool isSourceLate = bits & 2;
            const bool hasChanges = bits & 4;
            const bool isFull = bits & 8;
            QTest::addRow("%s identities%s%s%s%s", identities[bits / 16], isBlankAtTimes ? ", empty at times" : "",
                          isSourceLate ? ", files later" : "", hasChanges ? ", moves and new files" : "",
                          isFull ? ", full" : "")
                << bits / 16 << isBlankAtTimes << isSourceLate << hasChanges << isFull;
        }
    }

    /// Two to four monitors go, come and change their connectors, also over a
    /// restart. Then the first monitors are there again, with each icon that
    /// the user did not move in its first cell.
    void monitorsComeAndGo()
    {
        QFETCH(const int, identities);
        QFETCH(const bool, isBlankAtTimes);
        QFETCH(const bool, isSourceLate);
        QFETCH(const bool, hasChanges);
        QFETCH(const bool, isFull);
        const QStringList connectors{kLaptopName, kScreenName, QStringLiteral("DP-2"), QStringLiteral("DP-3")};
        const int columns = isFull ? 2 : 6;
        const int rows = isFull ? 2 : 5;
        for (int round = 0; round < 12; ++round) {
            QRandomGenerator random(quint32(round * 7919 + 13));
            const auto below = [&random](int limit) {
                return int(random.bounded(limit));
            };
            const int count = 2 + below(3);
            QStringList known;
            for (int i = 0; i < count; ++i) {
                const bool isEmpty = identities == 2 && below(3) == 0;
                known.append(isEmpty ? QString() : QStringLiteral("M%1").arg(identities == 0 ? i : below(2)));
            }
            QList<DesktopMonitor> first;
            for (int i = 0; i < count; ++i) {
                first.append({known[i], connectors[i], columns, rows, i == 0});
            }
            const auto someMonitors = [&] {
                QStringList free = connectors;
                QList<DesktopMonitor> monitors;
                for (const QString& identity : std::as_const(known)) {
                    if (below(3) != 0) {
                        const bool isBlank = isBlankAtTimes && below(3) == 0;
                        const QString connector = free.takeAt(below(int(free.size())));
                        monitors.append({isBlank ? QString() : identity, connector, columns, rows, false});
                    }
                }
                if (!monitors.isEmpty()) {
                    monitors[below(int(monitors.size()))].primary = true;
                }
                return monitors;
            };

            QByteArrayList names;
            for (int i = isFull ? count * columns * rows : 3 + below(6); i > 0; --i) {
                names.append("file" + QByteArray::number(i));
            }
            FilesModel files(names);
            const QString path = newPath();
            const auto start = [&](const QList<DesktopMonitor>& monitors) {
                if (!isSourceLate) {
                    return std::make_unique<Desk>(&files, monitors, path);
                }
                auto desk = std::make_unique<Desk>(nullptr, monitors, path);
                desk->places->setSource(&files);
                Desk::settle();
                return desk;
            };
            auto desk = start(first);
            for (const QByteArray& name : std::as_const(names)) {
                desk->move({name}, first[below(count)].name, below(isFull ? 2 : 3), below(2));
            }
            QVERIFY(desk->save());
            const Picture picture = desk->picture();
            const SavedPlaces saved = savedPlaces(path);
            std::set<QByteArray> moved;
            QByteArray trace = "round " + QByteArray::number(round) + ' ' + text(first) + text(picture);

            int added = 0;
            for (int step = below(5); step >= 0; --step) {
                const QList<DesktopMonitor> monitors = someMonitors();
                desk->places->setMonitors(monitors);
                for (const bool isSamePass : {true, false}) {
                    if (hasChanges && below(2) == 0) {
                        files.add("new" + QByteArray::number(++added));
                        trace += "a new file, ";
                    }
                    if (isSamePass) {
                        Desk::settle();
                    }
                }
                Desk::settle();
                const Picture now = desk->picture();
                trace += text(monitors) + text(now);
                if (hasChanges && !now.empty() && below(2) == 0) {
                    const QByteArray name = std::next(now.begin(), below(int(now.size())))->first;
                    const QString target = monitors[below(int(monitors.size()))].name;
                    if (desk->move({name}, target, below(columns), below(rows))) {
                        moved.insert(name);
                        trace += "a move of " + name + " to " + target.toUtf8() + '\n';
                    }
                }
                QVERIFY(desk->save());
                if (below(2) == 0) {
                    desk.reset();
                    desk = start(monitors);
                    trace += "a restart" + text(desk->picture());
                    QVERIFY(desk->save());
                }
                QVERIFY2(hasPlacesOf(savedPlaces(path), saved, moved), trace.constData());
            }

            const auto isBack = [&] {
                const Picture now = desk->picture();
                return std::ranges::all_of(picture, [&](const auto& icon) {
                    // A new icon, or one that the user moved, can have the cell.
                    return moved.contains(icon.first) || desk->at(icon.first) == icon.second
                        || std::ranges::any_of(now, [&](const auto& other) {
                               return other.second == icon.second
                                   && (moved.contains(other.first) || !picture.contains(other.first));
                           });
                });
            };
            desk->setMonitors(first);
            QVERIFY2(isBack(), QByteArray(trace + "at the end" + text(desk->picture())).constData());
            QVERIFY(desk->save());
            desk.reset();
            desk = start(first);
            QVERIFY2(isBack(), QByteArray(trace + "after the end" + text(desk->picture())).constData());
            QVERIFY(desk->save());
            QVERIFY2(hasPlacesOf(savedPlaces(path), saved, moved), trace.constData());
        }
    }
};

QTEST_GUILESS_MAIN(TestRandom)
#include "test_random.moc"
