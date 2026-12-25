// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShell/PlacementMapParser.h>
#include <PhosphorShell/phosphorshell_export.h>

#include <PhosphorProtocol/WindowTypes.h>

#include <QHash>
#include <QList>
#include <QObject>
#include <QRect>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

QT_BEGIN_NAMESPACE
class QQmlEngine;
class QJSEngine;
class QDBusServiceWatcher;
QT_END_NAMESPACE

namespace PhosphorShell {

class PlacementMap;
class PlacementMapBus;
class Workspaces;

/**
 * @brief One screen's view of the placement engine, in work-area fractions.
 *
 * Vended by `PlacementMap.forScreen(name)` and owned by that singleton;
 * QML never constructs one. Every property has its own NOTIFY, and
 * `changed()` fires once per event-loop turn after any burst of updates,
 * so a painter can bind the properties and repaint on `changed`.
 *
 * `mode` is 0 snapping, 1 tiling, 2 scrolling, and -1 when the daemon is
 * absent or does not list this screen. `cells` is a list of maps with
 * `id, x, y, w, h, t, occupied, focused, label, zoneNumber, zoneIds,
 * stack, stripT, columnIndex, windowId, appId, title, iconName, urgent,
 * offscreen, minimized, hidden`, where the rect is
 * 0..1 of the work area and `t` is the hue axis. `lens` is the part of
 * the strip that is on the screen: `{x, y, w, h, vertical}` with the rect
 * 0..1 of the whole strip, not of the work area as in `cells`. It is empty
 * outside scrolling mode, for a pinned screen and for a strip with no
 * length. `stripExtentPx` is the strip's length in scrolling mode. A
 * daemon without `stripModelJson` does not tell the length and the axis:
 * `stripExtentPx` is then 0, and `lens` is the full rect with `vertical`
 * false.
 * `urgent` is true while any cell or window demands attention (it drives
 * the rail thickening over the map chip).
 *
 * `windows` has the same keys, one entry per window. In snapping, an entry
 * of a window in no zone has an empty rect and `zoneNumber` 0: the window
 * is on no cell, and the map does not know where it is on the screen.
 * With no placement mode, each window is such an entry.
 * `zoneIds` has the ids of all the zones that a window fills there, also when
 * another window is in front of it. The rect and `zoneNumber` are those of the
 * zone that comes first in the layout. `zoneIds` is empty in `cells`.
 * In scrolling on a live screen, `x` and `w` count along the strip in parts of
 * the screen (`y` and `h` on a vertical strip), so a window off the screen has
 * them below 0 or past 1. The windows of a column fill its other side, in
 * proportion to their sizes. A tab that is not the active one is `hidden`. It
 * has the rect of its column, and so does a `minimized` window, which is on no
 * screen. A column with only minimized windows is on no cell, and its windows
 * have an empty rect. On a pinned screen, a window that is partly on the
 * screen is cut to it. A window fully off the screen is `offscreen` and keeps
 * its full rect. No window there is `hidden` or `minimized`.
 *
 * `menuModel` is the right-click menu: after `refreshMenu()` it
 * holds one `{kind, id, name, current}` map per choice for this mode
 * (`kind` "layout", "algorithm" or "template") followed by `{kind:
 * "verb", id}` entries (snapping: editLayout, snapAll; tiling: retile,
 * promoteToMaster; scrolling: toggleMaximizeColumn). `applyMenuChoice`
 * assigns the choice for this screen and desktop, or runs the verb. A
 * choice also sets its mode and turns the placement of the desktop on, and
 * it can be refused (`modeFault`).
 * promoteToMaster and toggleMaximizeColumn act on the screen's own
 * daemon-reported focus, and do nothing without one or on a pinned screen.
 *
 * `workArea` and `cellRect(id)` are in this screen's logical coordinates,
 * origin at the screen's top-left, so a full-screen surface on the screen can
 * place an item on a cell directly.
 *
 * `currentDesktop` and `switchDesktop(index)` are both 0-based, matching
 * the row index of `Workspaces.model`.
 *
 * `pinnedDesktop` is -1 for the live screen (`forScreen`) and the 0-based
 * desktop for a screen vended by `forScreenDesktop`: a view of that
 * desktop's placement whether or not it is current (the
 * dashboard's grid). A pinned screen reads its mode and snapping layout
 * per desktop (`getModeForScreenDesktop`, `getLayoutForScreenDesktop`)
 * and its occupancy from `WindowTracking.getWindowStatesForDesktop`; it
 * never follows the engine's focus or a tile batch, both of which are
 * the current desktop's. See placementmap_desktop.cpp.
 */
class PHOSPHORSHELL_EXPORT PlacementMapScreen : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString screenName READ screenName CONSTANT)
    Q_PROPERTY(QString screenId READ screenId NOTIFY screenIdChanged)
    Q_PROPERTY(int mode READ mode NOTIFY modeChanged)
    /// Why the placement service refused the last choice of a mode: `mode_off`, `screen_off`, `activity_off`,
    /// `mode_rule`, `not_saved` or `wrong_value`. A D-Bus error is `not_saved` too. Empty when there is no refusal, and
    /// after a switch to another desktop or activity. refusedMode is the mode of the refused choice, or None.
    Q_PROPERTY(QString modeFault READ modeFault NOTIFY modeFaultChanged)
    Q_PROPERTY(int refusedMode READ refusedMode NOTIFY modeFaultChanged)
    Q_PROPERTY(qreal aspect READ aspect NOTIFY aspectChanged)
    Q_PROPERTY(QRect workArea READ workArea NOTIFY workAreaChanged)
    Q_PROPERTY(QVariantList cells READ cells NOTIFY cellsChanged)
    Q_PROPERTY(QVariantList windows READ windows NOTIFY windowsChanged)
    Q_PROPERTY(QVariantMap lens READ lens NOTIFY lensChanged)
    Q_PROPERTY(int overflowLeft READ overflowLeft NOTIFY overflowChanged)
    Q_PROPERTY(int overflowRight READ overflowRight NOTIFY overflowChanged)
    Q_PROPERTY(int stripExtentPx READ stripExtentPx NOTIFY stripExtentChanged)
    Q_PROPERTY(int desktopCount READ desktopCount NOTIFY desktopCountChanged)
    Q_PROPERTY(int currentDesktop READ currentDesktop NOTIFY currentDesktopChanged)
    Q_PROPERTY(bool urgent READ isUrgent NOTIFY urgentChanged)
    /// The desktop of this map has a window. In snapping and with no mode, `windows` also has the
    /// windows with no zone, such as a floating window. On a map of another
    /// desktop in tiling or scrolling, a floating window counts here, and
    /// `windows` does not have it. The live map of such a desktop knows only
    /// the windows of its layout.
    Q_PROPERTY(bool occupied READ isOccupied NOTIFY occupiedChanged)
    Q_PROPERTY(QVariantList menuModel READ menuModel NOTIFY menuModelChanged)
    Q_PROPERTY(bool layoutsAvailable READ layoutsAvailable NOTIFY layoutsAvailableChanged)
    Q_PROPERTY(int pinnedDesktop READ pinnedDesktop CONSTANT)

