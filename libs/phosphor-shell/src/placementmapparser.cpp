// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/PlacementMapParser.h>

#include <PhosphorProtocol/ServiceConstants.h>
#include <PhosphorLayoutApi/FixedGeometry.h>
#include <PhosphorLayoutApi/ZoneJsonKeys.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <utility>

namespace PhosphorShell::PlacementMapParser {

namespace {

// getScreenStates keys. The daemon writes these inline in
// LayoutAdaptor::getScreenStates (src/dbus/layoutadaptor/assignment.cpp)
// and the XML docstring is the contract; there is no shared header for
// them, so they are pinned here beside the only reader in this library.
constexpr QLatin1String ScreenStatesScreenId("screenId");
constexpr QLatin1String ScreenStatesMode("mode");
constexpr QLatin1String ScreenStatesDesktop("virtualDesktop");
constexpr QLatin1String ScreenStatesActivity("activity");
constexpr QLatin1String ScreenStatesLayoutId("layoutId");
constexpr QLatin1String ScreenStatesAlgorithmId("algorithmId");
constexpr QLatin1String ScreenStatesTemplateId("scrollingTemplateId");

// WindowDrag.registerDropProxy payload keys (the phase-3 daemon contract):
// the miniature's rect and one entry per zone cell, both in screen-local
// pixels. The protocol's own definition, which the daemon's parser reads
// through as well.
namespace DropProxyKey = PhosphorProtocol::Service::DropProxyKey;

// Zone::fromJson's ZoneGeometryMode: 0 relative, 1 fixed.
constexpr int GeometryModeFixed = 1;

// Scrolling.stripModelJson keys: a straight serialization of the scroll
// engine's strip. The protocol's own definition, which the daemon's
// serializer writes through as well.
namespace StripModelKey = PhosphorProtocol::Service::StripModelKey;

// Tiling.currentTilesJson keys: one entry per tile in screen pixels, the
// wire shape of a windowsTileRequested batch.
namespace CurrentTilesKey {
constexpr QLatin1String WindowId("windowId");
constexpr QLatin1String ScreenId("screenId");
constexpr QLatin1String X("x");
constexpr QLatin1String Y("y");
constexpr QLatin1String Width("width");
constexpr QLatin1String Height("height");
constexpr QLatin1String Monocle("monocle");
constexpr QLatin1String Floating("floating");
} // namespace CurrentTilesKey

QRectF readRect(const QJsonObject& obj)
{
    using namespace PhosphorLayout::ZoneJsonKeys;
    return QRectF(obj[X].toDouble(), obj[Y].toDouble(), obj[Width].toDouble(), obj[Height].toDouble());
}

QRectF clampUnit(const QRectF& r)
{
    return r.intersected(QRectF(0.0, 0.0, 1.0, 1.0));
}

bool usable(const QRectF& r)
{
    return r.isValid() && isValidFrameGeometry(r);
}

Cell makeCell(const QString& id, const QRectF& rect)
{
    Cell cell;
    cell.id = id;
    cell.rect = rect;
    cell.t = hueFor(rect);
    return cell;
}

} // namespace

bool isValidFrameGeometry(const QRectF& rect)
{
    return std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width())
        && std::isfinite(rect.height()) && std::isfinite(rect.right()) && std::isfinite(rect.bottom())
        && rect.width() > 0.0 && rect.height() > 0.0 && rect.right() > rect.left() && rect.bottom() > rect.top();
}

qreal hueFor(const QRectF& rect)
{
    return std::clamp(rect.center().x(), 0.0, 1.0);
}

