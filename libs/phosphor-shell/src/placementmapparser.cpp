// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/PlacementMapParser.h>

#include <PhosphorProtocol/ServiceConstants.h>
#include <PhosphorLayoutApi/FixedGeometry.h>
#include <PhosphorLayoutApi/ModeId.h>
#include <PhosphorLayoutApi/ZoneJsonKeys.h>

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <utility>

namespace PhosphorShell::PlacementMapParser {

namespace {

// The keys of assignments.states().
namespace ScreenStateKey {
constexpr QLatin1String Screen("screen");
constexpr QLatin1String Mode("mode");
constexpr QLatin1String Desktop("desktop");
constexpr QLatin1String Activity("activity");
constexpr QLatin1String LayoutId("layoutId");
constexpr QLatin1String AlgorithmId("algorithmId");
constexpr QLatin1String ActiveAlgorithmId("activeAlgorithmId");
constexpr QLatin1String TemplateId("scrollingTemplateId");
constexpr QLatin1String LayoutsAvailable("layoutsAvailable");
} // namespace ScreenStateKey

// The keys of placement.setDropProxy(): the miniature's rect and one entry per zone cell, both in screen-local
// pixels. The definition of the protocol, which the host reads through too.
namespace DropProxyKey = PhosphorProtocol::Service::DropProxyKey;

// Zone::fromJson's ZoneGeometryMode: 0 relative, 1 fixed.
constexpr int GeometryModeFixed = 1;

// The keys of the member `model` of strip.get(): a straight serialization of the scroll
// engine's strip. The protocol's own definition, which the
// serializer of the placement host uses too.
namespace StripModelKey = PhosphorProtocol::Service::StripModelKey;

// The keys of placement.tiles().
namespace TileKey {
constexpr QLatin1String WindowId("windowId");
constexpr QLatin1String Geometry("geometry");
constexpr QLatin1String Monocle("monocle");
constexpr QLatin1String Floating("floating");
constexpr QLatin1String Focused("focused");
} // namespace TileKey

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

QList<Cell> parseSnappingLayout(const QJsonObject& layout, const QSize& workAreaSize, qreal deviceScale)
{
    using namespace PhosphorLayout::ZoneJsonKeys;
    QList<Cell> cells;
    // A layout can count its fixed zones in the output's DEVICE pixels, which
    // the host divides by the output's scale before laying them out. The
    // work area is logical, so the same division has to happen here, or the
    // zones are drawn and hit-tested the scale's factor too large.
    const bool devicePixels = layout[FixedGeometryInDevicePixels].toBool(false);
    const QJsonArray zones = layout[Zones].toArray();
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

namespace {
/// The size of a tile across the strip, which a minimized tile does not have.
/// 1 for a tile of a sender that gives no size, so that such tiles are equal.
qreal tileCross(const QJsonObject& tile)
{
    using namespace StripModelKey;
    return tile[Minimized].toBool(false) ? 0.0 : std::max(0.0, tile[CrossPx].toDouble(1.0));
}
} // namespace

StripParse parseStripModel(const QJsonObject& model)
{
    using namespace StripModelKey;
    StripParse parse;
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

namespace {
const QStringList& modeNames()
{
    static const QStringList names{QStringLiteral("snapping"), QStringLiteral("tiling"), QStringLiteral("scrolling")};
    return names;
}
} // namespace

QString canonicalModeId(const QString& name)
{
    const QString normalized = name.trimmed().toLower();
    if (normalized.isEmpty() || normalized == QLatin1String("off") || normalized == QLatin1String("none")) {
        return {};
    }
    if (normalized == QLatin1String("tiling") || normalized == PhosphorLayout::ModeId::Autotile) {
        return QString(PhosphorLayout::ModeId::Autotile);
    }
    if (normalized == PhosphorLayout::ModeId::Snapping) {
        return QString(PhosphorLayout::ModeId::Snapping);
    }
    if (normalized == PhosphorLayout::ModeId::Scrolling) {
        return QString(PhosphorLayout::ModeId::Scrolling);
    }
    return PhosphorLayout::ModeId::isValid(normalized) ? normalized : QString();
}

int legacyModeFromId(const QString& modeId)
{
    const QString canonical = canonicalModeId(modeId);
    if (canonical == PhosphorLayout::ModeId::Snapping) {
        return 0;
    }
    if (canonical == PhosphorLayout::ModeId::Autotile) {
        return 1;
    }
    if (canonical == PhosphorLayout::ModeId::Scrolling) {
        return 2;
    }
    return -1;
}

QString modeIdFromLegacy(int mode)
{
    switch (mode) {
    case 0:
        return QString(PhosphorLayout::ModeId::Snapping);
    case 1:
        return QString(PhosphorLayout::ModeId::Autotile);
    case 2:
        return QString(PhosphorLayout::ModeId::Scrolling);
    default:
        return {};
    }
}

int modeFromName(const QString& name)
{
    return legacyModeFromId(name);
}

QString nameOfMode(int mode)
{
    return modeNames().value(mode);
}

QList<TileRect> tileRectsFromJson(const QJsonArray& entries, const QString& screenId)
{
    using namespace TileKey;
    QList<TileRect> tiles;
    tiles.reserve(entries.size());
    for (const QJsonValue& value : entries) {
        const QJsonObject entry = value.toObject();
        TileRect tile;
        tile.windowId = entry[WindowId].toString();
        if (tile.windowId.isEmpty()) {
            continue;
        }
        tile.screenId = screenId;
        tile.rect = readRect(entry[Geometry].toObject()).toRect();
        tile.floating = entry[Floating].toBool(false);
        tile.monocle = entry[Monocle].toBool(false);
        tile.focused = entry[Focused].toBool(false);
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

ScreenState screenStateFor(const QJsonArray& states, const QString& screenId)
{
    using namespace ScreenStateKey;
    ScreenState out;
    if (screenId.isEmpty()) {
        return out;
    }
    for (const QJsonValue& value : states) {
        const QJsonObject state = value.toObject();
        if (state[Screen].toString() != screenId) {
            continue;
        }
        out.modeId = canonicalModeId(state[Mode].toString());
        out.mode = legacyModeFromId(out.modeId);
        out.virtualDesktop = std::max(0, state[Desktop].toInt(0));
        out.activity = state[Activity].toString();
        out.layoutId = state[LayoutId].toString();
        out.algorithmId = state[AlgorithmId].toString();
        out.activeAlgorithmId = state[ActiveAlgorithmId].toString();
        out.scrollingTemplateId = state[TemplateId].toString();
        out.layoutsAvailable = state[LayoutsAvailable].toBool(false);
        return out;
    }
    return out;
}

QJsonObject dropProxy(const QRect& rect, const QVariantList& cells)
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
    return root;
}

} // namespace PhosphorShell::PlacementMapParser