public:
    enum Mode {
        None = -1,
        Snapping = 0,
        Tiling = 1,
        Scrolling = 2,
    };
    Q_ENUM(Mode)

    PlacementMapScreen(const QString& screenName, PlacementMap* parent);
    /// A screen pinned to the 0-based `desktopIndex` (placementmap_desktop.cpp).
    PlacementMapScreen(const QString& screenName, int desktopIndex, PlacementMap* parent);
    ~PlacementMapScreen() override;

    [[nodiscard]] int pinnedDesktop() const;
    [[nodiscard]] bool isPinned() const;
    [[nodiscard]] bool usesPinnedFrameGeometry() const;
    [[nodiscard]] bool hasPinnedWindow(const QString& windowId) const;

    [[nodiscard]] QString screenName() const;
    [[nodiscard]] QString screenId() const;
    [[nodiscard]] int mode() const;
    [[nodiscard]] QString modeFault() const
    {
        return m_modeFault;
    }
    [[nodiscard]] int refusedMode() const
    {
        return m_refusedMode;
    }
    [[nodiscard]] bool layoutsAvailable() const;
    [[nodiscard]] qreal aspect() const;
    [[nodiscard]] QRect workArea() const;
    [[nodiscard]] QVariantList cells() const;
    [[nodiscard]] QVariantList windows() const;
    /// Activate a window from the complete navigation model.
    Q_INVOKABLE void activateNavigationWindow(const QString& windowId);
    /// Move any window in the navigation model, including offscreen columns.
    Q_INVOKABLE void moveNavigationWindowToDesktop(const QString& windowId, int index);
    Q_INVOKABLE void placeNavigationWindowInZone(const QString& windowId, const QString& zoneId);
    [[nodiscard]] QVariantMap lens() const;
    [[nodiscard]] int overflowLeft() const;
    [[nodiscard]] int overflowRight() const;
    [[nodiscard]] int stripExtentPx() const;
    [[nodiscard]] int desktopCount() const;
    [[nodiscard]] int currentDesktop() const;
    [[nodiscard]] bool isUrgent() const;
    [[nodiscard]] bool isOccupied() const;
    [[nodiscard]] QVariantList menuModel() const;

    /// The cell's rect in this screen's logical coordinates, origin at its
    /// top-left (work-area fractions scaled onto `workArea`), or a null rect
    /// for an unknown id.
    Q_INVOKABLE QRect cellRect(const QString& id) const;
    /// The id of the cell holding the focused window, or empty.
    Q_INVOKABLE QString focusedCellId() const;

    /// Click on a cell. Snapping: activate the zone's topmost window
    /// (`WindowTracking.activateWindow`), or snap the focused window into
    /// an empty zone. Tiling: activate that window. Scrolling:
    /// `Scrolling.focusColumnAt`, stepping one column at a time toward the
    /// cell on a daemon without it.
    Q_INVOKABLE void activate(const QString& id);
    /// Drag of one cell onto another. Snapping:
    /// `Snap.swapWindowsById` when the target is occupied, else
    /// `Snap.moveWindowToZone`. Tiling: `Autotile.swapWindows`. Scrolling:
    /// `Scrolling.moveColumnTo`, inert on a daemon without it. In scrolling,
    /// the ids can be the ones of windows off the screen.
    Q_INVOKABLE void moveCell(const QString& fromId, const QString& toId);
    /// Shift-drag of one cell onto another in scrolling mode: move the
    /// dragged window into the target column as a tab
    /// (`Scrolling.moveWindowToColumnAsTab`). Accepts visible cell ids or
    /// navigation window ids. Inert outside scrolling mode, on the same
    /// column, or on a daemon without it.
    Q_INVOKABLE void tabCell(const QString& fromId, const QString& toId);
    /// Middle-click: float the cell's window. Snapping:
    /// `Snap.toggleFloatForWindow`. Tiling and scrolling:
    /// `WindowTracking.setWindowFloatingForScreen`, falling back to the
    /// Snap verb on a daemon without it.
    Q_INVOKABLE void toggleFloat(const QString& id);
    /// Move the window in this cell or navigation entry to the desktop at this
    /// 0-based row of `Workspaces.model` (`WindowTracking.moveWindowToDesktop`,
    /// 1-based on the wire). Accepts a visible cell id or a navigation window
    /// id (including offscreen scrolling columns). Ignores the current desktop
    /// and is inert on a daemon without the method.
    Q_INVOKABLE void moveToDesktop(const QString& id, int index);
    /// Register the miniature as a drop proxy for the compositor's own
    /// window drag (`WindowDrag.registerDropProxy`). `miniatureScreenRect`
    /// is the miniature's rect and `cellScreenRects` one `{id, x, y, w, h}`
    /// map per cell, both in this screen's logical coordinates with its
    /// top-left as origin, as the daemon reads them. Active in snapping,
    /// tiling, and scrolling modes. A no-op otherwise, on a pinned desktop,
    /// or on a daemon without it. Change-gated: re-sent only when the
    /// payload differs.
    Q_INVOKABLE void registerDropProxy(const QRect& miniatureScreenRect, const QVariantList& cellScreenRects);
    /// Withdraw the drop proxy, if one is registered.
    Q_INVOKABLE void unregisterDropProxy();
    /// Re-fetch `menuModel` for the current mode. Async; `menuModelChanged`
    /// fires when the list is in.
    Q_INVOKABLE void refreshMenu();
    /// Give this desktop the mode that the user picks. The placement also goes on where the user turned it off for
    /// this desktop. See `modeFault` for a refusal.
    Q_INVOKABLE void setPlacementMode(int mode);
    /// The user saw the refusal, or opens a view that must not show one from before. An answer that is on its way does
    /// not count any more.
    Q_INVOKABLE void clearModeFault();
    /// Apply one `menuModel` entry: assign the layout / algorithm /
    /// template to this screen and desktop, or run the verb.
    Q_INVOKABLE void applyMenuChoice(const QString& kind, const QString& id);
    /// Wheel over the map. Scrolling pans the strip; snapping and tiling
    /// move focus one cell in reading order.
    Q_INVOKABLE void scrollView(int delta);
    /// Drag of the lens: pan the strip's view by `px` in strip space
    /// (`Scrolling.scrollViewByPx`). Scrolling only.
    Q_INVOKABLE void scrollViewByPx(int px);
    /// Switch to the desktop at this 0-based row of `Workspaces.model`.
    Q_INVOKABLE void switchDesktop(int index);

    /// Forget everything and re-resolve from the daemon. Called by the
    /// singleton when the service (re)appears.
    void reseed();
    /// The daemon left the bus: mode -1, no cells.
    void serviceLost();
    /// Re-read the mode for the current (screen, desktop, activity).
    void refreshMode();
    /// Clear a refusal of a choice for another desktop or activity than the current one.
    void forgetOldModeFault();
    /// Re-read the work area, the screen origin and the output's scale.
    Q_INVOKABLE void refreshGeometry();
    /// Occupancy (snapping) or focus (any mode) changed upstream.
    void occupancyChanged();
    /// A `windowsTileRequested` batch arrived; ignored unless it names us.
    void tileBatchReceived(const QList<PlacementMapParser::TileRect>& tiles);
    /// `Tiling.tilingChanged` for this screen.
    void tilingChanged();
    /// `WindowTracking.windowStateChanged` landed in the singleton's table
    /// (or the table was re-seeded). The live screen rebuilds from it. A
    /// pinned screen and a live one in snapping or with no mode read the states of
    /// their desktop.
    void windowStatesChanged();
    /// One `WindowTracking.windowStateChanged`, after the singleton's table took it.
    void windowStateChanged(const PhosphorProtocol::WindowStateEntry& entry);
    /// `LayoutRegistry.screenStatesChanged`: the desktop of a live screen can
    /// have changed while its layout stays the same.
    void screenStatesChanged();
    /// `Scrolling.stripChanged` / `stripContextChanged` for this screen.
    void stripChanged();
    /// `Tiling.focusedWindowChanged` for this screen: the engine's own
    /// focus, which supersedes the singleton's focus-request proxy.
    void focusedWindowChanged(const QString& windowId);
    void desktopsChanged();

