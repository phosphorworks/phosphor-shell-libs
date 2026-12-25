// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShell/PlacementMapParser.h>
#include <PhosphorShell/phosphorshell_export.h>

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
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
 * `mode` is 0 snapping, 1 tiling, 2 scrolling, and -1 when the placement host
 * is absent, does not list this screen, or has its placement off. `cells` is a list of maps with
 * `id, x, y, w, h, t, occupied, focused, label, zoneNumber, zoneIds,
 * stack, stripT, columnIndex, windowId, appId, title, iconName, urgent,
 * offscreen, minimized, hidden`, where the rect is
 * 0..1 of the work area and `t` is the hue axis. `lens` is the part of
 * the strip that is on the screen: `{x, y, w, h, vertical}` with the rect
 * 0..1 of the whole strip, not of the work area as in `cells`. It is empty
 * outside scrolling mode, for a pinned screen and for a strip with no
 * length. `stripExtentPx` is the strip's length in scrolling mode.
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
 * focused window, and do nothing without one or on a pinned screen.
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
 * dashboard's grid). A pinned screen reads its mode and its layout with
 * `assignments.resolve()`. It never follows the focus or the tiles of the
 * engine, which are those of the current desktop. See
 * placementmap_desktop.cpp.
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

    /// Reads the geometry of the screens again.
    Q_INVOKABLE void refreshGeometry();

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
    friend class PlacementMap;

    // The singleton calls these when it has new data.
    /// The connection to the host is gone: mode -1, no cells.
    void hostLost();
    /// Clear a refusal of a choice for another desktop or activity than the current one.
    void forgetOldModeFault();
    /// The table of the screens is new.
    void screensChanged();
    /// The states of the assignments are new. `readsAll` reads the data of the mode also when the state is the same.
    void statesChanged(bool readsAll);
    void layoutsChanged(const QStringList& layoutIds);
    void tilesChanged();
    void stripChanged();
    void desktopsChanged();
    /// The windows, their labels, their urgency or the focus changed.
    void windowsUpdated();

    void fetchModeData();
    void fetchLayout();
    void applyLayout();
    void fetchStrip();
    void stripFetchFinished();
    void fetchTiles();
    void applyStrip(const PlacementMapParser::StripParse& parse);
    void applyTiles();
    void stepFocusToward(const PlacementMapParser::Cell* cell);
    void clearSource();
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
    void rebuildPinnedSource();
    void sendDropProxy(const QString& json);
    [[nodiscard]] int wireDesktop() const;
    /// Ask the placement service for @p mode with @p layoutId, or with the layout that the desktop has. For @p
    /// activity, or for all of them when it is empty.
    void chooseMode(int mode, const QString& layoutId, const QString& activity);
    void setModeFault(const QString& fault, int mode);
    [[nodiscard]] const PlacementMapParser::Cell* cellById(const QString& id) const;
    [[nodiscard]] QString effectiveFocusedWindowId() const;
    /// D-Bus call of an action. Its reply is dropped when the connection to the
    /// host was lost since it was sent. `onError` runs for a D-Bus error (an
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
    // Pinned tiling and scrolling: the windows of the layout of the desktop.
    QStringList m_pinnedWindowIds;
    // strip.changed is a wake-up per placement change, and a drag or the edge
    // auto-scroll sends one per step. The settle timer folds a burst into one
    // read, and a wake-up while a read runs arms it one time on the reply.
    QTimer m_stripRefetch;
    bool m_stripFetchInFlight = false;
    bool m_stripRefetchWanted = false;
    // Both in the global coordinates of the host; the published workArea and
    // cellRect() subtract the screen origin.
    QRect m_workArea;
    QRect m_screenGeometry;
    int m_mode = None;
    QString m_modeFault;
    int m_refusedMode = None;
    int m_modeChoice = 0; ///< The number of the last choice
    int m_choiceDesktop = 0;
    QString m_choiceActivity;
    // The host answered for the mode. Before that, None does not mean that
    // placement is off.
    bool m_modeKnown = false;
    // Tiling and scrolling on a live screen: the focused window of this screen.
    QString m_focusedWindowId;
    // Bumped when the connection is lost and when the screen has a new id. An
    // answer to a read from before is dropped.
    int m_generation = 0;
    // The screen's row of assignments.states(): the resolved ids behind `mode`
    // and the desktop and activity for the assignment verbs. A pinned screen
    // has the answer of assignments.resolve() here.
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
    QList<PlacementMapParser::TileRect> m_tiles;
    // The snapping layout, and its id. The id is empty when a read is due.
    QJsonObject m_layout;
    QString m_layoutId;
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
    // The desktop of the map has a window, also one that floats and is on no cell.
    bool m_hasWindow = false;
    QVariantList m_menu;

    QTimer m_coalesce;

    // The output's logical scale, which a snapping layout counting its fixed
    // zones in device pixels is divided by. 0 until the host has told it.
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
 * collects it. The singleton holds the connection to the placement host (one per
 * QML engine) and the tables of the screens and the windows. The screens hold
 * their own geometry.
 *
 * The host is the program that has the socket `phosphor-placement` of the display,
 * so the map works in the same way with each host.
 *
 * Registered imperatively in ShellEngine::load(), like Workspaces.
 */
class PHOSPHORSHELL_EXPORT PlacementMap : public QObject
{
    Q_OBJECT

    /// Whether the map is connected to the placement host.
    Q_PROPERTY(bool available READ isAvailable NOTIFY availableChanged)

public:
    explicit PlacementMap(QObject* parent = nullptr);
    /// Dependency-injection constructor for tests. Uses `workspaces` when
    /// non-null (caller owns it and must keep it alive longer than this map),
    /// or creates a default `Workspaces` child when null.
    /// An empty `socketPath` is the socket of the display.
    explicit PlacementMap(Workspaces* workspaces, QObject* parent, const QString& socketPath = {});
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