QList<Cell> parseSnappingLayout(const QString& layoutJson, const QSize& workAreaSize, qreal deviceScale)
{
    using namespace PhosphorLayout::ZoneJsonKeys;
    QList<Cell> cells;
    const QJsonDocument doc = QJsonDocument::fromJson(layoutJson.toUtf8());
    if (!doc.isObject()) {
        return cells;
    }
    // A layout can count its fixed zones in the output's DEVICE pixels, which
    // the daemon divides by the output's scale before laying them out. The
    // work area is logical, so the same division has to happen here, or the
    // zones are drawn and hit-tested the scale's factor too large.
    const QJsonObject root = doc.object();
    const bool devicePixels = root[FixedGeometryInDevicePixels].toBool(false);
    const QJsonArray zones = root[Zones].toArray();
    cells.reserve(zones.size());
    for (const QJsonValue& value : zones) {
        const QJsonObject zone = value.toObject();
        const QString id = zone[Id].toString();
        if (id.isEmpty()) {
            continue;
        }
        QRectF rect;
        if (zone[GeometryMode].toInt(0) == GeometryModeFixed && zone.contains(FixedGeometry)) {
            // Fixed zones are in pixels from the work area's origin. Without
            // a work-area size there is nothing to normalize against, and a
            // device-pixel zone without the output's scale has no logical
            // size yet, so neither can be placed on the map until it is known.
            if (workAreaSize.isEmpty() || (devicePixels && !(deviceScale > 0.0))) {
                continue;
            }
            const qreal divisor = devicePixels ? deviceScale : 1.0;
            const QRectF logical =
                PhosphorLayout::fixedGeometryToLogical(readRect(zone[FixedGeometry].toObject()), divisor);
            rect = QRectF(logical.x() / workAreaSize.width(), logical.y() / workAreaSize.height(),
                          logical.width() / workAreaSize.width(), logical.height() / workAreaSize.height());
        } else {
            rect = readRect(zone[RelativeGeometry].toObject());
        }
        rect = clampUnit(rect);
        if (!usable(rect)) {
            continue;
        }
        Cell cell = makeCell(id, rect);
        cell.zoneNumber = zone[ZoneNumber].toInt(0);
        cell.label = zone[PhosphorLayout::ZoneJsonKeys::Name].toString();
        cells.append(cell);
    }
    return cells;
}

QList<Cell> parseTileBatch(const QList<TileRect>& tiles, const QString& screenId, const QRect& workArea)
{
    QList<Cell> cells;
    if (workArea.width() <= 0 || workArea.height() <= 0) {
        return cells;
    }
    const qreal w = workArea.width();
    const qreal h = workArea.height();
    int monocleIndex = -1;
    for (const TileRect& tile : tiles) {
        if (tile.floating || tile.windowId.isEmpty() || tile.screenId != screenId) {
            continue;
        }
        if (tile.monocle && monocleIndex >= 0) {
            // Every monocle entry shares the full rect: one cell, counted.
            cells[monocleIndex].stack += 1;
            continue;
        }
        const QRectF rel((tile.rect.x() - workArea.x()) / w, (tile.rect.y() - workArea.y()) / h, tile.rect.width() / w,
                         tile.rect.height() / h);
        const QRectF rect = clampUnit(rel);
        if (!usable(rect)) {
            continue;
        }
        Cell cell = makeCell(tile.windowId, rect);
        cell.windowId = tile.windowId;
        cell.occupied = true;
        cells.append(cell);
        if (tile.monocle) {
            monocleIndex = cells.size() - 1;
        }
    }
    return cells;
}