Q_SIGNALS:
    void screenIdChanged();
    void modeChanged();
    void modeFaultChanged();
    void layoutsAvailableChanged();
    void aspectChanged();
    void workAreaChanged();
    void cellsChanged();
    void windowsChanged();
    void lensChanged();
    void overflowChanged();
    void stripExtentChanged();
    void desktopCountChanged();
    void currentDesktopChanged();
    void urgentChanged();
    void occupiedChanged();
    void menuModelChanged();
    /// Coalesced: once per event-loop turn after any of the above.
    void changed();

private:
    void resolveScreenId();
    void fetchDeviceScale();
    void fetchModeData();
    void fetchSnappingLayout();
    void fetchStrip();
    void fetchVisibleStrip();
    void stripFetchFinished();
    void fetchCurrentTiles();
    void fetchFocus();
    void applyStrip(const PlacementMapParser::StripParse& parse);
    void applyTiles(const QList<PlacementMapParser::TileRect>& tiles);
    void stepFocusToward(const PlacementMapParser::Cell* cell);
    void rebuildFromSource();
    void setMode(int mode);
    void setState(const PlacementMapParser::ScreenState& state);
    void schedulePublish();
    void publish();
    // placementmap_actions.cpp
    void activateWindow(const QString& windowId);
    void setWindowFloating(const QString& windowId);
    void sendMoveWindowToDesktop(const QString& windowId, int index);
    void fetchSnappingMenu();
    void fetchTilingMenu();
    void fetchScrollingMenu();
    void setMenu(const QVariantList& menu);
    void runVerb(const QString& id);
    [[nodiscard]] QString verbTargetWindowId() const;
    // placementmap_desktop.cpp
    void fetchPinnedMode();
    void fetchPinnedSnappingLayout();
    void fetchDesktopWindows();
    /// `answered` is false for an older daemon, and for an error with no earlier
    /// answer for this desktop: the live map in snapping then keeps the windows
    /// of the singleton's table.
    void applyDesktopWindows(const PhosphorProtocol::WindowStateList& states, bool answered = true);
    void rebuildPinnedSource();
    void clearPinnedSource();
    void sendDropProxy(const QString& json);
    [[nodiscard]] int wireDesktop() const;
    /// Ask the placement service for @p mode with @p layoutId, or with the layout that the desktop has. For @p
    /// activity, or for all of them when it is empty.
    void chooseMode(int mode, const QString& layoutId, const QString& activity);
    void setModeFault(const QString& fault, int mode);
    [[nodiscard]] const PlacementMapParser::Cell* cellById(const QString& id) const;
    /// Snapping: the windows of this desktop that are in a zone.
    [[nodiscard]] QList<PlacementMapParser::Occupant> snappingOccupants() const;
    void forgetDesktopWindows();
    /// The windows come from the read of the desktop: on a pinned map, in
    /// snapping and with placement off. A live map in tiling or scrolling has
    /// them from the tiles or the strip.
    [[nodiscard]] bool readsDesktopWindows() const;
    [[nodiscard]] QString effectiveFocusedWindowId() const;
    /// Async daemon call whose reply is dropped if the screen has been
    /// reseeded since it was sent. `onError` runs for a D-Bus error (an
    /// older daemon without the method, typically) under the same
    /// generation guard.
    template<typename Reply, typename Fn, typename ErrFn>
    void call(const QString& interface, const QString& method, const QVariantList& args, Fn&& onReply, ErrFn&& onError);
    template<typename Reply, typename Fn>
    void call(const QString& interface, const QString& method, const QVariantList& args, Fn&& onReply);

    PlacementMap* m_map = nullptr;
    QString m_screenName;
    QString m_screenId;
    // -1 for the live screen; the 0-based desktop for a pinned one.
    int m_pinnedDesktop = -1;
    // Pinned screens: the desktop's occupants (snapping) or window ids
    // (tiling / scrolling) from getWindowStatesForDesktop.
    QList<PlacementMapParser::Occupant> m_pinnedOccupants;
    QStringList m_pinnedWindowIds;
    // Snapping and no mode: the windows of the desktop at the last getWindowStatesForDesktop.
    // The singleton's table has the windows of all desktops of the screen, so
    // these decide which of them the live map has in snapping. False while there
    // is no answer for the desktop: that map then has the whole table.
    QStringList m_desktopWindowIds;
    bool m_knowsDesktopWindows = false;
    // The desktop and the activity of that read.
    int m_desktopOfWindows = 0;
    QString m_activityOfWindows;
    // The coalescer behind windowStatesChanged.
    QTimer m_desktopRefetch;
    // Scrolling.stripChanged is a wake-up per placement change, and a drag or
    // the edge auto-scroll emits one per step. The settle timer folds a burst
    // into one stripModelJson read (a daemon-side relayout each), and a
    // wake-up landing while a read is in flight re-arms it once on the reply.
    QTimer m_stripRefetch;
    bool m_stripFetchInFlight = false;
    bool m_stripRefetchWanted = false;
    // The same wake-up reaches a screen in another mode as a mode re-read
    // (a context epoch change can mean the desktop switched onto a scrolling
    // context), coalesced on the same settle so a drag step on one screen
    // does not cost every other screen a round trip per step.
    QTimer m_modeRefetch;
    // Both in the daemon's global coordinates; the published workArea and
    // cellRect() subtract the screen origin.
    QRect m_workArea;
    QRect m_screenGeometry;
    int m_mode = None;
    QString m_modeFault;
    int m_refusedMode = None;
    int m_modeChoice = 0; ///< The number of the last choice
    int m_choiceDesktop = 0;
    QString m_choiceActivity;
    // The service answered for the mode. Before that, None does not mean that
    // placement is off.
    bool m_modeKnown = false;
    // The engine's own focus for this screen (Tiling.managedFocusedWindow
    // / focusedWindowChanged). Authoritative once the daemon has answered;
    // until then the singleton's focus-request proxy stands in.
    QString m_focusedWindowId;
    bool m_focusFromDaemon = false;
    // Bumped by reseed()/serviceLost(); in-flight replies carry the value
    // they were sent under and are dropped on mismatch.
    int m_generation = 0;
    // The screen's getScreenStates row: the resolved ids behind `mode`
    // and the daemon's (desktop, activity) for the assignment verbs.
    PlacementMapParser::ScreenState m_state;
    // Bumped per refreshMenu(); a fetch that started under an older value
    // publishes nothing.
    int m_menuGeneration = 0;
    // The last drop-proxy payload sent, empty while none is registered.
    QString m_dropProxyJson;

    // Source data, before occupancy and focus are layered on.
    QList<PlacementMapParser::Cell> m_source;
    QList<PlacementMapParser::Cell> m_sourceWindows;
    QList<PlacementMapParser::Cell> m_resolvedWindows;
    QList<PlacementMapParser::TileRect> m_lastBatch;
    QRectF m_sourceLens;
    bool m_sourceVertical = false;
    int m_sourceOverflowLeft = 0;
    int m_sourceOverflowRight = 0;
    int m_sourceStripExtentPx = 0;

    // Resolved cells (occupancy + focus applied), the input to publish().
    QList<PlacementMapParser::Cell> m_resolved;

    // Published values, change-gated.
    QVariantList m_cells;
    QVariantList m_windows;
    QVariantMap m_lens;
    QRect m_publishedWorkArea;
    qreal m_aspect = 0.0;
    int m_overflowLeft = 0;
    int m_overflowRight = 0;
    int m_stripExtentPx = 0;
    int m_desktopCount = 0;
    int m_currentDesktop = -1;
    bool m_urgent = false;
    bool m_occupied = false;
    // A pinned desktop: whether the daemon knows a window on it, also one that floats.
    bool m_pinnedHasWindow = false;
    QVariantList m_menu;

    QTimer m_coalesce;

    // The output's logical scale from the daemon (Screen.getScreenInfo
    // devicePixelRatio), which a snapping layout counting its fixed zones in
    // device pixels is divided by. 0 until the daemon has answered. Re-read
    // with the work area. Appended last (installed class).
    qreal m_deviceScale = 0.0;
    // True when a pre-publish property (mode, desktop count/current) changed
    // since the last publish(), so publish() emits changed() even if cells did
    // not move.
    bool m_changedSincePublish = false;
};