    /// The window that has the focus, as the placement host tells it. Empty when
    /// it has none.
    [[nodiscard]] QString focusedWindowId() const;
    /// Whether the last snapshot of the shell told the focus of its windows.
    [[nodiscard]] bool hasHostFocus() const;
    /// The one of `windowIds` that has the focus in the last snapshot of the
    /// shell, or empty.
    [[nodiscard]] QString hostFocusAmong(const QStringList& windowIds) const;
    /// The app, the title and the geometry by window id: what the placement host
    /// tells, with the overrides of the shell.
    [[nodiscard]] const QHash<QString, PlacementMapParser::WindowMeta>& windowMetadata() const;
    /// Supply or override metadata (`appId`, `title`, `iconName`) for one
    /// window, e.g. from compositor IPC or a desktop-entry lookup. Rebuilds
    /// every screen when the merged metadata changes.
    Q_INVOKABLE void setWindowMetadata(const QString& windowId, const QString& appId, const QString& title,
                                       const QString& iconName = QString());
    /// Supply or override only `iconName` for one window while preserving
    /// the `appId` and `title` of the placement host.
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
    /// coordinates). Keys omitted from a map leave the value of the placement host.
    ///
    /// The `focused` key of a map tells whether the window has the keyboard
    /// focus of the compositor. A screen with zones or with no mode shows this
    /// focus. When no map has the key, it shows the focus of the placement host.
    Q_INVOKABLE void setWindowMetadataSnapshot(const QVariantList& entries);
    /// Remove shell-supplied metadata overrides for `windowId`.
    Q_INVOKABLE void removeWindowMetadata(const QString& windowId);
    /// The windows that want attention.
    [[nodiscard]] const QSet<QString>& urgentWindows() const;
    /// The current activity id, or empty.
    [[nodiscard]] QString currentActivity() const;

Q_SIGNALS:
    void availableChanged();

private:
    // The screens read the tables, and send through the connection.
    friend class PlacementMapScreen;

    /// One monitor of screens.list().
    struct ScreenRow
    {
        QString screenId;
        QRect geometry;
        QRect workArea;
        qreal deviceScale = 0.0; // 0 when unknown
    };

    /// One window of placement.windows().
    struct WindowRow
    {
        QString windowId;
        QString appId;
        QString title;
        QString screenId;
        int desktop = 0; // From 1, and 0 for each desktop
        QList<int> desktops; // Of a window on some of the desktops
        QStringList zoneIds;
        bool floating = false;
        bool free = false; // On a desktop with zones, and in none of them
        bool urgent = false;
        quint64 order = 0; // Of its first appearance
        quint64 placed = 0; // Of its last new screen or zones: a higher one is more recent

        bool operator==(const WindowRow&) const = default;
    };

    /// The D-Bus methods of the actions, each assumed present until a call fails
    /// with UnknownMethod. Reset when the host comes back, since it may have been
    /// upgraded.
    struct Capabilities
    {
        bool focusColumnAt = true;
        bool scrollViewByPx = true;
        bool activateWindow = true;
        bool setWindowFloatingForScreen = true;
        bool moveWindowToDesktop = true;
        bool moveColumnTo = true;
        bool moveWindowToColumnAsTab = true;
        bool dropProxy = true;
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

    void hostReady();
    void hostLost();
    void readScreens();
    void readStates(bool readsAll);
    void readWindows();
    void readFocus();
    void setFocusedWindow(const QString& windowId);
    void changeWindows(const QJsonObject& change);
    /// Returns whether the row is another one.
    bool putWindow(const QJsonObject& window);
    /// The windows of a desktop, in the order of their appearance.
    [[nodiscard]] QList<WindowRow> windowsOn(const QString& screenId, int desktop) const;
    void updateScreens();
    void notifyMetadataChanged(const MetadataDiff& diff, const QString& singleWindowId = {});
    /// The `m_screens` key for a live (-1) or pinned screen.
    [[nodiscard]] static QString screenKey(const QString& screenName, int desktopIndex);
    /// Recompute `m_metadata[windowId]` from the table of the windows and the overrides.
    /// Reports which metadata fields changed.
    MetadataDiff updateMergedMetadata(const QString& windowId);
    /// Recompute all merged entries. Reports which metadata fields changed.
    MetadataDiff rebuildMergedMetadata();

    PlacementMapBus* m_bus = nullptr;
    Workspaces* m_workspaces = nullptr;
    // Keyed by screenKey(): the live screen under its name, the pinned
    // ones under name + desktop.
    QHash<QString, PlacementMapScreen*> m_screens;
    // By the name of the connector.
    QHash<QString, ScreenRow> m_screenRows;
    // The answer of assignments.states(), and whether one came since the host is ready.
    QJsonArray m_states;
    bool m_statesKnown = false;
    // The windows by id. Changes count only after the first answer of windows().
    QHash<QString, WindowRow> m_windows;
    bool m_windowsKnown = false;
    quint64 m_windowOrder = 0;
    QString m_focusedWindowId;
    QString m_activity;
    QSet<QString> m_urgent;
    // The labels of `m_windows` with the overrides of the shell.
    QHash<QString, PlacementMapParser::WindowMeta> m_metadata;
    QHash<QString, ExternalWindowMeta> m_externalMetadata;
    Capabilities m_caps;
    bool m_available = false;
    // The ids of the focused window in the last snapshot of the shell. Nothing
    // when the snapshot did not tell the focus.
    std::optional<QSet<QString>> m_hostFocus;
};

} // namespace PhosphorShell