StripParse parseVisibleStrip(const QString& stripJson)
{
    using namespace PhosphorLayout::ZoneJsonKeys;
    StripParse parse;
    const QJsonDocument doc = QJsonDocument::fromJson(stripJson.toUtf8());
    if (!doc.isArray()) {
        return parse;
    }
    const QJsonArray tiles = doc.array();
    parse.cells.reserve(tiles.size());
    int index = -1;
    for (const QJsonValue& value : tiles) {
        ++index;
        const QJsonObject tile = value.toObject();
        const QRectF rect = clampUnit(readRect(tile));
        if (!usable(rect)) {
            continue;
        }
        // visibleStripJson carries no window id; the zone number is the only
        // stable handle the payload offers, so it keys the cell. It defaults
        // to 0 when absent, though, and two such tiles would both key
        // "strip:0" — cellById returns the first, so a click on the second
        // acts on the first, and the change gate sees a list that looks
        // legitimate. Fall back to the position in the payload, which is
        // unique by construction.
        const int zoneNumber = tile[ZoneNumber].toInt(0);
        const QString cellId =
            zoneNumber > 0 ? QStringLiteral("strip:%1").arg(zoneNumber) : QStringLiteral("strip:@%1").arg(index);
        Cell cell = makeCell(cellId, rect);
        cell.occupied = true;
        cell.stack = std::max(1, tile[PhosphorProtocol::Service::StripPreviewKey::TabCount].toInt(0));
        parse.cells.append(cell);
    }
    if (!parse.cells.isEmpty()) {
        // Older daemon without stripModelJson: no strip extent or view
        // offset, so the lens is the whole visible cut and the hue axis is
        // sampled inside it (the visible-cut fallback). Overflow counts
        // stay 0 for
        // the same reason.
        parse.lens = QRectF(0.0, 0.0, 1.0, 1.0);
    }
    return parse;
}

namespace {
/// The size of a tile across the strip, which a minimized tile does not have.
/// 1 for a tile of a sender that gives no size, so that such tiles are equal.
qreal tileCross(const QJsonObject& tile)
{
    using namespace StripModelKey;
    return tile[Minimized].toBool(false) ? 0.0 : std::max(0.0, tile[CrossPx].toDouble(1.0));
}
} // namespace