/**
 * @brief QML singleton: the placement engine's geometry per screen.
 *
 *     import Phosphor.Shell
 *     readonly property var map: PlacementMap.forScreen(screen.name)
 *
 * One `PlacementMapScreen` per QScreen name, created on first request,
 * parented here and handed to QML under C++ ownership so the engine never
 * collects it. The singleton holds the process's daemon subscriptions
 * (one per QML engine) and the shared occupancy table; the screens hold
 * their own geometry.
 *
 * Registered imperatively in ShellEngine::load(), like Workspaces.
 */
class PHOSPHORSHELL_EXPORT PlacementMap : public QObject
{
    Q_OBJECT

    /// Whether the daemon is on the session bus right now.
    Q_PROPERTY(bool available READ isAvailable NOTIFY availableChanged)

public:
    explicit PlacementMap(QObject* parent = nullptr);
    /// Dependency-injection constructor for tests. Uses `workspaces` when
    /// non-null (caller owns it and must keep it alive longer than this map),
    /// or creates a default `Workspaces` child when null.
    explicit PlacementMap(Workspaces* workspaces, QObject* parent);
    ~PlacementMap() override;

    /// QML-singleton factory hook.
    [[nodiscard]] static PlacementMap* create(QQmlEngine* engine, QJSEngine* scriptEngine);

