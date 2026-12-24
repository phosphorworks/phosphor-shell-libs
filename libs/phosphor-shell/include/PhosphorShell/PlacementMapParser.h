// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShell/phosphorshell_export.h>

#include <QHash>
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
 * and tiling, and the visible-cut fallback for scrolling until the daemon
 * exposes the strip extent.
 */
struct PHOSPHORSHELL_EXPORT Cell
{
    QString id;
    QRectF rect;
    qreal t = 0.0;
    bool occupied = false;
    bool focused = false;
    QString label;
    /// Snapping only: the zone's 1-based number, used by the click path
    /// (`Snap.snapToZoneByNumber`). 0 for tiling and scrolling cells.
    int zoneNumber = 0;
    /// A window of the snapping mode only: the ids of all the zones that it
    /// fills, in the order of the daemon. `rect` and `zoneNumber` are those of
    /// the zone that comes first in the layout. Empty for a zone.
    QStringList zoneIds;
    /// Tiling monocle and scrolling columns: how many windows share this
    /// rect (a tabbed or stacked column's tile count). 1 otherwise.
    int stack = 1;
    /// Scrolling only: the column's start as a fraction of the whole strip
    /// (`stripPosPx / stripExtentPx`), the structure axis: the first column
    /// is cyan and the last rose, whatever is visible. It
    /// is the hue for a strip cell, kept apart from `t` so a reader can
    /// tell a real strip position from the visible-cut fallback. 0 for
    /// snapping and tiling cells.
    qreal stripT = 0.0;
    /// Scrolling only: the column's index in the strip, the argument to
    /// `Scrolling.focusColumnAt`. -1 for every other cell.
    int columnIndex = -1;
    /// The window this cell stands for: the tile's window (tiling), the
    /// column's first tile (scrolling), or the TOPMOST occupant of the
    /// zone (snapping; empty for an empty zone). The argument to
    /// `WindowTracking.activateWindow` and the float / desktop verbs.
    QString windowId;
    /// `WindowTracking.getWindowMetadata` for `windowId`, empty until it
    /// has answered.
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

/// `WindowTracking.getWindowMetadata` plus optional shell-supplied overrides.
struct PHOSPHORSHELL_EXPORT WindowMeta
{
    QString appId;
    QString title;
    QString iconName = {};
    /// Window frame geometry in global logical coordinates, or null when unknown.
    QRectF frameGeometry = {};
};

/// One screen's row of `LayoutRegistry.getScreenStates`.
struct PHOSPHORSHELL_EXPORT ScreenState
{
    /// 0 snapping, 1 tiling, 2 scrolling, -1 when the screen is not listed.
    int mode = -1;
    /// The daemon's resolved desktop for this screen, 1-based; 0 unknown.
    int virtualDesktop = 0;
    QString activity;
    QString layoutId;
    QString algorithmId;
    QString scrollingTemplateId;
    bool layoutsAvailable = false;

    bool operator==(const ScreenState&) const = default;
};

/// A tile from a `Tiling.windowsTileRequested` batch, reduced to what the
/// map needs so the parser stays free of the D-Bus wire types.
struct PHOSPHORSHELL_EXPORT TileRect
{
    QString windowId;
    QString screenId;
    QRect rect;
    bool floating = false;
    bool monocle = false;
};

/// The scrolling parse: the visible columns as cells plus the lens band.
/// The three pixel fields come from `stripModelJson` only; the
/// `visibleStripJson` fallback leaves them 0.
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
 * @brief Parse a `LayoutRegistry.getLayout` JSON document into cells.
 *
 * Relative zones (`relativeGeometry`) map straight through. Fixed-mode
 * zones (`geometryMode` 1 with `fixedGeometry` in px) are scaled by the
 * work-area size; when that size is unknown (empty) they are dropped,
 * since there is nothing to scale against. Zones with a degenerate rect
 * are dropped as well.
 *
 * A layout with `fixedGeometryInDevicePixels` set counts its fixed zones in
 * the output's device pixels, and `deviceScale` is that output's logical
 * scale (the daemon's `Screen.getScreenInfo` `devicePixelRatio`, not the
 * QScreen ratio, which is the integer buffer scale on Wayland). Its fixed
 * zones are divided by the scale before the work area normalizes them, and
 * dropped while the scale is unknown (0, the default). The scale is ignored
 * for every other layout.
 */
PHOSPHORSHELL_EXPORT QList<Cell> parseSnappingLayout(const QString& layoutJson, const QSize& workAreaSize,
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
 * @brief Parse `Scrolling.visibleStripJson` into cells plus the lens.
 *
 * The payload only carries the visible cut (0..1 rects with `zoneNumber`),
 * so the lens is the whole band and the hue axis is the visible cut.
 * That is the fallback for a daemon without `stripModelJson`.
 */
PHOSPHORSHELL_EXPORT StripParse parseVisibleStrip(const QString& stripJson);

/**
 * @brief Parse `Scrolling.stripModelJson` into cells plus the lens.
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
 * the strip axis on y. An empty object (`{}`, the daemon's answer for a
 * screen that is not scrolling) or a malformed document parses to
 * nothing.
 *
 * `windows` has every window, with its strip axis not cut. The windows of
 * a stacked column share the cross axis in proportion to `crossPx`. Each
 * tab has the full rect of its column. A column with only minimized
 * windows has no cell. Its windows have an empty rect and are not
 * `offscreen`. A minimized window is never `focused`.
 */
PHOSPHORSHELL_EXPORT StripParse parseStripModel(const QString& modelJson);

/**
 * @brief Read a `Tiling.currentTilesJson` array into tile rects.
 *
 * Entries are `{windowId, x, y, width, height, screenId, monocle,
 * floating, zoneId}` in screen pixels, the same shape as a
 * `windowsTileRequested` batch. Entries without a window id are dropped;
 * nothing else is filtered here so the result can stand in for a batch.
 */
PHOSPHORSHELL_EXPORT QList<TileRect> tileRectsFromJson(const QString& tilesJson);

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

/// `parseTileBatch(tileRectsFromJson(tilesJson), screenId, workArea)`.
PHOSPHORSHELL_EXPORT QList<Cell> parseCurrentTiles(const QString& tilesJson, const QString& screenId,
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

/// Look up one screen's `mode` in a `getScreenStates` JSON array.
/// Returns -1 when the screen is not listed or the document is malformed.
PHOSPHORSHELL_EXPORT int modeForScreen(const QString& statesJson, const QString& screenId);

/// One screen's full row of a `getScreenStates` JSON array: the mode plus
/// the resolved layout / algorithm / template ids and the daemon's own
/// (desktop, activity) for the screen. `mode` is -1 when the screen is
/// not listed or the document is malformed.
PHOSPHORSHELL_EXPORT ScreenState screenStateFor(const QString& statesJson, const QString& screenId);

/**
 * @brief Build the `WindowDrag.registerDropProxy` payload.
 *
 * `rect` is the miniature's rect in screen-local pixels and `cells` a list
 * of `{id, x, y, w, h}` maps, one per zone cell, in the same space. The
 * document is `{"rect":[x,y,w,h],"cells":[{"id":..,"rect":[x,y,w,h]},..]}`.
 * Entries without an id or with an empty rect are dropped.
 */
PHOSPHORSHELL_EXPORT QString dropProxyJson(const QRect& rect, const QVariantList& cells);

} // namespace PhosphorShell::PlacementMapParser