StripParse parseStripModel(const QString& modelJson)
{
    using namespace StripModelKey;
    StripParse parse;
    const QJsonDocument doc = QJsonDocument::fromJson(modelJson.toUtf8());
    if (!doc.isObject()) {
        return parse;
    }
    const QJsonObject model = doc.object();
    const int extent = model[StripExtentPx].toInt(0);
    const int viewport = model[ViewportPx].toInt(0);
    const int viewOffset = model[ViewOffsetPx].toInt(0);
    const int activeColumn = model[ActiveColumn].toInt(-1);
    const bool vertical = model[Axis].toInt(0) == 1;
    parse.vertical = vertical;
    if (viewport <= 0) {
        return parse;
    }
    parse.viewOffsetPx = viewOffset;
    parse.viewportPx = viewport;
    parse.stripExtentPx = extent;

    const QJsonArray columns = model[Columns].toArray();
    parse.cells.reserve(columns.size());
    for (const QJsonValue& value : columns) {
        const QJsonObject column = value.toObject();
        const QJsonArray tiles = column[Tiles].toArray();
        if (tiles.isEmpty()) {
            continue;
        }
        const QString id = tiles.first().toObject()[WindowId].toString();
        if (id.isEmpty()) {
            continue;
        }
        const int pos = column[StripPosPx].toInt(0);
        // A column with only minimized windows has no extent, and no cell.
        const int len = std::max(0, column[ExtentPx].toInt(0));
        // Strip axis relative to the viewport window: 0..1 is what is on
        // screen, so a column entirely before or after it is off-lens.
        const qreal start = qreal(pos - viewOffset) / viewport;
        const qreal length = qreal(len) / viewport;
        const int columnIndex = column[Index].toInt(-1);
        const int activeTile = column[QLatin1String("activeTile")].toInt(0);
        const qreal stripT = extent > 0 ? std::clamp(qreal(pos) / extent, 0.0, 1.0) : 0.0;
        const bool offscreen = len > 0 && (start + length <= 0.0 || start >= 1.0);
        const QRectF rawRect = vertical ? QRectF(0.0, start, 1.0, length) : QRectF(start, 0.0, length, 1.0);
        const bool tabbed = column[StripModelKey::Display].toInt(0) == 1;
        qreal crossTotal = 0.0;
        for (const QJsonValue& tile : tiles) {
            crossTotal += tileCross(tile.toObject());
        }
        // The active window, which is the tab on the screen. A minimized window
        // is on no screen and has no focus, and the first other one is active
        // then.
        const auto isShown = [&tiles](int index) {
            return index >= 0 && index < tiles.size() && !tiles.at(index).toObject()[Minimized].toBool(false);
        };
        int shownTab = activeTile;
        if (!isShown(shownTab)) {
            shownTab = 0;
            while (shownTab < tiles.size() && !isShown(shownTab)) {
                ++shownTab;
            }
        }
        qreal crossStart = 0.0;
        int shown = 0;
        // Keep a separate, complete navigation model. The miniature still
        // depicts only the viewport, independent of how long the strip grows.
        for (int tileIndex = 0; tileIndex < tiles.size(); ++tileIndex) {
            const QJsonObject tile = tiles[tileIndex].toObject();
            const bool minimized = tile[Minimized].toBool(false);
            if (!minimized) {
                ++shown;
            }
            const QString windowId = tile[WindowId].toString();
            if (windowId.isEmpty() || (len == 0 && !minimized)) {
                continue;
            }
            Cell window = makeCell(windowId, rawRect);
            if (!tabbed && !minimized && crossTotal > 0.0) {
                const qreal share = tileCross(tile) / crossTotal;
                window.rect =
                    vertical ? QRectF(crossStart, start, share, length) : QRectF(start, crossStart, length, share);
                crossStart += share;
            }
            window.hidden = tabbed && !minimized && tileIndex != shownTab;
            window.windowId = windowId;
            window.columnIndex = columnIndex;
            window.stripT = stripT;
            window.t = stripT;
            window.stack = tiles.size();
            window.occupied = true;
            window.focused = columnIndex == activeColumn && tileIndex == shownTab;
            window.offscreen = offscreen;
            window.minimized = minimized;
            parse.windows.append(std::move(window));
        }
        if (len == 0) {
            continue;
        }
        if (start + length <= 0.0) {
            ++parse.overflowLeft;
            continue;
        }
        if (start >= 1.0) {
            ++parse.overflowRight;
            continue;
        }
        const QRectF rect = clampUnit(rawRect);
        if (!usable(rect)) {
            continue;
        }
        Cell cell = makeCell(id, rect);
        cell.windowId = id;
        cell.stripT = stripT;
        cell.t = stripT;
        cell.columnIndex = columnIndex;
        cell.occupied = true;
        cell.focused = activeColumn >= 0 && cell.columnIndex == activeColumn;
        cell.stack = std::max(1, shown);
        parse.cells.append(std::move(cell));
    }
    // The lens is the viewport's window onto the strip's structure axis. A strip
    // with only minimized windows has no extent, and no lens.
    if (extent <= 0) {
        return parse;
    }
    if (extent <= viewport) {
        parse.lens = QRectF(0.0, 0.0, 1.0, 1.0);
    } else {
        const qreal x = std::clamp(qreal(viewOffset) / extent, 0.0, 1.0);
        const qreal w = std::clamp(qreal(viewport) / extent, 0.0, 1.0 - x);
        parse.lens = vertical ? QRectF(0.0, x, 1.0, w) : QRectF(x, 0.0, w, 1.0);
    }
    return parse;
}

QList<TileRect> tileRectsFromJson(const QString& tilesJson)
{
    using namespace CurrentTilesKey;
    QList<TileRect> tiles;
    const QJsonDocument doc = QJsonDocument::fromJson(tilesJson.toUtf8());
    if (!doc.isArray()) {
        return tiles;
    }
    const QJsonArray entries = doc.array();
    tiles.reserve(entries.size());
    for (const QJsonValue& value : entries) {
        const QJsonObject entry = value.toObject();
        TileRect tile;
        tile.windowId = entry[WindowId].toString();
        if (tile.windowId.isEmpty()) {
            continue;
        }
        tile.screenId = entry[ScreenId].toString();
        tile.rect = QRect(entry[X].toInt(0), entry[Y].toInt(0), entry[Width].toInt(0), entry[Height].toInt(0));
        tile.floating = entry[Floating].toBool(false);
        tile.monocle = entry[Monocle].toBool(false);
        tiles.append(tile);
    }
    return tiles;
}