    /// The map for a QScreen name (`PanelWindow.screen.name`). Same
    /// object every call; owned by this singleton.
    Q_INVOKABLE PhosphorShell::PlacementMapScreen* forScreen(const QString& screenName);
    /// The map for a QScreen name pinned to the 0-based `desktopIndex`
    /// (a row of `Workspaces.model`). The CURRENT desktop's map is the live
    /// one, so this answers `forScreen(screenName)` for it (and for a
    /// negative index); every other desktop gets its own screen object,
    /// cached per (screen, desktop) and owned here like the live ones.
    ///
    /// That choice is made PER CALL, not maintained. A screen handed back for
    /// a non-current desktop stays pinned for its whole life, so switching to
    /// that desktop does not turn it into the live map — it keeps tracking
    /// through its own refetch rather than the engine's focus and tile edges.
    /// A consumer that wants the live map to follow the active desktop must
    /// call again when `Workspaces.activeIndex` changes; binding through that
    /// property is enough to re-run this.
    Q_INVOKABLE PhosphorShell::PlacementMapScreen* forScreenDesktop(const QString& screenName, int desktopIndex);

    [[nodiscard]] bool isAvailable() const;
    [[nodiscard]] Workspaces* workspaces() const;

    /// windowId → zone ids for non-floating windows on `screenId`.
    [[nodiscard]] QHash<QString, QStringList> occupancyForScreen(const QString& screenId) const;
    /// The non-floating windows on `screenId`, oldest state change first,
    /// so the last occupant of a zone is its topmost window.
    [[nodiscard]] QList<PlacementMapParser::Occupant> occupantsForScreen(const QString& screenId) const;
    /// The window the daemon last asked the compositor to focus or
    /// activate, or empty. The focus proxy a screen falls back on until
    /// `Tiling.managedFocusedWindow` has answered for it; see the .cpp.
    [[nodiscard]] QString focusedWindowId() const;
    /// Whether the last snapshot of the host told the focus of its windows.
    [[nodiscard]] bool hasHostFocus() const;
    /// The one of `windowIds` that has the focus in the last snapshot of the
    /// host, or empty.
    [[nodiscard]] QString hostFocusAmong(const QStringList& windowIds) const;
    /// `WindowTracking.getWindowMetadata` answers plus any shell-supplied
    /// overrides, by window id.
    [[nodiscard]] const QHash<QString, PlacementMapParser::WindowMeta>& windowMetadata() const;
    /// Supply or override metadata (`appId`, `title`, `iconName`) for one
    /// window, e.g. from compositor IPC or a desktop-entry lookup. Rebuilds
    /// every screen when the merged metadata changes.
    Q_INVOKABLE void setWindowMetadata(const QString& windowId, const QString& appId, const QString& title,
                                       const QString& iconName = QString());
    /// Supply or override only `iconName` for one window while preserving
    /// daemon-provided `appId` and `title`.
    Q_INVOKABLE void setWindowIconName(const QString& windowId, const QString& iconName);
    /// Supply or override only `frameGeometry` (in global logical coordinates)
    /// for one window while preserving `appId`, `title`, and `iconName`. An
    /// empty or non-finite rect clears the geometry override.
    Q_INVOKABLE void setWindowFrameGeometry(const QString& windowId, const QRectF& frameGeometry);
    /// Clear all shell-supplied `frameGeometry` overrides while preserving
    /// `appId`, `title`, and `iconName` overrides.
    Q_INVOKABLE void clearWindowFrameGeometries();
    /// Replace all shell-supplied metadata overrides from a snapshot of
    /// `{windowId, appId, title, iconName, frameGeometry}` maps (or
    /// `frameX`, `frameY`, `frameWidth`, `frameHeight` in global logical
    /// coordinates). Keys omitted from a map leave the daemon's value intact.
    ///
    /// The `focused` key of a map tells whether the window has the keyboard
    /// focus of the compositor. A snapping screen shows this focus, because the
    /// daemon has none for it. When no map has the key, the focus of the host is unknown.
    Q_INVOKABLE void setWindowMetadataSnapshot(const QVariantList& entries);
    /// Remove shell-supplied metadata overrides for `windowId`.
    Q_INVOKABLE void removeWindowMetadata(const QString& windowId);
    /// Windows demanding attention (`getUrgentWindows` seeded, then
    /// `windowUrgencyChanged`).
    [[nodiscard]] const QSet<QString>& urgentWindows() const;
    /// The current activity id (`LayoutRegistry.getCurrentActivity`).
    [[nodiscard]] QString currentActivity() const;

Q_SIGNALS:
    void availableChanged();

private:
    // Screens issue their daemon calls through the singleton's bus.
    friend class PlacementMapScreen;

