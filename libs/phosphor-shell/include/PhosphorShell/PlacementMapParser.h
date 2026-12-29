// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShell/phosphorshell_export.h>

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace PhosphorShell::PlacementMapParser {

/**
 * @brief One cell of the placement map, in work-area fractions.
 *
 * `rect` is 0..1 of the work area on both axes. `t` is the hue axis:
 * the cell's horizontal center in work-area space for snapping
 * and tiling. For scrolling, it is `stripT`.
 */
struct PHOSPHORSHELL_EXPORT Cell
{
    QString id;
    QRectF rect;
    qreal t = 0.0;
    bool occupied = false;
    bool focused = false;
    QString label;
    /// Snapping only: the zone's 1-based number. 0 for tiling and scrolling
    /// cells.
    int zoneNumber = 0;
    /// A window of the snapping mode only: the ids of all the zones that it
    /// fills, in the order of the host. `rect` and `zoneNumber` are those of
    /// the zone that comes first in the layout. Empty for a zone.
    QStringList zoneIds;
    /// Tiling monocle and scrolling columns: how many windows share this
    /// rect (a tabbed or stacked column's tile count). 1 otherwise.
    int stack = 1;
    /// Scrolling only: the column's start as a fraction of the whole strip
    /// (`stripPosPx / stripExtentPx`), the structure axis: the first column
    /// is cyan and the last rose, whatever is visible. It
    /// is the hue for a strip cell. 0 for snapping and tiling cells.
    qreal stripT = 0.0;
    /// Scrolling only: the column's index in the strip, the argument to
    /// `strip.focus()`. -1 for every other cell.
    int columnIndex = -1;
    /// The window this cell stands for: the tile's window (tiling), the
    /// column's first tile (scrolling), or the TOPMOST occupant of the
    /// zone (snapping; empty for an empty zone). The argument to
    /// `placement.activate()` and the float / desktop verbs.
    QString windowId;
    /// The app and the title of `windowId`, as `placement.windows()` gives them.
    QString appId;
    QString title;
    /// Resolved icon name or path for `windowId`, empty when unknown.
    QString iconName;
    /// Snapping: any occupant demands attention. Tiling and scrolling:
    /// the cell's window does.
    bool urgent = false;
    bool offscreen = false;
    bool minimized = false;
    /// Scrolling windows only: a tab that is not the active one of its column,
    /// so another window is on the screen in its place.
    bool hidden = false;
};

/// One non-floating window on a screen, for `applyOccupancy`: the zones
/// it fills and whether it demands attention. The caller lists occupants
/// bottom to top, so the last occupant of a zone is its topmost window.
struct PHOSPHORSHELL_EXPORT Occupant
{
    QString windowId;
    QStringList zoneIds;
    bool urgent = false;
};

/// What `placement.windows()` tells of a window, with the overrides of the shell.
struct PHOSPHORSHELL_EXPORT WindowMeta
{
    QString appId;
    QString title;
    QString iconName = {};
    /// Window frame geometry in global logical coordinates, or null when unknown.
    QRectF frameGeometry = {};
};

/// One screen's row of `assignments.states()`.
struct PHOSPHORSHELL_EXPORT ScreenState
{
    /// 0 snapping, 1 tiling, 2 scrolling, -1 when the screen is not listed, placement is off, or a custom mode is
    /// active.
    int mode = -1;
    /// Canonical placement mode ID (`"snapping"`, `"autotile"`, `"scrolling"`, or any loaded custom mode ID). Empty
    /// when the screen is not listed or placement is off.
    QString modeId;
    /// The desktop that the screen shows, 1-based; 0 unknown.
    int virtualDesktop = 0;
    QString activity;
    QString layoutId;
    QString algorithmId;
    /// The algorithm that tiles. Empty when nothing tiles.
    QString activeAlgorithmId;
    QString scrollingTemplateId;
    bool layoutsAvailable = false;

    bool operator==(const ScreenState&) const = default;
};

/// One entry of `placement.tiles()`, with the screen of the call.
struct PHOSPHORSHELL_EXPORT TileRect
{
    QString windowId;
    QString screenId;
    QRect rect;
    bool floating = false;
    bool monocle = false;
    bool focused = false;
};

/// The scrolling parse: the visible columns as cells plus the lens band.
struct PHOSPHORSHELL_EXPORT StripParse
{
    QList<Cell> cells;
    /// Every window, including offscreen columns and inactive tabs.
    QList<Cell> windows;
    QRectF lens;
    bool vertical = false;
    int overflowLeft = 0;
    int overflowRight = 0;
    int viewOffsetPx = 0;
    int viewportPx = 0;
    int stripExtentPx = 0;
};

/// Hue for a cell rect: its horizontal center, clamped to 0..1.
PHOSPHORSHELL_EXPORT qreal hueFor(const QRectF& rect);

/**
 * @brief Parse a layout of `layouts.get()` into cells.
 *
 * Relative zones (`relativeGeometry`) map straight through. Fixed-mode
 * zones (`geometryMode` 1 with `fixedGeometry` in px) are scaled by the
 * work-area size; when that size is unknown (empty) they are dropped,
 * since there is nothing to scale against. Zones with a degenerate rect
 * are dropped as well.
 *
 * A layout with `fixedGeometryInDevicePixels` set counts its fixed zones in
 * the output's device pixels, and `deviceScale` is that output's logical
 * scale (from `screens.list()`, not the QScreen ratio, which is the integer
 * buffer scale on Wayland). Its fixed
 * zones are divided by the scale before the work area normalizes them, and
 * dropped while the scale is unknown (0, the default). The scale is ignored
 * for every other layout.
 */
PHOSPHORSHELL_EXPORT QList<Cell> parseSnappingLayout(const QJsonObject& layout, const QSize& workAreaSize,
                                                     qreal deviceScale = 0.0);

/**
 * @brief Normalize a tile batch for one screen against the work area.
 *
 * Entries naming another screen and `floating` entries are dropped.
 * `monocle` entries collapse into one cell (the first window's id) whose
 * `stack` is the number of windows sharing it. Every tiling cell is
 * occupied by definition.
 */
PHOSPHORSHELL_EXPORT QList<Cell> parseTileBatch(const QList<TileRect>& tiles, const QString& screenId,
                                                const QRect& workArea);

/**
 * @brief Parse the member `model` of `strip.get()` into cells plus the lens.
 *
 * One cell per column, keyed by the column's first tile window id, with
 * `stack` the tile count and `focused` for `activeColumn`. The rect's
 * strip axis is the column's position relative to the VIEWPORT window
 * (`[viewOffsetPx, viewOffsetPx + viewportPx]` maps to 0..1, and the
 * cross axis is the full 0..1), so a column straddling an edge is cut
 * and a column wholly outside is dropped and counted in
 * `overflowLeft` / `overflowRight`. `t` and `stripT` are the column's
 * start over the whole strip extent, the structure axis. The
 * lens is `{0, 1}` when the whole strip fits the viewport and the
 * viewport's fraction of the strip otherwise. `axis` 1 (vertical) puts
 * the strip axis on y. An empty object parses to nothing.
 *
 * `windows` has every window, with its strip axis not cut. The windows of
 * a stacked column share the cross axis in proportion to `crossPx`. Each
 * tab has the full rect of its column. A column with only minimized
 * windows has no cell. Its windows have an empty rect and are not
 * `offscreen`. A minimized window is never `focused`.
 */
PHOSPHORSHELL_EXPORT StripParse parseStripModel(const QJsonObject& model);

/// Canonical placement mode ID for @p name: `"snapping"`, `"autotile"` (also from `"tiling"`), `"scrolling"`,
/// or any other valid canonical mode ID matching `[a-z0-9][a-z0-9-]*`. Returns empty for `"off"`, `"none"`, empty,
/// or invalid names.
PHOSPHORSHELL_EXPORT QString canonicalModeId(const QString& name);
/// Legacy integer projection of a canonical @p modeId: 0 snapping, 1 autotile/tiling, 2 scrolling, else -1.
PHOSPHORSHELL_EXPORT int legacyModeFromId(const QString& modeId);
/// Canonical mode ID for a legacy integer @p mode: 0 `"snapping"`, 1 `"autotile"`, 2 `"scrolling"`, else empty.
PHOSPHORSHELL_EXPORT QString modeIdFromLegacy(int mode);
/// The mode of a name of the target `assignments`: 0 `snapping`, 1 `tiling`/`autotile`,
/// 2 `scrolling`, and -1 for each other one, such as `off`.
PHOSPHORSHELL_EXPORT int modeFromName(const QString& name);
/// The name of a mode for the target `assignments`, and empty for no mode.
PHOSPHORSHELL_EXPORT QString nameOfMode(int mode);

/// The entries of `placement.tiles(screenId)`. An entry without a window id is dropped.
PHOSPHORSHELL_EXPORT QList<TileRect> tileRectsFromJson(const QJsonArray& entries, const QString& screenId);

/// Check that `rect` has finite coordinates, positive size, and non-zero
/// extent after floating-point rounding (`right() > left()` and
/// `bottom() > top()`).
PHOSPHORSHELL_EXPORT bool isValidFrameGeometry(const QRectF& rect);

/// Projection of an inactive desktop's windows onto its work area.
struct PHOSPHORSHELL_EXPORT DesktopGeometryParse
{
    /// Visible viewport cells in normalized 0..1 work-area coordinates.
    QList<Cell> cells;
    /// Complete window list for the desktop, including offscreen or
    /// unmeasured windows.
    QList<Cell> windows;
    int overflowLeft = 0;
    int overflowRight = 0;
    /// True when real frame geometry drives the cells, and false when
    /// `stackedColumns()` stands in as the fallback.
    bool usedFrameGeometry = false;
};

/**
 * @brief Equal columns for a desktop whose window geometry is unknown.
 *
 * Inactive tiling and scrolling desktops use this fallback when no usable
 * frame geometry exists. It splits the work area into `windowIds.size()`
 * equal occupied columns, keyed by window id and hued at each center. It
 * drops empty ids and returns an empty map for an empty list.
 */
PHOSPHORSHELL_EXPORT QList<Cell> stackedColumns(const QStringList& windowIds);

/**
 * @brief Project an inactive desktop's windows onto the work area.
 *
 * For each non-empty id in `windowIds`, this function looks up a valid
 * finite `WindowMeta::frameGeometry` in `meta` and normalizes it against
 * `workArea`, matching `parseTileBatch()`. It omits windows wholly outside
 * `workArea` from `cells`, keeps them in `windows` with `offscreen` set,
 * and counts them in `overflowLeft` or `overflowRight`. Windows without
 * valid frame geometry stay in `windows` without adding synthetic rects
 * to `cells`.
 *
 * When `workArea` is empty or no window yields a visible cell, this
 * function falls back to `stackedColumns(windowIds)` with
 * `usedFrameGeometry` set to false.
 */
PHOSPHORSHELL_EXPORT DesktopGeometryParse parseDesktopWindows(const QStringList& windowIds,
                                                              const QHash<QString, WindowMeta>& meta,
                                                              const QRect& workArea);

/**
 * @brief Mark cells occupied from a window → zone-ids map.
 *
 * `occupancy` is windowId → the zone ids that window fills (a multi-zone
 * span lists every zone it covers). Floating windows must already be
 * filtered out by the caller. A cell whose id appears for
 * `focusedWindowId` is also marked focused.
 */
PHOSPHORSHELL_EXPORT void applyOccupancy(QList<Cell>& cells, const QHash<QString, QStringList>& occupancy,
                                         const QString& focusedWindowId = {});

/**
 * @brief Mark cells occupied from an ordered occupant list.
 *
 * Like the map overload, and additionally sets each occupied cell's
 * `windowId` to its topmost occupant (the last one listed, or the
 * focused window when it is among them, since focus raises) and
 * `urgent` when any occupant demands attention.
 */
PHOSPHORSHELL_EXPORT void applyOccupancy(QList<Cell>& cells, const QList<Occupant>& occupants,
                                         const QString& focusedWindowId = {});

/// Fill `appId` / `title` / `iconName` from `meta` for every cell with a
/// window id the table knows. Cells without an entry keep empty labels.
PHOSPHORSHELL_EXPORT void applyMetadata(QList<Cell>& cells, const QHash<QString, WindowMeta>& meta);

/// Mark the cells whose `windowId` is in `urgent`. Tiling and scrolling
/// cells key on their window; snapping cells are marked by the occupant
/// overload of `applyOccupancy` instead and are left alone here.
PHOSPHORSHELL_EXPORT void applyUrgency(QList<Cell>& cells, const QSet<QString>& urgent);

/// Mark the cell whose id equals `windowId` focused (tiling cells are
/// keyed by window id). No-op when nothing matches.
PHOSPHORSHELL_EXPORT void applyFocusByWindowId(QList<Cell>& cells, const QString& windowId);

/// The QML-facing shape: one QVariantMap per cell with the documented keys
/// (id, x, y, w, h, t, occupied, focused, label, zoneNumber, zoneIds, stack,
/// stripT, columnIndex, windowId, appId, title, iconName, urgent, offscreen,
/// minimized, hidden).
PHOSPHORSHELL_EXPORT QVariantList toVariantList(const QList<Cell>& cells);

/// `{x, y, w, h, vertical}` for a lens band, or an empty map for a null rect.
PHOSPHORSHELL_EXPORT QVariantMap lensToVariant(const QRectF& lens, bool vertical = false);

/// One screen's row of `assignments.states()`. `mode` is -1 when the screen is
/// not listed or its placement is off.
PHOSPHORSHELL_EXPORT ScreenState screenStateFor(const QJsonArray& states, const QString& screenId);

/**
 * @brief The argument `proxy` of `placement.setDropProxy()`.
 *
 * `rect` is the miniature's rect in screen-local pixels and `cells` a list
 * of `{id, x, y, w, h}` maps, one per zone cell, in the same space. The
 * document is `{"rect":[x,y,w,h],"cells":[{"id":..,"rect":[x,y,w,h]},..]}`.
 * Entries without an id or with an empty rect are dropped.
 */
PHOSPHORSHELL_EXPORT QJsonObject dropProxy(const QRect& rect, const QVariantList& cells);

} // namespace PhosphorShell::PlacementMapParser