QList<Cell> stackedColumns(const QStringList& windowIds)
{
    QStringList ids;
    for (const QString& id : windowIds) {
        if (!id.isEmpty()) {
            ids.append(id);
        }
    }
    QList<Cell> cells;
    cells.reserve(ids.size());
    const qreal w = ids.isEmpty() ? 0.0 : 1.0 / ids.size();
    for (int i = 0; i < ids.size(); ++i) {
        Cell c;
        c.id = ids[i];
        c.windowId = ids[i];
        c.rect = QRectF(i * w, 0.0, w, 1.0);
        c.t = hueFor(c.rect);
        c.occupied = true;
        cells.append(c);
    }
    return cells;
}

DesktopGeometryParse parseDesktopWindows(const QStringList& windowIds, const QHash<QString, WindowMeta>& meta,
                                         const QRect& workArea)
{
    QStringList ids;
    ids.reserve(windowIds.size());
    for (const QString& id : windowIds) {
        if (!id.isEmpty()) {
            ids.append(id);
        }
    }
    if (ids.isEmpty()) {
        return {};
    }
    if (workArea.width() <= 0 || workArea.height() <= 0) {
        DesktopGeometryParse fallback;
        fallback.cells = stackedColumns(ids);
        fallback.windows = fallback.cells;
        return fallback;
    }

    DesktopGeometryParse parse;
    parse.cells.reserve(ids.size());
    parse.windows.reserve(ids.size());
    const qreal w = workArea.width();
    const qreal h = workArea.height();
    for (const QString& id : std::as_const(ids)) {
        const auto it = meta.constFind(id);
        if (it != meta.cend() && isValidFrameGeometry(it->frameGeometry)) {
            const QRectF& frame = it->frameGeometry;
            const QRectF rel((frame.x() - workArea.x()) / w, (frame.y() - workArea.y()) / h, frame.width() / w,
                             frame.height() / h);
            if (isValidFrameGeometry(rel)) {
                const QRectF clamped = clampUnit(rel);
                if (usable(clamped)) {
                    Cell cell = makeCell(id, clamped);
                    cell.windowId = id;
                    cell.occupied = true;
                    parse.cells.append(cell);
                    parse.windows.append(std::move(cell));
                    continue;
                }
                Cell nav = makeCell(id, rel);
                nav.windowId = id;
                nav.occupied = true;
                nav.offscreen = true;
                parse.windows.append(std::move(nav));
                if (rel.right() <= 0.0) {
                    ++parse.overflowLeft;
                } else if (rel.left() >= 1.0) {
                    ++parse.overflowRight;
                }
                continue;
            }
        }
        Cell nav;
        nav.id = id;
        nav.windowId = id;
        nav.occupied = true;
        parse.windows.append(std::move(nav));
    }
    if (parse.cells.isEmpty()) {
        DesktopGeometryParse fallback;
        fallback.cells = stackedColumns(ids);
        fallback.windows = fallback.cells;
        return fallback;
    }
    parse.usedFrameGeometry = true;
    return parse;
}

QList<Cell> parseCurrentTiles(const QString& tilesJson, const QString& screenId, const QRect& workArea)
{
    return parseTileBatch(tileRectsFromJson(tilesJson), screenId, workArea);
}

void applyOccupancy(QList<Cell>& cells, const QHash<QString, QStringList>& occupancy, const QString& focusedWindowId)
{
    if (cells.isEmpty()) {
        return;
    }
    QSet<QString> occupied;
    QSet<QString> focused;
    occupied.reserve(occupancy.size());
    for (auto it = occupancy.cbegin(); it != occupancy.cend(); ++it) {
        for (const QString& zoneId : it.value()) {
            if (zoneId.isEmpty()) {
                continue;
            }
            occupied.insert(zoneId);
            if (!focusedWindowId.isEmpty() && it.key() == focusedWindowId) {
                focused.insert(zoneId);
            }
        }
    }
    for (Cell& cell : cells) {
        cell.occupied = occupied.contains(cell.id);
        cell.focused = focused.contains(cell.id);
    }
}

