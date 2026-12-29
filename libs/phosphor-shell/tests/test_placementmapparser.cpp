// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// PlacementMapParser: the bus-free half of the bar's placement map. Every
// case feeds the parser the JSON / struct shapes the host actually
// serializes and checks the cells the map would draw.

#include <PhosphorShell/PlacementMap.h>
#include <PhosphorShell/PlacementMapParser.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QSignalSpy>
#include <QTest>

#include <limits>

using namespace PhosphorShell;
using namespace PhosphorShell::PlacementMapParser;

class TestPlacementMapParser : public QObject
{
    Q_OBJECT

    static QJsonObject objectOf(const QString& json)
    {
        return QJsonDocument::fromJson(json.toUtf8()).object();
    }
    static QJsonArray arrayOf(const QString& json)
    {
        return QJsonDocument::fromJson(json.toUtf8()).array();
    }

private Q_SLOTS:
    void snappingLayoutParsesRelativeZones()
    {
        const QString json = QStringLiteral(R"({"zones":[
            {"id":"a","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"b","zoneNumber":2,"relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":0.5}},
            {"id":"c","zoneNumber":3,"relativeGeometry":{"x":0.5,"y":0.5,"width":0.5,"height":0.5}}
        ]})");
        const auto cells = parseSnappingLayout(objectOf(json), QSize(1920, 1052));
        QCOMPARE(cells.size(), 3);
        QCOMPARE(cells[0].id, QStringLiteral("a"));
        QCOMPARE(cells[0].zoneNumber, 1);
        QCOMPARE(cells[0].label, QStringLiteral("Left"));
        QCOMPARE(cells[0].rect, QRectF(0, 0, 0.5, 1));
        // Hue is the rail axis: the cell's horizontal center.
        QCOMPARE(cells[0].t, 0.25);
        QCOMPARE(cells[1].t, 0.75);
        QVERIFY(!cells[0].occupied);
    }

    void snappingLayoutScalesFixedZonesAndDropsUnscalable()
    {
        const QString json = QStringLiteral(R"({"zones":[
            {"id":"f","zoneNumber":1,"geometryMode":1,"fixedGeometry":{"x":0,"y":0,"width":960,"height":526},
             "relativeGeometry":{"x":0,"y":0,"width":0.1,"height":0.1}}
        ]})");
        const auto scaled = parseSnappingLayout(objectOf(json), QSize(1920, 1052));
        QCOMPARE(scaled.size(), 1);
        QCOMPARE(scaled[0].rect, QRectF(0, 0, 0.5, 0.5));
        // No work area, no scale: the fixed zone cannot be placed.
        QCOMPARE(parseSnappingLayout(objectOf(json), QSize()).size(), 0);
    }

    // A layout counting its fixed zones in device pixels (#1160) is divided by
    // the output's scale before the logical work area normalizes it: 1200 x
    // 1315 device pixels at 1.25 are 960 x 1052 logical, half the width and
    // the full height. Without the scale such a zone cannot be placed, and a
    // logical layout ignores the scale altogether.
    void snappingLayoutDividesDevicePixelZonesByTheScale()
    {
        const QString device = QStringLiteral(R"({"fixedGeometryInDevicePixels":true,"zones":[
            {"id":"d","zoneNumber":1,"geometryMode":1,"fixedGeometry":{"x":0,"y":0,"width":1200,"height":1315},
             "relativeGeometry":{"x":0,"y":0,"width":0.1,"height":0.1}}
        ]})");
        const auto scaled = parseSnappingLayout(objectOf(device), QSize(1920, 1052), 1.25);
        QCOMPARE(scaled.size(), 1);
        QCOMPARE(scaled[0].rect, QRectF(0, 0, 0.5, 1.0));
        QCOMPARE(parseSnappingLayout(objectOf(device), QSize(1920, 1052)).size(), 0);

        const QString logical = QStringLiteral(R"({"zones":[
            {"id":"l","zoneNumber":1,"geometryMode":1,"fixedGeometry":{"x":0,"y":0,"width":960,"height":526},
             "relativeGeometry":{"x":0,"y":0,"width":0.1,"height":0.1}}
        ]})");
        const auto plain = parseSnappingLayout(objectOf(logical), QSize(1920, 1052), 1.25);
        QCOMPARE(plain.size(), 1);
        QCOMPARE(plain[0].rect, QRectF(0, 0, 0.5, 0.5));
    }

    void snappingLayoutRejectsGarbage()
    {
        QCOMPARE(parseSnappingLayout(objectOf(QStringLiteral("not json")), QSize(10, 10)).size(), 0);
        QCOMPARE(
            parseSnappingLayout(objectOf(QStringLiteral(
                                    R"({"zones":[{"id":"","relativeGeometry":{"x":0,"y":0,"width":1,"height":1}}]})")),
                                QSize(10, 10))
                .size(),
            0);
        QCOMPARE(
            parseSnappingLayout(objectOf(QStringLiteral(
                                    R"({"zones":[{"id":"z","relativeGeometry":{"x":0,"y":0,"width":0,"height":1}}]})")),
                                QSize(10, 10))
                .size(),
            0);
    }

    void tileBatchNormalisesAgainstTheWorkAreaAndFiltersScreens()
    {
        const QRect work(0, 28, 1000, 500);
        QList<TileRect> tiles;
        tiles.append(TileRect{QStringLiteral("w1"), QStringLiteral("S"), QRect(0, 28, 500, 500), false, false});
        tiles.append(TileRect{QStringLiteral("w2"), QStringLiteral("S"), QRect(500, 28, 500, 250), false, false});
        tiles.append(TileRect{QStringLiteral("other"), QStringLiteral("T"), QRect(0, 0, 10, 10), false, false});
        tiles.append(TileRect{QStringLiteral("float"), QStringLiteral("S"), QRect(0, 0, 10, 10), true, false});
        const auto cells = parseTileBatch(tiles, QStringLiteral("S"), work);
        QCOMPARE(cells.size(), 2);
        QCOMPARE(cells[0].id, QStringLiteral("w1"));
        QCOMPARE(cells[0].rect, QRectF(0, 0, 0.5, 1));
        QVERIFY(cells[0].occupied);
        QCOMPARE(cells[1].rect, QRectF(0.5, 0, 0.5, 0.5));
        QCOMPARE(cells[1].t, 0.75);
    }

    void tileBatchCollapsesMonocleIntoOneStackedCell()
    {
        const QRect work(0, 0, 100, 100);
        QList<TileRect> tiles;
        tiles.append(TileRect{QStringLiteral("a"), QStringLiteral("S"), QRect(0, 0, 100, 100), false, true});
        tiles.append(TileRect{QStringLiteral("b"), QStringLiteral("S"), QRect(0, 0, 100, 100), false, true});
        tiles.append(TileRect{QStringLiteral("c"), QStringLiteral("S"), QRect(0, 0, 100, 100), false, true});
        const auto cells = parseTileBatch(tiles, QStringLiteral("S"), work);
        QCOMPARE(cells.size(), 1);
        QCOMPARE(cells[0].stack, 3);
    }

    void aLensWithNoRectIsEmpty()
    {
        QCOMPARE(lensToVariant(QRectF(0, 0, 1, 1)).value(QStringLiteral("w")).toDouble(), 1.0);
        QVERIFY(lensToVariant(QRectF()).isEmpty());
    }

    // Ten 100 px columns on a 1000 px strip, a 300 px viewport panned to
    // 300: columns 3, 4 and 5 are on screen, so 3 sit before the lens and 4
    // after it, and the lens covers 30 % of the strip starting at 30 %.
    static QString tenColumnStrip(int viewOffsetPx, int activeColumn)
    {
        QString columns;
        for (int i = 0; i < 10; ++i) {
            columns +=
                QStringLiteral(R"(%1{"index":%2,"stripPosPx":%3,"extentPx":100,"display":0,"activeTile":0,)"
                               R"("maximized":false,"tiles":[{"windowId":"w%2","crossPx":500,"minimized":false}]})")
                    .arg(i == 0 ? QString() : QStringLiteral(","))
                    .arg(i)
                    .arg(i * 100);
        }
        return QStringLiteral(R"({"axis":0,"viewOffsetPx":%1,"viewportPx":300,"stripExtentPx":1000,)"
                              R"("activeColumn":%2,"columns":[%3]})")
            .arg(viewOffsetPx)
            .arg(activeColumn)
            .arg(columns);
    }

    void navigationRetainsEveryColumnAndInactiveTab()
    {
        const auto strip = parseStripModel(objectOf(tenColumnStrip(300, 4)));
        QCOMPARE(strip.cells.size(), 3);
        QCOMPARE(strip.windows.size(), 10);
        QVERIFY(strip.windows[0].offscreen);
        QVERIFY(!strip.windows[4].offscreen);
        QVERIFY(strip.windows[4].focused);
        QVERIFY(strip.windows[9].offscreen);
        QCOMPARE(strip.windows[9].windowId, QStringLiteral("w9"));
        auto model = QJsonDocument::fromJson(tenColumnStrip(300, 4).toUtf8()).object();
        auto columns = model[QLatin1String("columns")].toArray();
        auto column = columns[4].toObject();
        auto tiles = column[QLatin1String("tiles")].toArray();
        tiles.append(
            QJsonObject{{QStringLiteral("windowId"), QStringLiteral("tab")}, {QStringLiteral("minimized"), true}});
        column[QLatin1String("tiles")] = tiles;
        column[QLatin1String("activeTile")] = 1;
        columns[4] = column;
        model[QLatin1String("columns")] = columns;
        const auto tabs = parseStripModel(objectOf(QString::fromUtf8(QJsonDocument(model).toJson())));
        QCOMPARE(tabs.windows.size(), 11);
        // The active tab is minimized, so the other one has the focus.
        QVERIFY(tabs.windows[4].focused);
        QVERIFY(!tabs.windows[5].focused);
        QVERIFY(tabs.windows[5].minimized);
        QCOMPARE(tabs.windows[5].columnIndex, 4);
    }

    void stripModelGivesLensOverflowAndStructureAxis()
    {
        const StripParse parse = parseStripModel(objectOf(tenColumnStrip(300, 4)));
        QCOMPARE(parse.viewOffsetPx, 300);
        QCOMPARE(parse.viewportPx, 300);
        QCOMPARE(parse.stripExtentPx, 1000);
        QCOMPARE(parse.overflowLeft, 3);
        QCOMPARE(parse.overflowRight, 4);
        QCOMPARE(parse.lens, QRectF(0.3, 0, 0.3, 1));
        QCOMPARE(parse.cells.size(), 3);
        // Cells are keyed by the column's first tile and placed relative to
        // the viewport: column 3 starts at the lens's left edge.
        QCOMPARE(parse.cells[0].id, QStringLiteral("w3"));
        QCOMPARE(parse.cells[0].columnIndex, 3);
        QCOMPARE(parse.cells[0].rect.x(), 0.0);
        QCOMPARE(parse.cells[0].rect.width(), 1.0 / 3.0);
        QCOMPARE(parse.cells[2].id, QStringLiteral("w5"));
        QCOMPARE(parse.cells[2].rect.x(), 2.0 / 3.0);
        // Hue is the STRIP position, not the visible cut: column 3 starts
        // 30 % along the strip.
        QCOMPARE(parse.cells[0].stripT, 0.3);
        QCOMPARE(parse.cells[0].t, 0.3);
        QCOMPARE(parse.cells[2].stripT, 0.5);
        // activeColumn marks the focused cell; every column is occupied.
        QVERIFY(!parse.cells[0].focused);
        QVERIFY(parse.cells[1].focused);
        QVERIFY(parse.cells[1].occupied);
        QCOMPARE(parse.cells[1].stack, 1);
    }

    void stripModelCutsStraddlersAndFitsWholeStrip()
    {
        // Panned to 250: column 2 (200..300) straddles the left edge and is
        // cut to the lens; column 5 (500..600) straddles the right edge.
        const StripParse straddle = parseStripModel(objectOf(tenColumnStrip(250, 0)));
        QCOMPARE(straddle.overflowLeft, 2);
        QCOMPARE(straddle.overflowRight, 4);
        QCOMPARE(straddle.cells.size(), 4);
        QCOMPARE(straddle.cells[0].id, QStringLiteral("w2"));
        QCOMPARE(straddle.cells[0].rect, QRectF(0, 0, 1.0 / 6.0, 1));
        QCOMPARE(straddle.cells[3].id, QStringLiteral("w5"));
        QCOMPARE(straddle.cells[3].rect.x(), 5.0 / 6.0);
        QCOMPARE(straddle.cells[3].rect.right(), 1.0);

        // A strip shorter than the viewport: the lens is the whole band and
        // nothing overflows.
        const QString fits = QStringLiteral(
            R"({"axis":0,"viewOffsetPx":0,"viewportPx":1000,"stripExtentPx":400,"activeColumn":0,"columns":[)"
            R"({"index":0,"stripPosPx":0,"extentPx":200,"display":1,"activeTile":1,"maximized":false,)"
            R"("tiles":[{"windowId":"a","crossPx":1,"minimized":false},{"windowId":"b","crossPx":1,"minimized":false},)"
            R"({"windowId":"m","crossPx":0,"minimized":true}]},)"
            R"({"index":1,"stripPosPx":200,"extentPx":200,"display":0,"activeTile":0,"maximized":false,)"
            R"("tiles":[{"windowId":"c","crossPx":1,"minimized":false}]},)"
            R"({"index":2,"stripPosPx":400,"extentPx":0,"display":0,"activeTile":0,"maximized":false,)"
            R"("tiles":[{"windowId":"gone","crossPx":0,"minimized":true}]}]})");
        const StripParse whole = parseStripModel(objectOf(fits));
        QCOMPARE(whole.lens, QRectF(0, 0, 1, 1));
        QCOMPARE(whole.overflowLeft, 0);
        QCOMPARE(whole.overflowRight, 0);
        // A fully minimized column takes no strip position and no cell.
        QCOMPARE(whole.cells.size(), 2);
        // Its window is still in the list of the windows.
        QCOMPARE(whole.windows.size(), 5);
        QCOMPARE(whole.windows[4].windowId, QStringLiteral("gone"));
        QVERIFY(whole.windows[4].minimized);
        QVERIFY(whole.windows[4].rect.isEmpty());
        QVERIFY(!whole.windows[4].offscreen);
        // A tabbed column is one cell keyed by its first tile, stacked by
        // its SHOWN tiles: the minimized tab is not drawn.
        QCOMPARE(whole.cells[0].id, QStringLiteral("a"));
        QCOMPARE(whole.cells[0].stack, 2);
        QCOMPARE(whole.cells[0].rect, QRectF(0, 0, 0.2, 1));
        QCOMPARE(whole.cells[1].stripT, 0.5);
    }

    // A minimized window has no place and no focus, also when it is the only one
    // of the strip or the active one.
    void minimizedStripWindowsStayInTheList()
    {
        const StripParse alone = parseStripModel(objectOf(
            QStringLiteral(R"({"axis":0,"viewOffsetPx":0,"viewportPx":1000,"stripExtentPx":0,"activeColumn":0,)"
                           R"("columns":[{"index":0,"stripPosPx":0,"extentPx":0,"display":0,"activeTile":0,)"
                           R"("tiles":[{"windowId":"m","crossPx":0,"minimized":true}]}]})")));
        QCOMPARE(alone.windows.size(), 1);
        QCOMPARE(alone.windows[0].windowId, QStringLiteral("m"));
        QVERIFY(alone.windows[0].minimized);
        QVERIFY(alone.windows[0].rect.isEmpty());
        QVERIFY(!alone.windows[0].offscreen);
        QVERIFY(!alone.windows[0].focused);
        QCOMPARE(alone.windows[0].stripT, 0.0);
        QVERIFY(alone.cells.isEmpty());
        QVERIFY(alone.lens.isNull());
        QCOMPARE(alone.overflowLeft, 0);
        QCOMPARE(alone.overflowRight, 0);

        // The active tile is minimized, and the other window of its column has
        // the focus.
        const StripParse pair = parseStripModel(objectOf(QStringLiteral(
            R"({"axis":0,"viewOffsetPx":0,"viewportPx":1000,"stripExtentPx":500,"activeColumn":0,)"
            R"("columns":[{"index":0,"stripPosPx":0,"extentPx":500,"display":0,"activeTile":0,)"
            R"("tiles":[{"windowId":"m","crossPx":0,"minimized":true},{"windowId":"a","crossPx":9,"minimized":false}]}]})")));
        QCOMPARE(pair.windows.size(), 2);
        QVERIFY(!pair.windows[0].focused);
        QVERIFY(pair.windows[1].focused);
    }

    // The windows of a column have their places on the screen, and a column of
    // tabs shows one window.
    void stripWindowsShareTheirColumn_data()
    {
        QTest::addColumn<int>("axis");
        QTest::newRow("horizontal") << 0;
        QTest::newRow("vertical") << 1;
    }
    void stripWindowsShareTheirColumn()
    {
        QFETCH(int, axis);
        const auto strip = [axis](const QString& display, int activeTile, const QString& tiles) {
            return parseStripModel(
                objectOf(QStringLiteral(R"({"axis":%1,"viewOffsetPx":0,"viewportPx":100,"stripExtentPx":100,)"
                                        R"("activeColumn":0,"columns":[{"index":0,"stripPosPx":50,)"
                                        R"("extentPx":50,"display":%2,"activeTile":%3,"tiles":[%4]}]})")
                             .arg(axis)
                             .arg(display)
                             .arg(activeTile)
                             .arg(tiles)));
        };
        const auto rect = [axis](qreal start, qreal share) {
            return axis == 1 ? QRectF(start, 0.5, share, 0.5) : QRectF(0.5, start, 0.5, share);
        };
        const QString stacked = QStringLiteral(
            R"({"windowId":"a","crossPx":100,"minimized":false},{"windowId":"m","crossPx":0,"minimized":true},)"
            R"({"windowId":"b","crossPx":300,"minimized":false})");
        const StripParse column = strip(QStringLiteral("0"), 0, stacked);
        QCOMPARE(column.windows.size(), 3);
        QCOMPARE(column.windows[0].rect, rect(0.0, 0.25));
        QVERIFY(column.windows[1].minimized);
        QCOMPARE(column.windows[1].rect, rect(0.0, 1.0));
        QCOMPARE(column.windows[2].rect, rect(0.25, 0.75));
        for (const Cell& window : column.windows) {
            QVERIFY(!window.hidden);
        }
        QCOMPARE(column.cells.size(), 1);
        QCOMPARE(column.cells[0].rect, rect(0.0, 1.0));

        const StripParse tabs = strip(QStringLiteral("1"), 2, stacked);
        QCOMPARE(tabs.windows[0].rect, rect(0.0, 1.0));
        QVERIFY(tabs.windows[0].hidden);
        QVERIFY(!tabs.windows[1].hidden);
        QVERIFY(!tabs.windows[2].hidden);
        QVERIFY(toVariantList(tabs.windows)[0].toMap().value(QStringLiteral("hidden")).toBool());
        // The active tab is minimized, so the first other one shows.
        const StripParse minimized = strip(QStringLiteral("1"), 1, stacked);
        QVERIFY(!minimized.windows[0].hidden);
        QVERIFY(minimized.windows[2].hidden);
        // An active tab that the column does not have.
        const StripParse outOfRange = strip(QStringLiteral("1"), 9, stacked);
        QVERIFY(!outOfRange.windows[0].hidden);
        QVERIFY(outOfRange.windows[2].hidden);
        // Only minimized windows, from a sender that gives the column an extent.
        const StripParse none = strip(QStringLiteral("0"), 0, QStringLiteral(R"({"windowId":"m","minimized":true})"));
        QCOMPARE(none.windows.size(), 1);
        QCOMPARE(none.windows[0].rect, rect(0.0, 1.0));

        // A sender that gives no sizes.
        const StripParse equal = strip(QStringLiteral("0"), 0, QStringLiteral(R"({"windowId":"a"},{"windowId":"b"})"));
        QCOMPARE(equal.windows[1].rect, rect(0.5, 0.5));
    }

    void stripModelVerticalAxisAndGarbage()
    {
        const QString vertical = QStringLiteral(
            R"({"axis":1,"viewOffsetPx":0,"viewportPx":100,"stripExtentPx":200,"activeColumn":0,"columns":[)"
            R"({"index":0,"stripPosPx":0,"extentPx":50,"display":0,"activeTile":0,"maximized":false,)"
            R"("tiles":[{"windowId":"v","crossPx":1,"minimized":false}]}]})");
        const StripParse parse = parseStripModel(objectOf(vertical));
        QCOMPARE(parse.cells.size(), 1);
        QCOMPARE(parse.cells[0].rect, QRectF(0, 0, 1, 0.5));
        QVERIFY(parse.vertical);
        QCOMPARE(parse.lens, QRectF(0, 0, 1, 0.5));
        const auto lens = lensToVariant(parse.lens, parse.vertical);
        QCOMPARE(lens.value(QStringLiteral("w")).toDouble(), 1.0);
        QCOMPARE(lens.value(QStringLiteral("h")).toDouble(), 0.5);
        QVERIFY(lens.value(QStringLiteral("vertical")).toBool());
        auto panned = QJsonDocument::fromJson(tenColumnStrip(300, 4).toUtf8()).object();
        panned[QStringLiteral("axis")] = 1;
        const auto scroll = parseStripModel(objectOf(QString::fromUtf8(QJsonDocument(panned).toJson())));
        QCOMPARE(scroll.lens, QRectF(0, 0.3, 1, 0.3));
        QCOMPARE(scroll.overflowLeft, 3);
        QCOMPARE(scroll.overflowRight, 4);
        // The host's answer for a screen that is not scrolling.
        QVERIFY(parseStripModel(objectOf(QStringLiteral("{}"))).cells.isEmpty());
        QVERIFY(parseStripModel(objectOf(QStringLiteral("{}"))).lens.isNull());
        QVERIFY(parseStripModel(objectOf(QStringLiteral("junk"))).cells.isEmpty());
        // No viewport: nothing to place against.
        QVERIFY(parseStripModel(objectOf(QStringLiteral(R"({"viewportPx":0,"stripExtentPx":10,"columns":[]})")))
                    .cells.isEmpty());
    }

    void theTilesOfAScreenParseLikeABatch()
    {
        const QJsonArray json = arrayOf(QStringLiteral(R"([
            {"windowId":"w1","geometry":{"x":0,"y":28,"width":500,"height":500},"monocle":false,"floating":false},
            {"windowId":"w2","geometry":{"x":500,"y":28,"width":500,"height":250},"monocle":true,"focused":true},
            {"windowId":"f","geometry":{"x":0,"y":0,"width":10,"height":10},"monocle":false,"floating":true},
            {"windowId":"","geometry":{"x":0,"y":0,"width":10,"height":10},"monocle":false,"floating":false}
        ])"));
        const auto tiles = tileRectsFromJson(json, QStringLiteral("S"));
        QCOMPARE(tiles.size(), 3);
        QCOMPARE(tiles[0].rect, QRect(0, 28, 500, 500));
        QCOMPARE(tiles[0].screenId, QStringLiteral("S"));
        QVERIFY(!tiles[0].focused);
        QVERIFY(tiles[1].focused);
        QVERIFY(tiles[1].monocle);
        QVERIFY(tiles[2].floating);
        const auto cells = parseTileBatch(tiles, QStringLiteral("S"), QRect(0, 28, 1000, 500));
        QCOMPARE(cells.size(), 2);
        QCOMPARE(cells[0].rect, QRectF(0, 0, 0.5, 1));
        QCOMPARE(cells[1].rect, QRectF(0.5, 0, 0.5, 0.5));
        QVERIFY(tileRectsFromJson({}, QStringLiteral("S")).isEmpty());
    }

    void occupancyMarksZonesAndFocus()
    {
        QList<Cell> cells;
        for (const char* id : {"a", "b", "c"}) {
            Cell c;
            c.id = QLatin1String(id);
            cells.append(c);
        }
        QHash<QString, QStringList> occupancy;
        occupancy.insert(QStringLiteral("w1"), {QStringLiteral("a")});
        // A multi-zone span fills every zone it lists.
        occupancy.insert(QStringLiteral("w2"), {QStringLiteral("b"), QStringLiteral("c")});
        applyOccupancy(cells, occupancy, QStringLiteral("w2"));
        QVERIFY(cells[0].occupied && !cells[0].focused);
        QVERIFY(cells[1].occupied && cells[1].focused);
        QVERIFY(cells[2].occupied && cells[2].focused);

        applyFocusByWindowId(cells, QStringLiteral("a"));
        QVERIFY(cells[0].focused && !cells[1].focused);
    }

    // The ordered overload: a zone's window id is its TOPMOST occupant
    // (the last listed), the focused window ranks above that since focus
    // raises, and any urgent occupant marks the zone.
    void occupantsPickTheTopmostWindowAndUrgency()
    {
        QList<Cell> cells;
        for (const char* id : {"a", "b", "c"}) {
            Cell c;
            c.id = QLatin1String(id);
            cells.append(c);
        }
        QList<Occupant> occupants;
        occupants.append(Occupant{QStringLiteral("old"), {QStringLiteral("a")}, true});
        occupants.append(Occupant{QStringLiteral("new"), {QStringLiteral("a")}, false});
        occupants.append(Occupant{QStringLiteral("f"), {QStringLiteral("b")}, false});
        occupants.append(Occupant{QStringLiteral("later"), {QStringLiteral("b")}, false});
        applyOccupancy(cells, occupants, QStringLiteral("f"));
        QVERIFY(cells[0].occupied);
        QCOMPARE(cells[0].windowId, QStringLiteral("new"));
        QVERIFY(cells[0].urgent);
        QVERIFY(!cells[0].focused);
        // Focus beats recency.
        QCOMPARE(cells[1].windowId, QStringLiteral("f"));
        QVERIFY(cells[1].focused);
        QVERIFY(!cells[1].urgent);
        QVERIFY(!cells[2].occupied);
        QVERIFY(cells[2].windowId.isEmpty());

        // Tiling and scrolling cells key on their window directly.
        QList<Cell> tiles;
        Cell t;
        t.id = QStringLiteral("w9");
        t.windowId = QStringLiteral("w9");
        tiles.append(t);
        applyUrgency(tiles, {QStringLiteral("w9")});
        QVERIFY(tiles[0].urgent);
        applyUrgency(tiles, {});
        QVERIFY(!tiles[0].urgent);
    }

    void metadataLabelsCellsByWindowId()
    {
        QList<Cell> cells;
        Cell a;
        a.id = QStringLiteral("z1");
        a.windowId = QStringLiteral("w1");
        Cell b;
        b.id = QStringLiteral("z2");
        b.windowId = QStringLiteral("w2");
        b.appId = QStringLiteral("stale");
        cells << a << b;
        QHash<QString, WindowMeta> meta;
        meta.insert(QStringLiteral("w1"),
                    WindowMeta{QStringLiteral("org.kde.konsole"), QStringLiteral("Shell"),
                               QStringLiteral("utilities-terminal")});
        applyMetadata(cells, meta);
        QCOMPARE(cells[0].appId, QStringLiteral("org.kde.konsole"));
        QCOMPARE(cells[0].title, QStringLiteral("Shell"));
        QCOMPARE(cells[0].iconName, QStringLiteral("utilities-terminal"));
        // A window the table does not know is unlabeled, not stale.
        QVERIFY(cells[1].appId.isEmpty());
        QVERIFY(cells[1].title.isEmpty());
        QVERIFY(cells[1].iconName.isEmpty());
        const QVariantMap m = toVariantList(cells)[0].toMap();
        for (const char* key : {"windowId", "appId", "title", "iconName", "urgent"}) {
            QVERIFY2(m.contains(QLatin1String(key)), key);
        }
        QCOMPARE(m.value(QStringLiteral("windowId")).toString(), QStringLiteral("w1"));
        QCOMPARE(m.value(QStringLiteral("iconName")).toString(), QStringLiteral("utilities-terminal"));
    }

    void placementMapExternalMetadataAndSnapshotsPropagateIconName()
    {
        PlacementMap map;
        map.setWindowMetadata(QStringLiteral("w1"), QStringLiteral("org.example.editor"), QStringLiteral("Notes"),
                              QStringLiteral("accessories-text-editor"));
        QVERIFY(map.windowMetadata().contains(QStringLiteral("w1")));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).appId, QStringLiteral("org.example.editor"));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).title, QStringLiteral("Notes"));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).iconName, QStringLiteral("accessories-text-editor"));

        map.setWindowIconName(QStringLiteral("w1"), QStringLiteral("document-edit"));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).appId, QStringLiteral("org.example.editor"));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).title, QStringLiteral("Notes"));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).iconName, QStringLiteral("document-edit"));

        QVariantList snapshot;
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w2")},
                                    {QStringLiteral("appId"), QStringLiteral("org.example.browser")},
                                    {QStringLiteral("title"), QStringLiteral("Docs")},
                                    {QStringLiteral("iconName"), QStringLiteral("web-browser")}});
        map.setWindowMetadataSnapshot(snapshot);
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("w1")));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w2")).iconName, QStringLiteral("web-browser"));

        map.removeWindowMetadata(QStringLiteral("w2"));
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("w2")));
    }

    void screenStateCarriesTheResolvedIds()
    {
        const QJsonArray json = arrayOf(QStringLiteral(
            R"([{"screen":"A","desktop":3,"activity":"act","mode":"tiling","layoutId":"","algorithmId":"bsp",)"
            R"("scrollingTemplateId":"{t}"},{"screen":"B","mode":"snapping","layoutId":"{l}"},)"
            R"({"screen":"D","mode":"off"},{"screen":"E","mode":"scrolling"},{"screen":"F","mode":"other"}])"));
        const ScreenState a = screenStateFor(json, QStringLiteral("A"));
        QCOMPARE(a.mode, 1);
        QCOMPARE(a.virtualDesktop, 3);
        QCOMPARE(a.activity, QStringLiteral("act"));
        QCOMPARE(a.algorithmId, QStringLiteral("bsp"));
        QCOMPARE(a.scrollingTemplateId, QStringLiteral("{t}"));
        const ScreenState b = screenStateFor(json, QStringLiteral("B"));
        QCOMPARE(b.mode, 0);
        QCOMPARE(b.layoutId, QStringLiteral("{l}"));
        QCOMPARE(b.virtualDesktop, 0);
        QCOMPARE(screenStateFor(json, QStringLiteral("C")).mode, -1);
        QCOMPARE(screenStateFor(json, QStringLiteral("D")).mode, -1);
        QCOMPARE(screenStateFor(json, QStringLiteral("E")).mode, 2);
        QCOMPARE(screenStateFor(json, QStringLiteral("F")).mode, -1);
        QCOMPARE(screenStateFor({}, QStringLiteral("A")).mode, -1);
        QCOMPARE(screenStateFor(json, QString()).mode, -1);
    }

    void screenStateUsesTheReportedLayoutCapability()
    {
        const QJsonArray json = arrayOf(QStringLiteral(R"([{"screen":"A","mode":"tiling","layoutsAvailable":true},)"
                                                       R"({"screen":"B","mode":"snapping","layoutsAvailable":false},)"
                                                       R"({"screen":"C","mode":"scrolling"}])"));
        QVERIFY(screenStateFor(json, QStringLiteral("A")).layoutsAvailable);
        QVERIFY(!screenStateFor(json, QStringLiteral("B")).layoutsAvailable);
        QVERIFY(!screenStateFor(json, QStringLiteral("C")).layoutsAvailable);
        QVERIFY(!screenStateFor(json, QStringLiteral("missing")).layoutsAvailable);
    }

    // The picture for placement.setDropProxy(): the miniature's rect and
    // one entry per cell, both in screen pixels; empty and unnamed cells
    // are dropped.
    void dropProxyCarriesRectAndCells()
    {
        QVariantList cells;
        cells.append(QVariantMap{{QStringLiteral("id"), QStringLiteral("z1")},
                                 {QStringLiteral("x"), 10},
                                 {QStringLiteral("y"), 4},
                                 {QStringLiteral("w"), 16},
                                 {QStringLiteral("h"), 18}});
        cells.append(QVariantMap{{QStringLiteral("id"), QString()},
                                 {QStringLiteral("x"), 0},
                                 {QStringLiteral("y"), 0},
                                 {QStringLiteral("w"), 5},
                                 {QStringLiteral("h"), 5}});
        cells.append(QVariantMap{{QStringLiteral("id"), QStringLiteral("empty")},
                                 {QStringLiteral("x"), 0},
                                 {QStringLiteral("y"), 0},
                                 {QStringLiteral("w"), 0},
                                 {QStringLiteral("h"), 5}});
        const QJsonObject root = dropProxy(QRect(10, 4, 32, 18), cells);
        QCOMPARE(root[QLatin1String("rect")].toArray(), (QJsonArray{10, 4, 32, 18}));
        const QJsonArray entries = root[QLatin1String("cells")].toArray();
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries[0].toObject()[QLatin1String("id")].toString(), QStringLiteral("z1"));
        QCOMPARE(entries[0].toObject()[QLatin1String("rect")].toArray(), (QJsonArray{10, 4, 16, 18}));
    }

    // Without a host every verb is inert and the menu stays empty.
    void menuAndVerbsAreInertWithoutAHost()
    {
        PlacementMap map;
        PlacementMapScreen* s = map.forScreen(QStringLiteral("DP-1"));
        QVERIFY(s->menuModel().isEmpty());
        QSignalSpy menuSpy(s, &PlacementMapScreen::menuModelChanged);
        s->refreshMenu();
        QTest::qWait(20);
        QVERIFY(s->menuModel().isEmpty());
        QCOMPARE(menuSpy.count(), 0);
        QVERIFY(!s->isUrgent());
        s->applyMenuChoice(QStringLiteral("layout"), QStringLiteral("{x}"));
        s->moveCell(QStringLiteral("a"), QStringLiteral("b"));
        s->toggleFloat(QStringLiteral("a"));
        s->moveToDesktop(QStringLiteral("a"), 0);
        s->registerDropProxy(QRect(0, 0, 32, 18), {});
        s->unregisterDropProxy();
        QVERIFY(s->cells().isEmpty());
    }

    void variantListCarriesTheDocumentedKeys()
    {
        Cell c;
        c.id = QStringLiteral("z");
        c.rect = QRectF(0.1, 0.2, 0.3, 0.4);
        c.t = 0.25;
        c.occupied = true;
        c.zoneIds = {QStringLiteral("z"), QStringLiteral("y")};
        const QVariantList list = toVariantList({c});
        QCOMPARE(list.size(), 1);
        const QVariantMap m = list[0].toMap();
        for (const char* key : {"id", "x", "y", "w", "h", "t", "occupied", "focused", "label", "zoneNumber", "stack",
                                "stripT", "columnIndex", "hidden", "offscreen", "minimized"}) {
            QVERIFY2(m.contains(QLatin1String(key)), key);
        }
        QCOMPARE(m.value(QStringLiteral("w")).toDouble(), 0.3);
        QCOMPARE(m.value(QStringLiteral("columnIndex")).toInt(), -1);
        QCOMPARE(m.value(QStringLiteral("zoneIds")).toStringList(), c.zoneIds);
    }

    // The screen-pixel helpers a surface uses to sit on a cell:
    // no host, so no work area, so no rect and no focused cell.
    void cellRectAndFocusedCellIdAreEmptyWithoutAHost()
    {
        PlacementMap map;
        PlacementMapScreen* s = map.forScreen(QStringLiteral("DP-1"));
        QVERIFY(s->cellRect(QStringLiteral("anything")).isNull());
        QVERIFY(s->focusedCellId().isEmpty());
        QVERIFY(s->workArea().isNull());
        QCOMPARE(s->stripExtentPx(), 0);
    }

    // The ownership trap: a Q_INVOKABLE returning a parentless QObject is
    // collected by the QML engine. forScreen() must hand back the same,
    // parented, C++-owned object every time.
    void forScreenVendsOneParentedScreenPerName()
    {
        PlacementMap map;
        PlacementMapScreen* a = map.forScreen(QStringLiteral("DP-1"));
        QVERIFY(a);
        QCOMPARE(a->parent(), &map);
        QCOMPARE(QQmlEngine::objectOwnership(a), QQmlEngine::CppOwnership);
        QCOMPARE(map.forScreen(QStringLiteral("DP-1")), a);
        QVERIFY(map.forScreen(QStringLiteral("DP-2")) != a);
        QCOMPARE(a->screenName(), QStringLiteral("DP-1"));
        // No placement host on the socket: the screen reads as none, with no cells.
        QCOMPARE(a->mode(), -1);
        QVERIFY(a->cells().isEmpty());
    }

    // A desktop that cannot be replayed draws its window count as equal
    // columns: occupied, keyed by window id, hued at their centers.
    void stackedColumnsSplitTheWorkAreaEvenly()
    {
        QVERIFY(stackedColumns({}).isEmpty());
        QVERIFY(stackedColumns({QString(), QString()}).isEmpty());
        const auto cells = stackedColumns({QStringLiteral("a"), QString(), QStringLiteral("b"), QStringLiteral("c")});
        QCOMPARE(cells.size(), 3);
        QCOMPARE(cells[0].id, QStringLiteral("a"));
        QCOMPARE(cells[0].windowId, QStringLiteral("a"));
        QVERIFY(cells[0].occupied);
        QCOMPARE(cells[0].rect, QRectF(0, 0, 1.0 / 3, 1));
        QCOMPARE(cells[2].rect, QRectF(2.0 / 3, 0, 1.0 / 3, 1));
        QCOMPARE(cells[1].t, 0.5);
        QCOMPARE(cells[2].zoneNumber, 0);
        QCOMPARE(cells[2].columnIndex, -1);
    }

    // forScreenDesktop: the same ownership rule as forScreen, one object
    // per (screen, desktop), and the live screen for the current desktop
    // (or a negative index). Without a compositor the workspace model is
    // empty, so no index is current and every non-negative one is pinned.
    void forScreenDesktopVendsOnePinnedScreenPerDesktop()
    {
        PlacementMap map;
        PlacementMapScreen* live = map.forScreen(QStringLiteral("DP-1"));
        QCOMPARE(live->pinnedDesktop(), -1);
        QVERIFY(!live->isPinned());
        QCOMPARE(map.forScreenDesktop(QStringLiteral("DP-1"), -1), live);
        QCOMPARE(map.forScreenDesktop(QStringLiteral("DP-1"), -7), live);

        PlacementMapScreen* second = map.forScreenDesktop(QStringLiteral("DP-1"), 1);
        QVERIFY(second);
        QVERIFY(second != live);
        QCOMPARE(second->parent(), &map);
        QCOMPARE(QQmlEngine::objectOwnership(second), QQmlEngine::CppOwnership);
        QCOMPARE(second->pinnedDesktop(), 1);
        QVERIFY(second->isPinned());
        QCOMPARE(second->screenName(), QStringLiteral("DP-1"));
        // Cached per (screen, desktop): the same object again, another for
        // another desktop, another for another screen.
        QCOMPARE(map.forScreenDesktop(QStringLiteral("DP-1"), 1), second);
        QVERIFY(map.forScreenDesktop(QStringLiteral("DP-1"), 2) != second);
        QVERIFY(map.forScreenDesktop(QStringLiteral("DP-2"), 1) != second);
        // The live one is untouched by the pinned ones.
        QCOMPARE(map.forScreen(QStringLiteral("DP-1")), live);
        // No host: a pinned screen reads as none, with no cells, and its
        // verbs are inert like the live screen's.
        QCOMPARE(second->mode(), -1);
        QVERIFY(second->cells().isEmpty());
        second->activate(QStringLiteral("x"));
        second->switchDesktop(1);
        QVERIFY(second->cellRect(QStringLiteral("x")).isNull());
    }

    void parseDesktopWindowsProjectsRealFramesAndHandlesMultiMonitorOrigins()
    {
        QHash<QString, WindowMeta> meta;
        meta.insert(QStringLiteral("w1"),
                    WindowMeta{QStringLiteral("org.example.term"), QStringLiteral("Term"), QString(),
                               QRectF(1920, 36, 1280, 1404)});
        meta.insert(QStringLiteral("w2"),
                    WindowMeta{QStringLiteral("org.example.code"), QStringLiteral("Code"), QString(),
                               QRectF(3200, 36, 1280, 702)});
        meta.insert(QStringLiteral("w3"),
                    WindowMeta{QStringLiteral("org.example.docs"), QStringLiteral("Docs"), QString(),
                               QRectF(3200, 738, 1280, 702)});
        const QRect workArea(1920, 36, 2560, 1404);
        const DesktopGeometryParse parse = parseDesktopWindows(
            {QStringLiteral("w1"), QString(), QStringLiteral("w2"), QStringLiteral("w3")}, meta, workArea);
        QVERIFY(parse.usedFrameGeometry);
        QCOMPARE(parse.cells.size(), 3);
        QCOMPARE(parse.windows.size(), 3);
        QCOMPARE(parse.overflowLeft, 0);
        QCOMPARE(parse.overflowRight, 0);
        QCOMPARE(parse.cells[0].id, QStringLiteral("w1"));
        QCOMPARE(parse.cells[0].rect, QRectF(0.0, 0.0, 0.5, 1.0));
        QCOMPARE(parse.cells[0].t, 0.25);
        QCOMPARE(parse.cells[1].rect, QRectF(0.5, 0.0, 0.5, 0.5));
        QCOMPARE(parse.cells[2].rect, QRectF(0.5, 0.5, 0.5, 0.5));

        // Negative origin monitor (placed left of primary).
        QHash<QString, WindowMeta> negMeta;
        negMeta.insert(QStringLiteral("left"),
                       WindowMeta{QString(), QString(), QString(), QRectF(-1920, -1044, 960, 1044)});
        negMeta.insert(QStringLiteral("straddle"),
                       WindowMeta{QString(), QString(), QString(), QRectF(-480, -1044, 960, 1044)});
        const DesktopGeometryParse negParse = parseDesktopWindows({QStringLiteral("left"), QStringLiteral("straddle")},
                                                                  negMeta, QRect(-1920, -1044, 1920, 1044));
        QVERIFY(negParse.usedFrameGeometry);
        QCOMPARE(negParse.cells.size(), 2);
        QCOMPARE(negParse.cells[0].rect, QRectF(0.0, 0.0, 0.5, 1.0));
        QCOMPARE(negParse.cells[1].rect, QRectF(0.75, 0.0, 0.25, 1.0));
    }

    void parseDesktopWindowsHandlesPartialInvalidOffscreenAndFallbacks()
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        const QRect workArea(0, 36, 1920, 1044);

        // Partial coverage: valid, offscreen left/right, missing, zero-sized, NaN/Inf.
        QHash<QString, WindowMeta> meta;
        meta.insert(QStringLiteral("vis"), WindowMeta{QString(), QString(), QString(), QRectF(0, 36, 960, 1044)});
        meta.insert(QStringLiteral("offL"), WindowMeta{QString(), QString(), QString(), QRectF(-960, 36, 960, 1044)});
        meta.insert(QStringLiteral("offR"), WindowMeta{QString(), QString(), QString(), QRectF(1920, 36, 960, 1044)});
        meta.insert(QStringLiteral("zero"), WindowMeta{QString(), QString(), QString(), QRectF(0, 36, 0, 500)});
        meta.insert(QStringLiteral("negW"), WindowMeta{QString(), QString(), QString(), QRectF(0, 36, -100, 500)});
        meta.insert(QStringLiteral("negH"), WindowMeta{QString(), QString(), QString(), QRectF(0, 36, 100, -500)});
        meta.insert(QStringLiteral("nan"), WindowMeta{QString(), QString(), QString(), QRectF(nan, 36, 500, 500)});
        meta.insert(QStringLiteral("inf"), WindowMeta{QString(), QString(), QString(), QRectF(0, 36, inf, 500)});
        meta.insert(QStringLiteral("overflow"),
                    WindowMeta{QString(), QString(), QString(), QRectF(1e308, 0, 1e308, 100)});
        meta.insert(QStringLiteral("ulp"),
                    WindowMeta{QString(), QString(), QString(), QRectF(1000.0, 100.0, 1e-20, 500.0)});
        meta.insert(QStringLiteral("offTop"), WindowMeta{QString(), QString(), QString(), QRectF(0, -500, 960, 400)});
        meta.insert(QStringLiteral("offBot"), WindowMeta{QString(), QString(), QString(), QRectF(0, 1200, 960, 400)});

        const QStringList ids = {QStringLiteral("vis"),  QStringLiteral("offL"),   QStringLiteral("offR"),
                                 QStringLiteral("zero"), QStringLiteral("negW"),   QStringLiteral("negH"),
                                 QStringLiteral("nan"),  QStringLiteral("inf"),    QStringLiteral("overflow"),
                                 QStringLiteral("ulp"),  QStringLiteral("missing")};
        const DesktopGeometryParse partial = parseDesktopWindows(ids, meta, workArea);
        QVERIFY(partial.usedFrameGeometry);
        QCOMPARE(partial.cells.size(), 1);
        QCOMPARE(partial.cells[0].id, QStringLiteral("vis"));
        QCOMPARE(partial.cells[0].rect, QRectF(0.0, 0.0, 0.5, 1.0));
        QCOMPARE(partial.windows.size(), 11);
        QVERIFY(!partial.windows[0].offscreen);
        QVERIFY(partial.windows[1].offscreen);
        QVERIFY(partial.windows[2].offscreen);
        // Invalid rects (zero, negative, NaN, Inf, overflow, ULP-absorbed) are not marked offscreen.
        for (int i = 3; i < partial.windows.size(); ++i) {
            QVERIFY(!partial.windows[i].offscreen);
        }
        QCOMPARE(partial.overflowLeft, 1);
        QCOMPARE(partial.overflowRight, 1);

        // Vertical-only offscreen windows are marked offscreen without horizontal overflow counts.
        const DesktopGeometryParse vertOff = parseDesktopWindows(
            {QStringLiteral("vis"), QStringLiteral("offTop"), QStringLiteral("offBot")}, meta, workArea);
        QVERIFY(vertOff.usedFrameGeometry);
        QCOMPARE(vertOff.cells.size(), 1);
        QCOMPARE(vertOff.windows.size(), 3);
        QVERIFY(!vertOff.windows[0].offscreen);
        QVERIFY(vertOff.windows[1].offscreen);
        QVERIFY(vertOff.windows[2].offscreen);
        QCOMPARE(vertOff.overflowLeft, 0);
        QCOMPARE(vertOff.overflowRight, 0);

        // Empty work area falls back to stackedColumns.
        const DesktopGeometryParse noArea =
            parseDesktopWindows({QStringLiteral("vis"), QStringLiteral("offR")}, meta, QRect());
        QVERIFY(!noArea.usedFrameGeometry);
        QCOMPARE(noArea.cells.size(), 2);
        QCOMPARE(noArea.cells[0].rect, QRectF(0.0, 0.0, 0.5, 1.0));
        QCOMPARE(noArea.cells[1].rect, QRectF(0.5, 0.0, 0.5, 1.0));

        // All windows valid but offscreen falls back to stackedColumns with clean flags.
        const DesktopGeometryParse allValidOffscreen =
            parseDesktopWindows({QStringLiteral("offL"), QStringLiteral("offR")}, meta, workArea);
        QVERIFY(!allValidOffscreen.usedFrameGeometry);
        QCOMPARE(allValidOffscreen.cells.size(), 2);
        QCOMPARE(allValidOffscreen.windows.size(), 2);
        QCOMPARE(allValidOffscreen.cells[0].rect, QRectF(0.0, 0.0, 0.5, 1.0));
        QCOMPARE(allValidOffscreen.cells[1].rect, QRectF(0.5, 0.0, 0.5, 1.0));
        QCOMPARE(allValidOffscreen.overflowLeft, 0);
        QCOMPARE(allValidOffscreen.overflowRight, 0);
        QVERIFY(!allValidOffscreen.windows[0].offscreen);
        QVERIFY(!allValidOffscreen.windows[1].offscreen);

        // Empty list produces empty result.
        const DesktopGeometryParse empty = parseDesktopWindows({}, meta, workArea);
        QVERIFY(!empty.usedFrameGeometry);
        QVERIFY(empty.cells.isEmpty());
        QVERIFY(empty.windows.isEmpty());
    }

    void placementMapExternalFrameGeometryMergesAndValidates()
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        PlacementMap map;
        map.setWindowMetadata(QStringLiteral("w1"), QStringLiteral("org.example.editor"), QStringLiteral("Notes"),
                              QStringLiteral("accessories-text-editor"));
        map.setWindowFrameGeometry(QStringLiteral("w1"), QRectF(10, 20, 800, 600));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).frameGeometry, QRectF(10, 20, 800, 600));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).title, QStringLiteral("Notes"));

        // Updating metadata, setting an icon, or clearing the icon preserves frameGeometry.
        map.setWindowMetadata(QStringLiteral("w1"), QStringLiteral("org.example.editor"), QStringLiteral("Updated"));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).frameGeometry, QRectF(10, 20, 800, 600));
        map.setWindowIconName(QStringLiteral("w1"), QStringLiteral("document-edit"));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).frameGeometry, QRectF(10, 20, 800, 600));
        map.setWindowIconName(QStringLiteral("w1"), QString());
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).frameGeometry, QRectF(10, 20, 800, 600));

        // Invalid or degenerate geometry clears only frameGeometry while keeping appId/title.
        for (const QRectF& bad :
             {QRectF(0, 0, 0, 100), QRectF(0, 0, -50, 100), QRectF(0, 0, 100, -50), QRectF(0, 0, inf, 100),
              QRectF(1e308, 0, 1e308, 100), QRectF(1000.0, 100.0, 1e-20, 500.0)}) {
            map.setWindowFrameGeometry(QStringLiteral("w1"), QRectF(10, 20, 800, 600));
            map.setWindowFrameGeometry(QStringLiteral("w1"), bad);
            QVERIFY(map.windowMetadata().value(QStringLiteral("w1")).frameGeometry.isNull());
            QCOMPARE(map.windowMetadata().value(QStringLiteral("w1")).title, QStringLiteral("Updated"));
        }

        // removeWindowMetadata clears frameGeometry along with other overrides.
        map.setWindowFrameGeometry(QStringLiteral("w1"), QRectF(10, 20, 800, 600));
        map.removeWindowMetadata(QStringLiteral("w1"));
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("w1")));

        // Snapshot supports QRectF, QRect, map, and flat frame keys. It rejects invalid, boolean, and non-finite
        // values.
        QVariantList snapshot;
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-rectf")},
                                    {QStringLiteral("frameGeometry"), QRectF(0, 36, 960, 1044)}});
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-rect")},
                                    {QStringLiteral("frameGeometry"), QRect(960, 36, 960, 1044)}});
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-map")},
                                    {QStringLiteral("frameGeometry"),
                                     QVariantMap{{QStringLiteral("x"), 100},
                                                 {QStringLiteral("y"), 200},
                                                 {QStringLiteral("width"), 300},
                                                 {QStringLiteral("height"), 400}}}});
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-flat")},
                                    {QStringLiteral("frameX"), 1920},
                                    {QStringLiteral("frameY"), 36},
                                    {QStringLiteral("frameWidth"), 1280},
                                    {QStringLiteral("frameHeight"), 1404}});
        // Null frameGeometry falls through to valid flat keys.
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-null-fallthrough")},
                                    {QStringLiteral("frameGeometry"), QVariant()},
                                    {QStringLiteral("frameX"), 10},
                                    {QStringLiteral("frameY"), 20},
                                    {QStringLiteral("frameWidth"), 300},
                                    {QStringLiteral("frameHeight"), 200}});
        // Explicit invalid non-null frameGeometry takes precedence and rejects even when flat keys exist.
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-explicit-invalid")},
                                    {QStringLiteral("frameGeometry"), QRectF(0, 0, 0, 100)},
                                    {QStringLiteral("frameX"), 10},
                                    {QStringLiteral("frameY"), 20},
                                    {QStringLiteral("frameWidth"), 300},
                                    {QStringLiteral("frameHeight"), 200}});
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-bad-bool")},
                                    {QStringLiteral("title"), QStringLiteral("KeepTitle")},
                                    {QStringLiteral("frameX"), 0},
                                    {QStringLiteral("frameY"), 0},
                                    {QStringLiteral("frameWidth"), true},
                                    {QStringLiteral("frameHeight"), 100}});
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-bad-nan")},
                                    {QStringLiteral("frameGeometry"), QRectF(nan, 0, 100, 100)}});
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-bad-ulp")},
                                    {QStringLiteral("frameGeometry"), QRectF(1000.0, 100.0, 1e-20, 500.0)}});
        snapshot.append(QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-bad-overflow")},
                                    {QStringLiteral("frameGeometry"), QRectF(1e308, 0, 1e308, 100)}});
        map.setWindowMetadataSnapshot(snapshot);
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w-rectf")).frameGeometry, QRectF(0, 36, 960, 1044));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w-rect")).frameGeometry, QRectF(960, 36, 960, 1044));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w-map")).frameGeometry, QRectF(100, 200, 300, 400));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w-flat")).frameGeometry, QRectF(1920, 36, 1280, 1404));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w-null-fallthrough")).frameGeometry,
                 QRectF(10, 20, 300, 200));
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("w-explicit-invalid")));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w-bad-bool")).title, QStringLiteral("KeepTitle"));
        QVERIFY(map.windowMetadata().value(QStringLiteral("w-bad-bool")).frameGeometry.isNull());
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("w-bad-nan")));
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("w-bad-ulp")));
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("w-bad-overflow")));

        // clearWindowFrameGeometries clears geometries while preserving title overrides.
        map.clearWindowFrameGeometries();
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("w-flat")));
        QCOMPARE(map.windowMetadata().value(QStringLiteral("w-bad-bool")).title, QStringLiteral("KeepTitle"));
    }

    void canonicalModeIdNormalizesBuiltInsAndCustomModes()
    {
        QCOMPARE(canonicalModeId(QStringLiteral("snapping")), QStringLiteral("snapping"));
        QCOMPARE(canonicalModeId(QStringLiteral(" SNAPPING ")), QStringLiteral("snapping"));
        QCOMPARE(canonicalModeId(QStringLiteral("tiling")), QStringLiteral("autotile"));
        QCOMPARE(canonicalModeId(QStringLiteral("autotile")), QStringLiteral("autotile"));
        QCOMPARE(canonicalModeId(QStringLiteral("scrolling")), QStringLiteral("scrolling"));
        QCOMPARE(canonicalModeId(QStringLiteral("monocle")), QStringLiteral("monocle"));
        QCOMPARE(canonicalModeId(QStringLiteral(" Paper-Stack ")), QStringLiteral("paper-stack"));
        QCOMPARE(canonicalModeId(QStringLiteral("off")), QString());
        QCOMPARE(canonicalModeId(QStringLiteral("none")), QString());
        QCOMPARE(canonicalModeId(QString()), QString());
        QCOMPARE(canonicalModeId(QStringLiteral("-bad")), QString());
        QCOMPARE(canonicalModeId(QStringLiteral("bad_id")), QString());

        QCOMPARE(legacyModeFromId(QStringLiteral("snapping")), 0);
        QCOMPARE(legacyModeFromId(QStringLiteral("autotile")), 1);
        QCOMPARE(legacyModeFromId(QStringLiteral("tiling")), 1);
        QCOMPARE(legacyModeFromId(QStringLiteral("scrolling")), 2);
        QCOMPARE(legacyModeFromId(QStringLiteral("monocle")), -1);
        QCOMPARE(legacyModeFromId(QString()), -1);

        QCOMPARE(modeIdFromLegacy(0), QStringLiteral("snapping"));
        QCOMPARE(modeIdFromLegacy(1), QStringLiteral("autotile"));
        QCOMPARE(modeIdFromLegacy(2), QStringLiteral("scrolling"));
        QCOMPARE(modeIdFromLegacy(-1), QString());
        QCOMPARE(modeIdFromLegacy(99), QString());

        QCOMPARE(modeFromName(QStringLiteral("autotile")), 1);
        QCOMPARE(modeFromName(QStringLiteral("tiling")), 1);
        QCOMPARE(modeFromName(QStringLiteral("monocle")), -1);

        const QJsonArray states = arrayOf(QStringLiteral(
            R"([{"screen":"A","mode":"autotile"},{"screen":"B","mode":"tiling"},{"screen":"C","mode":"monocle"},)"
            R"({"screen":"D","mode":"off"}])"));
        const ScreenState a = screenStateFor(states, QStringLiteral("A"));
        QCOMPARE(a.modeId, QStringLiteral("autotile"));
        QCOMPARE(a.mode, 1);
        const ScreenState b = screenStateFor(states, QStringLiteral("B"));
        QCOMPARE(b.modeId, QStringLiteral("autotile"));
        QCOMPARE(b.mode, 1);
        const ScreenState c = screenStateFor(states, QStringLiteral("C"));
        QCOMPARE(c.modeId, QStringLiteral("monocle"));
        QCOMPARE(c.mode, -1);
        const ScreenState d = screenStateFor(states, QStringLiteral("D"));
        QCOMPARE(d.modeId, QString());
        QCOMPARE(d.mode, -1);
    }
};

QTEST_MAIN(TestPlacementMapParser)
#include "test_placementmapparser.moc"