    struct WindowOccupancy
    {
        QString screenId;
        QStringList zoneIds;
        // Order of the last state change; higher is more recent.
        quint64 seq = 0;
    };

    /// Phase-2 and phase-3 daemon surfaces, each assumed present until a
    /// call fails with UnknownMethod; then the screens use the fallback.
    /// Reset when the service (re)appears, since it may have been upgraded.
    struct Capabilities
    {
        bool stripModel = true;
        bool currentTiles = true;
        bool focusQuery = true;
        bool focusColumnAt = true;
        bool scrollViewByPx = true;
        bool windowMetadata = true;
        bool urgentWindows = true;
        bool activateWindow = true;
        bool setWindowFloatingForScreen = true;
        bool moveWindowToDesktop = true;
        bool moveColumnTo = true;
        bool moveWindowToColumnAsTab = true;
        bool dropProxy = true;
        bool windowStatesForDesktop = true;
    };

    struct ExternalWindowMeta
    {
        std::optional<QString> appId;
        std::optional<QString> title;
        std::optional<QString> iconName;
        std::optional<QRectF> frameGeometry;
    };

    struct MetadataDiff
    {
        bool labelsChanged = false;
        bool frameGeometryChanged = false;
    };

    void setAvailable(bool available);
    void seedWindowStates();
    void seedUrgentWindows();
    void seedActivity();
    void applyWindowState(const QString& windowId, const QString& screenId, const QStringList& zoneIds, bool floating);
    void forEachScreen(void (PlacementMapScreen::*fn)());
    void notifyMetadataChanged(const MetadataDiff& diff, const QString& singleWindowId = {});
    /// The `m_screens` key for a live (-1) or pinned screen.
    [[nodiscard]] static QString screenKey(const QString& screenName, int desktopIndex);
    /// Ask the daemon for a window's app id and title once; the answer
    /// lands in `windowMetadata()` and rebuilds every screen.
    void requestMetadata(const QString& windowId);
    /// A screen's resolved cells reference these windows; metadata for
    /// windows no screen references any more is dropped (coalesced).
    void noteReferencedWindows(PlacementMapScreen* screen, const QSet<QString>& windowIds);
    void pruneMetadata();
    /// Recompute `m_metadata[windowId]` from D-Bus and shell-supplied tables.
    /// Reports which metadata fields changed.
    MetadataDiff updateMergedMetadata(const QString& windowId);
    /// Recompute all merged entries. Reports which metadata fields changed.
    MetadataDiff rebuildMergedMetadata();