void applyOccupancy(QList<Cell>& cells, const QList<Occupant>& occupants, const QString& focusedWindowId)
{
    if (cells.isEmpty()) {
        return;
    }
    // Topmost occupant per zone: the last one listed, unless the focused
    // window is among them (focus raises).
    QHash<QString, QString> topmost;
    QSet<QString> focused;
    QSet<QString> urgent;
    topmost.reserve(occupants.size());
    for (const Occupant& o : occupants) {
        if (o.windowId.isEmpty()) {
            continue;
        }
        for (const QString& zoneId : o.zoneIds) {
            if (zoneId.isEmpty()) {
                continue;
            }
            const bool isFocused = !focusedWindowId.isEmpty() && o.windowId == focusedWindowId;
            if (isFocused || !focused.contains(zoneId)) {
                topmost.insert(zoneId, o.windowId);
            }
            if (isFocused) {
                focused.insert(zoneId);
            }
            if (o.urgent) {
                urgent.insert(zoneId);
            }
        }
    }
    for (Cell& cell : cells) {
        cell.windowId = topmost.value(cell.id);
        cell.occupied = !cell.windowId.isEmpty();
        cell.focused = focused.contains(cell.id);
        cell.urgent = urgent.contains(cell.id);
    }
}

void applyMetadata(QList<Cell>& cells, const QHash<QString, WindowMeta>& meta)
{
    for (Cell& cell : cells) {
        const auto it = meta.constFind(cell.windowId);
        if (cell.windowId.isEmpty() || it == meta.cend()) {
            cell.appId.clear();
            cell.title.clear();
            cell.iconName.clear();
            continue;
        }
        cell.appId = it->appId;
        cell.title = it->title;
        cell.iconName = it->iconName;
    }
}

void applyUrgency(QList<Cell>& cells, const QSet<QString>& urgent)
{
    for (Cell& cell : cells) {
        cell.urgent = !cell.windowId.isEmpty() && urgent.contains(cell.windowId);
    }
}

void applyFocusByWindowId(QList<Cell>& cells, const QString& windowId)
{
    for (Cell& cell : cells) {
        cell.focused = !windowId.isEmpty() && cell.id == windowId;
    }
}

QVariantList toVariantList(const QList<Cell>& cells)
{
    static const QString kId = QStringLiteral("id");
    static const QString kX = QStringLiteral("x");
    static const QString kY = QStringLiteral("y");
    static const QString kW = QStringLiteral("w");
    static const QString kH = QStringLiteral("h");
    static const QString kT = QStringLiteral("t");
    static const QString kOccupied = QStringLiteral("occupied");
    static const QString kFocused = QStringLiteral("focused");
    static const QString kLabel = QStringLiteral("label");
    static const QString kZoneNumber = QStringLiteral("zoneNumber");
    static const QString kZoneIds = QStringLiteral("zoneIds");
    static const QString kStack = QStringLiteral("stack");
    static const QString kStripT = QStringLiteral("stripT");
    static const QString kColumnIndex = QStringLiteral("columnIndex");
    static const QString kWindowId = QStringLiteral("windowId");
    static const QString kAppId = QStringLiteral("appId");
    static const QString kTitle = QStringLiteral("title");
    static const QString kIconName = QStringLiteral("iconName");
    static const QString kUrgent = QStringLiteral("urgent");
    static const QString kOffscreen = QStringLiteral("offscreen");
    static const QString kMinimized = QStringLiteral("minimized");
    static const QString kHidden = QStringLiteral("hidden");

    QVariantList list;
    list.reserve(cells.size());
    for (const Cell& cell : cells) {
        QVariantMap map;
        map.insert(kId, cell.id);
        map.insert(kX, cell.rect.x());
        map.insert(kY, cell.rect.y());
        map.insert(kW, cell.rect.width());
        map.insert(kH, cell.rect.height());
        map.insert(kT, cell.t);
        map.insert(kOccupied, cell.occupied);
        map.insert(kFocused, cell.focused);
        map.insert(kLabel, cell.label);
        map.insert(kZoneNumber, cell.zoneNumber);
        map.insert(kZoneIds, cell.zoneIds);
        map.insert(kStack, cell.stack);
        map.insert(kStripT, cell.stripT);
        map.insert(kColumnIndex, cell.columnIndex);
        map.insert(kWindowId, cell.windowId);
        map.insert(kAppId, cell.appId);
        map.insert(kTitle, cell.title);
        map.insert(kIconName, cell.iconName);
        map.insert(kUrgent, cell.urgent);
        map.insert(kOffscreen, cell.offscreen);
        map.insert(kMinimized, cell.minimized);
        map.insert(kHidden, cell.hidden);
        list.append(std::move(map));
    }
    return list;
}

QVariantMap lensToVariant(const QRectF& lens, bool vertical)
{
    static const QString kX = QStringLiteral("x");
    static const QString kW = QStringLiteral("w");
    static const QString kY = QStringLiteral("y");
    static const QString kH = QStringLiteral("h");
    static const QString kVertical = QStringLiteral("vertical");

    QVariantMap map;
    if (lens.isNull() || lens.width() <= 0.0) {
        return map;
    }
    map.insert(kX, lens.x());
    map.insert(kW, lens.width());
    map.insert(kY, lens.y());
    map.insert(kH, lens.height());
    map.insert(kVertical, vertical);
    return map;
}

int modeForScreen(const QString& statesJson, const QString& screenId)
{
    return screenStateFor(statesJson, screenId).mode;
}

ScreenState screenStateFor(const QString& statesJson, const QString& screenId)
{
    ScreenState out;
    const QJsonDocument doc = QJsonDocument::fromJson(statesJson.toUtf8());
    if (!doc.isArray() || screenId.isEmpty()) {
        return out;
    }
    const QJsonArray states = doc.array();
    for (const QJsonValue& value : states) {
        const QJsonObject state = value.toObject();
        if (state[ScreenStatesScreenId].toString() != screenId) {
            continue;
        }
        const int mode = state[ScreenStatesMode].toInt(-1);
        out.mode = (mode >= 0 && mode <= 2) ? mode : -1;
        out.virtualDesktop = std::max(0, state[ScreenStatesDesktop].toInt(0));
        out.activity = state[ScreenStatesActivity].toString();
        out.layoutId = state[ScreenStatesLayoutId].toString();
        out.algorithmId = state[ScreenStatesAlgorithmId].toString();
        out.scrollingTemplateId = state[ScreenStatesTemplateId].toString();
        out.layoutsAvailable = state[QLatin1String("layoutsAvailable")].toBool(false);
        return out;
    }
    return out;
}

QString dropProxyJson(const QRect& rect, const QVariantList& cells)
{
    const auto rectArray = [](const QRect& r) {
        return QJsonArray{r.x(), r.y(), r.width(), r.height()};
    };
    QJsonArray entries;
    for (const QVariant& value : cells) {
        const QVariantMap cell = value.toMap();
        const QString id = cell.value(DropProxyKey::Id).toString();
        const QRect r(cell.value(QStringLiteral("x")).toInt(), cell.value(QStringLiteral("y")).toInt(),
                      cell.value(QStringLiteral("w")).toInt(), cell.value(QStringLiteral("h")).toInt());
        if (id.isEmpty() || r.isEmpty()) {
            continue;
        }
        QJsonObject entry;
        entry[DropProxyKey::Id] = id;
        entry[DropProxyKey::Rect] = rectArray(r);
        entries.append(entry);
    }
    QJsonObject root;
    root[DropProxyKey::Rect] = rectArray(rect);
    root[DropProxyKey::Cells] = entries;
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

} // namespace PhosphorShell::PlacementMapParser