    PlacementMapBus* m_bus = nullptr;
    QDBusServiceWatcher* m_watcher = nullptr;
    Workspaces* m_workspaces = nullptr;
    // Keyed by screenKey(): the live screen under its name, the pinned
    // ones under name + desktop.
    QHash<QString, PlacementMapScreen*> m_screens;
    QHash<QString, WindowOccupancy> m_occupancy;
    quint64 m_occupancySeq = 0;
    QString m_focusedWindowId;
    QString m_activity;
    QHash<QString, PlacementMapParser::WindowMeta> m_metadata;
    QSet<QString> m_metadataPending;
    QHash<PlacementMapScreen*, QSet<QString>> m_referenced;
    QSet<QString> m_urgent;
    QTimer m_prune;
    Capabilities m_caps;
    bool m_available = false;
    // Appended last (installed class): daemon metadata and shell overrides
    // merged into `m_metadata`.
    QHash<QString, PlacementMapParser::WindowMeta> m_dbusMetadata;
    QHash<QString, ExternalWindowMeta> m_externalMetadata;
    quint64 m_availabilityGeneration = 0;
    // The ids of the focused window in the last snapshot of the host. Nothing
    // when the snapshot did not tell the focus.
    std::optional<QSet<QString>> m_hostFocus;
};

} // namespace PhosphorShell
