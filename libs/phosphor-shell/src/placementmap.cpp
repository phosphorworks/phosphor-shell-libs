// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/PlacementMap.h>

#include "placementmap_p.h"

#include <PhosphorShell/Workspaces.h>

#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QSize>

#include <algorithm>
#include <cmath>
#include <utility>

Q_LOGGING_CATEGORY(lcPlacementMap, "phosphorshell.placementmap")

namespace {
// Settle window for Scrolling.stripChanged wake-ups: long enough to fold a
// drag or auto-scroll step burst into one read, short enough to feel live.
constexpr int kStripRefetchSettleMs = 40;

[[nodiscard]] bool readFiniteDouble(const QVariant& value, double& out)
{
    if (value.isNull() || value.typeId() == QMetaType::Bool) {
        return false;
    }
    bool ok = false;
    out = value.toDouble(&ok);
    return ok && std::isfinite(out);
}

[[nodiscard]] std::optional<QRectF> parseFrameGeometryEntry(const QVariantMap& map)
{
    static const QString kFrameGeometry = QStringLiteral("frameGeometry");
    static const QString kFrameX = QStringLiteral("frameX");
    static const QString kFrameY = QStringLiteral("frameY");
    static const QString kFrameWidth = QStringLiteral("frameWidth");
    static const QString kFrameHeight = QStringLiteral("frameHeight");
    static const QString kX = QStringLiteral("x");
    static const QString kY = QStringLiteral("y");
    static const QString kWidth = QStringLiteral("width");
    static const QString kHeight = QStringLiteral("height");

    if (const QVariant value = map.value(kFrameGeometry); !value.isNull()) {
        QRectF rect;
        if (value.typeId() == QMetaType::QRectF) {
            rect = value.toRectF();
        } else if (value.typeId() == QMetaType::QRect) {
            rect = QRectF(value.toRect());
        } else if (value.typeId() == QMetaType::QVariantMap) {
            const QVariantMap rectMap = value.toMap();
            double x = 0.0;
            double y = 0.0;
            double w = 0.0;
            double h = 0.0;
            if (readFiniteDouble(rectMap.value(kX), x) && readFiniteDouble(rectMap.value(kY), y)
                && readFiniteDouble(rectMap.value(kWidth), w) && readFiniteDouble(rectMap.value(kHeight), h)) {
                rect = QRectF(x, y, w, h);
            }
        }
        return PhosphorShell::PlacementMapParser::isValidFrameGeometry(rect) ? std::optional<QRectF>(rect)
                                                                             : std::nullopt;
    }

    if (map.contains(kFrameX) && map.contains(kFrameY) && map.contains(kFrameWidth) && map.contains(kFrameHeight)) {
        double x = 0.0;
        double y = 0.0;
        double w = 0.0;
        double h = 0.0;
        if (readFiniteDouble(map.value(kFrameX), x) && readFiniteDouble(map.value(kFrameY), y)
            && readFiniteDouble(map.value(kFrameWidth), w) && readFiniteDouble(map.value(kFrameHeight), h)) {
            const QRectF rect(x, y, w, h);
            if (PhosphorShell::PlacementMapParser::isValidFrameGeometry(rect)) {
                return rect;
            }
        }
    }
    return std::nullopt;
}
} // namespace

namespace PhosphorShell {

using namespace PlacementMapParser;
using namespace PlacementMapIface;

// The bus, the call template and the verbs live in placementmap_p.h and
// placementmap_actions.cpp, and the per-mode daemon reads in
// placementmap_fetch.cpp; this file is the screen's data flow and the
// singleton's shared tables.

// =====================================================================
// PlacementMapScreen
// =====================================================================

PlacementMapScreen::PlacementMapScreen(const QString& screenName, PlacementMap* parent)
    : PlacementMapScreen(screenName, -1, parent)
{
}

PlacementMapScreen::PlacementMapScreen(const QString& screenName, int desktopIndex, PlacementMap* parent)
    : QObject(parent)
    , m_map(parent)
    , m_screenName(screenName)
    , m_pinnedDesktop(desktopIndex < 0 ? -1 : desktopIndex)
{
    m_coalesce.setSingleShot(true);
    m_coalesce.setInterval(0);
    connect(&m_coalesce, &QTimer::timeout, this, &PlacementMapScreen::publish);
    m_desktopRefetch.setSingleShot(true);
    m_desktopRefetch.setInterval(0);
    connect(&m_desktopRefetch, &QTimer::timeout, this, &PlacementMapScreen::fetchDesktopWindows);
    m_stripRefetch.setSingleShot(true);
    m_stripRefetch.setInterval(kStripRefetchSettleMs);
    connect(&m_stripRefetch, &QTimer::timeout, this, &PlacementMapScreen::fetchStrip);
    m_modeRefetch.setSingleShot(true);
    m_modeRefetch.setInterval(kStripRefetchSettleMs);
    connect(&m_modeRefetch, &QTimer::timeout, this, &PlacementMapScreen::refreshMode);

    if (Workspaces* ws = m_map->workspaces()) {
        connect(ws, &Workspaces::activeChanged, this, &PlacementMapScreen::desktopsChanged);
        connect(ws, &Workspaces::countChanged, this, &PlacementMapScreen::desktopsChanged);
    }
    if (m_map->isAvailable()) {
        reseed();
    }
    desktopsChanged();
}

PlacementMapScreen::~PlacementMapScreen()
{
    // Fire-and-forget: a proxy left behind would keep pointing the
    // compositor's drag at a miniature that is gone.
    unregisterDropProxy();
}

QString PlacementMapScreen::screenName() const
{
    return m_screenName;
}
QString PlacementMapScreen::screenId() const
{
    return m_screenId;
}
int PlacementMapScreen::mode() const
{
    return m_mode;
}
bool PlacementMapScreen::layoutsAvailable() const
{
    return m_state.layoutsAvailable;
}
qreal PlacementMapScreen::aspect() const
{
    return m_aspect;
}
QRect PlacementMapScreen::workArea() const
{
    return m_publishedWorkArea;
}
int PlacementMapScreen::stripExtentPx() const
{
    return m_stripExtentPx;
}
QVariantList PlacementMapScreen::cells() const
{
    return m_cells;
}
QVariantList PlacementMapScreen::windows() const
{
    return m_windows;
}
QVariantMap PlacementMapScreen::lens() const
{
    return m_lens;
}
int PlacementMapScreen::overflowLeft() const
{
    return m_overflowLeft;
}
int PlacementMapScreen::overflowRight() const
{
    return m_overflowRight;
}
int PlacementMapScreen::desktopCount() const
{
    return m_desktopCount;
}
int PlacementMapScreen::currentDesktop() const
{
    return m_currentDesktop;
}
bool PlacementMapScreen::isUrgent() const
{
    return m_urgent;
}

bool PlacementMapScreen::isOccupied() const
{
    return m_occupied;
}
QVariantList PlacementMapScreen::menuModel() const
{
    return m_menu;
}

void PlacementMapScreen::reseed()
{
    ++m_generation;
    m_modeKnown = false;
    m_source.clear();
    m_sourceWindows.clear();
    m_lastBatch.clear();
    m_sourceLens = QRectF();
    m_sourceOverflowLeft = 0;
    m_sourceOverflowRight = 0;
    m_sourceStripExtentPx = 0;
    // In-flight strip replies carry the old generation and are dropped, so
    // the read they would have finished has to be forgotten here.
    m_stripRefetch.stop();
    m_modeRefetch.stop();
    m_stripFetchInFlight = false;
    m_stripRefetchWanted = false;
    m_focusedWindowId.clear();
    m_focusFromDaemon = false;
    clearPinnedSource();
    // A restarted daemon has no proxy for us; the bar re-registers on its
    // next geometry pass.
    m_dropProxyJson.clear();
    resolveScreenId();
}

void PlacementMapScreen::serviceLost()
{
    ++m_generation;
    m_modeKnown = false;
    m_source.clear();
    m_sourceWindows.clear();
    m_lastBatch.clear();
    m_sourceLens = QRectF();
    m_sourceStripExtentPx = 0;
    m_stripRefetch.stop();
    m_modeRefetch.stop();
    m_stripFetchInFlight = false;
    m_stripRefetchWanted = false;
    // Same reset reseed() performs. Left out here, the strip keeps drawing
    // the overflow arrows of the strip the dead daemon last described.
    m_sourceOverflowLeft = 0;
    m_sourceOverflowRight = 0;
    m_focusedWindowId.clear();
    m_focusFromDaemon = false;
    clearPinnedSource();
    m_dropProxyJson.clear();
    setState(ScreenState());
    clearModeFault();
    setMenu({});
    rebuildFromSource();
}

void PlacementMapScreen::resolveScreenId()
{
    // The daemon keys screens by an EDID-based id; the bar only knows the
    // connector name. Screen.getScreenId accepts the connector.
    call<QString>(Iface::Screen, QStringLiteral("getScreenId"), {m_screenName}, [this](const QString& id) {
        if (id != m_screenId) {
            m_screenId = id;
            Q_EMIT screenIdChanged();
        }
        refreshGeometry();
        refreshMode();
        fetchFocus();
    });
}

void PlacementMapScreen::refreshGeometry()
{
    if (m_screenId.isEmpty()) {
        return;
    }
    // The screen origin, so workArea and cellRect() can be screen-local.
    call<QRect>(Iface::Screen, QStringLiteral("getScreenGeometry"), {m_screenId}, [this](const QRect& rect) {
        if (rect == m_screenGeometry) {
            return;
        }
        m_screenGeometry = rect;
        if (isPinned() && m_workArea.isEmpty() && (m_mode == Tiling || m_mode == Scrolling)) {
            rebuildFromSource();
        } else {
            schedulePublish();
        }
    });
    call<QRect>(Iface::Screen, QStringLiteral("getAvailableGeometry"), {m_screenId}, [this](const QRect& rect) {
        if (rect == m_workArea) {
            return;
        }
        m_workArea = rect;
        // A tiling batch is in screen pixels, so re-normalize it against the new
        // work area. Snapping layouts are relative already. Scrolling re-reads
        // its strip, and a pinned tiling or scrolling desktop re-normalizes any
        // supplied frame geometry against the new work area.
        if (m_mode == Tiling && !isPinned()) {
            applyTiles(m_lastBatch);
        } else if (isPinned() && (m_mode == Tiling || m_mode == Scrolling)) {
            rebuildFromSource();
        } else {
            fetchModeData();
        }
        schedulePublish();
    });
    fetchDeviceScale();
}

void PlacementMapScreen::fetchDeviceScale()
{
    // The output's logical scale as the daemon's geometry sensor sees it, for
    // a snapping layout that counts its fixed zones in device pixels. The
    // daemon's answer, not QScreen's: on Wayland QScreen reports the integer
    // buffer scale (2 for a 1.15 output).
    call<QString>(Iface::Screen, QStringLiteral("getScreenInfo"), {m_screenId}, [this](const QString& json) {
        const qreal scale =
            QJsonDocument::fromJson(json.toUtf8()).object().value(QLatin1String("devicePixelRatio")).toDouble(0.0);
        const qreal usable = (std::isfinite(scale) && scale > 0.0) ? scale : 0.0;
        if (qFuzzyCompare(1.0 + usable, 1.0 + m_deviceScale)) {
            return;
        }
        m_deviceScale = usable;
        // Only a snapping layout's cells depend on it.
        if (m_mode == Snapping) {
            fetchModeData();
        }
    });
}

void PlacementMapScreen::refreshMode()
{
    if (m_screenId.isEmpty()) {
        return;
    }
    if (isPinned()) {
        fetchPinnedMode();
        return;
    }
    call<QString>(Iface::LayoutRegistry, QStringLiteral("getScreenStates"), {}, [this](const QString& json) {
        m_modeKnown = true;
        setState(screenStateFor(json, m_screenId));
        fetchModeData();
    });
}

void PlacementMapScreen::screenStatesChanged()
{
    if (m_screenId.isEmpty() || isPinned()) {
        return;
    }
    call<QString>(Iface::LayoutRegistry, QStringLiteral("getScreenStates"), {}, [this](const QString& json) {
        // The signal is for all screens, and each count of tiled windows sends it.
        const ScreenState state = screenStateFor(json, m_screenId);
        const bool isFirst = !std::exchange(m_modeKnown, true);
        if (isFirst || state != m_state) {
            setState(state);
            fetchModeData();
        }
    });
}

void PlacementMapScreen::setState(const ScreenState& state)
{
    const bool layoutsChanged = state.layoutsAvailable != m_state.layoutsAvailable;
    const bool idsChanged = state.layoutId != m_state.layoutId || state.algorithmId != m_state.algorithmId
        || state.scrollingTemplateId != m_state.scrollingTemplateId;
    m_state = state;
    if (layoutsChanged)
        Q_EMIT layoutsAvailableChanged();
    setMode(state.mode);
    forgetOldModeFault();
    // A menu that is being shown re-reads so its `current` mark follows
    // the assignment; an empty menu is nobody's and stays empty.
    if (idsChanged && !m_menu.isEmpty()) {
        refreshMenu();
    }
}

void PlacementMapScreen::setMode(int mode)
{
    if (mode == m_mode) {
        return;
    }
    const auto hasFreeWindows = [](int value) {
        return value == Snapping || value == None;
    };
    // The windows of the desktop stay when only the zones come or go, so the map is not empty for a moment.
    const bool keepsWindows = hasFreeWindows(m_mode) && hasFreeWindows(mode) && m_knowsDesktopWindows
        && m_desktopOfWindows == wireDesktop() && m_activityOfWindows == m_map->currentActivity();
    m_mode = mode;
    if (!m_modeFault.isEmpty() && mode == m_refusedMode) {
        clearModeFault(); // The user turned the mode on in another way.
    }
    m_sourceWindows.clear();
    if (!keepsWindows) {
        forgetDesktopWindows();
    }
    // Drop proxies are active across snapping, tiling, and scrolling. Withdraw
    // when leaving placement modes altogether.
    if (mode < Snapping || mode > Scrolling) {
        unregisterDropProxy();
    }
    if (mode != Scrolling) {
        // A strip re-read armed for the mode just left must not land on this
        // one; an answer already in flight is dropped by applyStrip's guard.
        m_stripRefetch.stop();
        m_stripRefetchWanted = false;
    }
    m_changedSincePublish = true;
    Q_EMIT modeChanged();
    schedulePublish();
}

void PlacementMapScreen::focusedWindowChanged(const QString& windowId)
{
    const bool changed = !m_focusFromDaemon || windowId != m_focusedWindowId;
    m_focusFromDaemon = true;
    m_focusedWindowId = windowId;
    if (changed) {
        rebuildFromSource();
    }
}

QString PlacementMapScreen::effectiveFocusedWindowId() const
{
    if ((m_mode == Snapping || m_mode == None) && m_map->hasHostFocus()) {
        // Tiling.managedFocusedWindow is empty for a screen with no tiling, which no
        // tiling engine owns. That answer does not mean that no window has the focus.
        QStringList windowIds;
        const auto occupants = snappingOccupants();
        for (const auto& occupant : occupants) {
            windowIds.append(occupant.windowId);
        }
        return m_map->hostFocusAmong(windowIds + m_desktopWindowIds);
    }
    return m_focusFromDaemon ? m_focusedWindowId : m_map->focusedWindowId();
}

void PlacementMapScreen::tileBatchReceived(const QList<TileRect>& tiles)
{
    // Keep every batch that names this screen, even while another mode is
    // resolved: a mode switch to tiling then has something to draw.
    bool namesUs = false;
    for (const TileRect& t : tiles) {
        if (t.screenId == m_screenId) {
            namesUs = true;
            break;
        }
    }
    if (namesUs) {
        m_lastBatch = tiles;
    }
    applyTiles(m_lastBatch);
}

void PlacementMapScreen::tilingChanged()
{
    if (m_mode != Tiling) {
        return;
    }
    if (isPinned()) {
        // A retile on this screen may be a window arriving on or leaving
        // the pinned desktop; the desktop read is what settles it.
        fetchDesktopWindows();
    } else {
        fetchCurrentTiles();
    }
}

void PlacementMapScreen::stripChanged()
{
    // A wake-up, not a payload (see the signal's contract). The live arm
    // coalesces on the settle timer; the pinned arm re-reads on the next
    // event-loop turn, which folds a burst delivered in one turn.
    if (m_mode == Scrolling && !isPinned()) {
        m_stripRefetch.start();
        return;
    }
    if (isPinned()) {
        // A pinned snapping or tiling desktop cannot change from a strip step.
        if (m_mode == Scrolling) {
            m_desktopRefetch.start();
        }
        return;
    }
    // A context epoch change can mean the desktop switched onto a scrolling
    // context; the mode read is what settles it. Coalesced like the strip
    // read: PlacementMap fans a strip signal out to every map of that screen
    // id (its pinned-desktop maps included), so a drag step must not cost
    // each of them a mode round trip per step.
    m_modeRefetch.start();
}

void PlacementMapScreen::occupancyChanged()
{
    rebuildFromSource();
}

void PlacementMapScreen::desktopsChanged()
{
    Workspaces* ws = m_map->workspaces();
    const int count = ws ? ws->count() : 0;
    const int current = ws ? ws->activeIndex() - 1 : -1;
    bool changed = false;
    if (count != m_desktopCount) {
        m_desktopCount = count;
        m_changedSincePublish = true;
        Q_EMIT desktopCountChanged();
        changed = true;
    }
    if (current != m_currentDesktop) {
        m_currentDesktop = current;
        m_changedSincePublish = true;
        Q_EMIT currentDesktopChanged();
        changed = true;
        // Assignments resolve per desktop; the mode may differ over there.
        // A pinned screen's desktop never moves, so it has nothing to
        // re-read.
        if (m_map->isAvailable() && !m_screenId.isEmpty() && !isPinned()) {
            refreshMode();
        }
    }
    if (changed) {
        schedulePublish();
    }
}

void PlacementMapScreen::rebuildFromSource()
{
    if (isPinned() && (m_mode == Tiling || m_mode == Scrolling)) {
        rebuildPinnedSource();
    }
    m_resolved = m_source;
    // The engine's focus is the current desktop's; a pinned screen shows
    // no focus, and its snapping occupancy is its own desktop's read.
    const QString focused = isPinned() ? QString() : effectiveFocusedWindowId();
    switch (m_mode) {
    case Snapping:
        applyOccupancy(m_resolved, snappingOccupants(), focused);
        break;
    case Tiling:
        applyFocusByWindowId(m_resolved, focused);
        applyUrgency(m_resolved, m_map->urgentWindows());
        break;
    case Scrolling:
        // The strip model marks activeColumn focused itself, and the
        // visible-cut fallback carries no window id to match, so the
        // source focus stands either way.
        applyUrgency(m_resolved, m_map->urgentWindows());
        break;
    default:
        break;
    }
    // Labels: app id and title per window, fetched once per window and
    // shared across screens. Cells whose window has not answered yet are
    // published unlabeled and re-resolved when the answer lands.
    applyMetadata(m_resolved, m_map->windowMetadata());
    m_resolvedWindows = m_sourceWindows.isEmpty() ? m_resolved : m_sourceWindows;
    if (m_mode == Snapping || (m_mode == None && m_modeKnown)) {
        // With no mode, no window has a place.
        const auto occupants = m_mode == Snapping ? snappingOccupants() : QList<Occupant>();
        m_resolvedWindows.clear();
        QSet<QString> placed;
        for (const auto& occupant : occupants) {
            Cell window;
            for (const auto& cell : std::as_const(m_resolved)) {
                if (occupant.zoneIds.contains(cell.id)) {
                    window = cell;
                    break;
                }
            }
            window.id = occupant.windowId;
            window.windowId = occupant.windowId;
            window.zoneIds = occupant.zoneIds;
            window.occupied = true;
            window.focused = occupant.windowId == focused;
            m_resolvedWindows.append(window);
            placed.insert(occupant.windowId);
        }
        // A window in no zone is on no cell, and it is still a window of the desktop.
        for (const QString& windowId : std::as_const(m_desktopWindowIds)) {
            if (placed.contains(windowId)) {
                continue;
            }
            Cell window;
            window.id = windowId;
            window.windowId = windowId;
            window.occupied = true;
            window.focused = windowId == focused;
            m_resolvedWindows.append(window);
        }
    } else if (m_mode == Tiling) {
        applyFocusByWindowId(m_resolvedWindows, focused);
    }
    applyMetadata(m_resolvedWindows, m_map->windowMetadata());
    applyUrgency(m_resolvedWindows, m_map->urgentWindows());
    QSet<QString> referenced;
    const auto referencedCells = m_resolved + m_resolvedWindows;
    for (const Cell& cell : referencedCells) {
        if (!cell.windowId.isEmpty()) {
            referenced.insert(cell.windowId);
            m_map->requestMetadata(cell.windowId);
        }
    }
    m_map->noteReferencedWindows(this, referenced);
    schedulePublish();
}

void PlacementMapScreen::schedulePublish()
{
    m_coalesce.start();
}

void PlacementMapScreen::publish()
{
    bool anyChanged = std::exchange(m_changedSincePublish, false);
    const QVariantList cells = toVariantList(m_resolved);
    if (cells != m_cells) {
        m_cells = cells;
        Q_EMIT cellsChanged();
        anyChanged = true;
    }
    const QVariantList windows = toVariantList(m_resolvedWindows);
    if (windows != m_windows) {
        m_windows = windows;
        Q_EMIT windowsChanged();
        anyChanged = true;
    }
    const QVariantMap lens = m_mode == Scrolling ? lensToVariant(m_sourceLens, m_sourceVertical) : QVariantMap();
    if (lens != m_lens) {
        m_lens = lens;
        Q_EMIT lensChanged();
        anyChanged = true;
    }
    const int left = m_mode == Scrolling ? m_sourceOverflowLeft : 0;
    const int right = m_mode == Scrolling ? m_sourceOverflowRight : 0;
    if (left != m_overflowLeft || right != m_overflowRight) {
        m_overflowLeft = left;
        m_overflowRight = right;
        Q_EMIT overflowChanged();
        anyChanged = true;
    }
    const int extent = m_mode == Scrolling ? m_sourceStripExtentPx : 0;
    if (extent != m_stripExtentPx) {
        m_stripExtentPx = extent;
        Q_EMIT stripExtentChanged();
        anyChanged = true;
    }
    const QRect workArea = m_workArea.isEmpty() ? QRect() : m_workArea.translated(-m_screenGeometry.topLeft());
    if (workArea != m_publishedWorkArea) {
        m_publishedWorkArea = workArea;
        Q_EMIT workAreaChanged();
        anyChanged = true;
    }
    const qreal aspect = m_workArea.height() > 0 ? qreal(m_workArea.width()) / m_workArea.height() : 0.0;
    if (!qFuzzyCompare(aspect, m_aspect)) {
        m_aspect = aspect;
        Q_EMIT aspectChanged();
        anyChanged = true;
    }
    // A window in no zone is on no cell, and it can need attention too.
    const auto isUrgentCell = [](const Cell& c) {
        return c.urgent;
    };
    const bool urgent = std::any_of(m_resolved.cbegin(), m_resolved.cend(), isUrgentCell)
        || std::any_of(m_resolvedWindows.cbegin(), m_resolvedWindows.cend(), isUrgentCell);
    if (urgent != m_urgent) {
        m_urgent = urgent;
        Q_EMIT urgentChanged();
        anyChanged = true;
    }
    const bool occupied = m_pinnedHasWindow || !m_resolvedWindows.isEmpty();
    if (occupied != m_occupied) {
        m_occupied = occupied;
        Q_EMIT occupiedChanged();
        anyChanged = true;
    }
    if (anyChanged) {
        Q_EMIT changed();
    }
}

const Cell* PlacementMapScreen::cellById(const QString& id) const
{
    for (const Cell& c : m_resolved) {
        if (c.id == id) {
            return &c;
        }
    }
    for (const Cell& c : m_resolvedWindows) {
        if (c.id == id) {
            return &c;
        }
    }
    return nullptr;
}

QRect PlacementMapScreen::cellRect(const QString& id) const
{
    const Cell* cell = cellById(id);
    if (!cell || cell->offscreen || cell->rect.isEmpty() || m_publishedWorkArea.isEmpty()) {
        return QRect();
    }
    const QRect& area = m_publishedWorkArea;
    return QRect(qRound(area.x() + cell->rect.x() * area.width()), qRound(area.y() + cell->rect.y() * area.height()),
                 qRound(cell->rect.width() * area.width()), qRound(cell->rect.height() * area.height()));
}

QString PlacementMapScreen::focusedCellId() const
{
    for (const Cell& c : m_resolved) {
        if (c.focused) {
            return c.id;
        }
    }
    return QString();
}

// =====================================================================
// PlacementMap (singleton)
// =====================================================================

PlacementMap::PlacementMap(QObject* parent)
    : PlacementMap(nullptr, parent)
{
}

PlacementMap::PlacementMap(Workspaces* workspaces, QObject* parent)
    : QObject(parent)
    , m_bus(new PlacementMapBus(this))
    , m_watcher(new QDBusServiceWatcher(
          Name, QDBusConnection::sessionBus(),
          QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration, this))
    , m_workspaces(workspaces ? workspaces : new Workspaces(this))
{
    connect(m_watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        setAvailable(true);
    });
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        setAvailable(false);
    });

    connect(m_bus, &PlacementMapBus::layoutChanged, this, [this](const QString& screenId) {
        for (PlacementMapScreen* s : std::as_const(m_screens)) {
            if (s->screenId() == screenId || screenId.isEmpty()) {
                s->refreshMode();
            }
        }
    });
    connect(m_bus, &PlacementMapBus::windowStateChanged, this, [this](const PhosphorProtocol::WindowStateEntry& e) {
        applyWindowState(e.windowId, e.screenId, e.zoneIds.isEmpty() ? QStringList{e.zoneId} : e.zoneIds, e.isFloating);
        for (PlacementMapScreen* s : std::as_const(m_screens)) {
            s->windowStateChanged(e);
        }
    });
    connect(m_bus, &PlacementMapBus::screenStatesChanged, this, [this] {
        if (isAvailable()) {
            forEachScreen(&PlacementMapScreen::screenStatesChanged);
        }
    });
    connect(m_bus, &PlacementMapBus::windowMetadataChanged, this,
            [this](const QString& windowId, const QString& appId, const QString& title) {
                m_metadataPending.remove(windowId);
                auto it = m_dbusMetadata.find(windowId);
                if (it != m_dbusMetadata.end()) {
                    if (it->appId == appId && it->title == title) {
                        return;
                    }
                    it->appId = appId;
                    it->title = title;
                } else {
                    m_dbusMetadata.insert(windowId, WindowMeta{appId, title, {}});
                }
                notifyMetadataChanged(updateMergedMetadata(windowId), windowId);
            });
    connect(m_bus, &PlacementMapBus::windowUrgencyChanged, this, [this](const QString& windowId, bool urgent) {
        const bool was = m_urgent.contains(windowId);
        if (was == urgent) {
            return;
        }
        if (urgent) {
            m_urgent.insert(windowId);
        } else {
            m_urgent.remove(windowId);
        }
        forEachScreen(&PlacementMapScreen::occupancyChanged);
    });
    connect(m_bus, &PlacementMapBus::currentActivityChanged, this, [this](const QString& activityId) {
        if (m_activity == activityId) {
            return;
        }
        m_activity = activityId;
        // Assignments resolve per (screen, desktop, activity), so the mode can
        // differ in the activity we just switched to. Nothing else tells us:
        // screenLayoutChanged is emitted from onLayoutAssigned, which fires
        // when an assignment is WRITTEN, and switching activity writes none.
        // Recording the id without re-reading left the map drawing the
        // previous activity's mode. Same refresh the desktop switch does.
        if (!isAvailable()) {
            return;
        }
        for (PlacementMapScreen* s : std::as_const(m_screens)) {
            s->forgetOldModeFault();
            s->refreshMode();
        }
    });
    // Metadata for windows no screen draws any more is dropped once the
    // burst of rebuilds that dereferenced them has settled.
    m_prune.setSingleShot(true);
    m_prune.setInterval(0);
    connect(&m_prune, &QTimer::timeout, this, &PlacementMap::pruneMetadata);
    connect(m_bus, &PlacementMapBus::tileBatch, this, [this](const QList<TileRect>& tiles) {
        for (PlacementMapScreen* s : std::as_const(m_screens)) {
            s->tileBatchReceived(tiles);
        }
    });
    connect(m_bus, &PlacementMapBus::tilingChanged, this, [this](const QString& screenId) {
        for (PlacementMapScreen* s : std::as_const(m_screens)) {
            if (s->screenId() == screenId) {
                s->tilingChanged();
            }
        }
    });
    connect(m_bus, &PlacementMapBus::stripChanged, this, [this](const QString& screenId) {
        for (PlacementMapScreen* s : std::as_const(m_screens)) {
            if (s->screenId() == screenId) {
                s->stripChanged();
            }
        }
    });
    // A screen's geometry, work area or scale moved (the bus folds
    // Screen.availableGeometryChanged into this signal). The signal names an
    // EFFECTIVE id (a virtual screen on a subdivided output) while a map knows
    // its output's, and a change to one output can move the work area of
    // another, so every screen re-reads. These signals are rare, and the
    // re-read is a few async calls per screen.
    connect(m_bus, &PlacementMapBus::screenGeometryChanged, this, [this](const QString&) {
        if (!isAvailable()) {
            return;
        }
        forEachScreen(&PlacementMapScreen::refreshGeometry);
    });
    // The engine's own focus per screen (Tiling.focusedWindowChanged).
    connect(m_bus, &PlacementMapBus::focusedWindowChanged, this,
            [this](const QString& screenId, const QString& windowId) {
                for (PlacementMapScreen* s : std::as_const(m_screens)) {
                    if (s->screenId() == screenId) {
                        s->focusedWindowChanged(windowId);
                    }
                }
            });
    // Focus proxy for a daemon without focusedWindowChanged: the window it
    // asks the compositor to focus. It misses focus changes the user makes
    // with the pointer. A screen that has heard from the daemon ignores it.
    connect(m_bus, &PlacementMapBus::focusRequested, this, [this](const QString& windowId) {
        if (windowId == m_focusedWindowId) {
            return;
        }
        m_focusedWindowId = windowId;
        forEachScreen(&PlacementMapScreen::occupancyChanged);
    });

    setAvailable(QDBusConnection::sessionBus().interface()->isServiceRegistered(Name));
}

PlacementMap::~PlacementMap()
{
    // The screens have to die BEFORE this object's own members and before
    // ~QObject reaps the children. Every PlacementMapScreen destructor calls
    // unregisterDropProxy(), which reads m_caps and calls through m_bus — and
    // m_bus is built in the init list, so it is child index 0 and ~QObject
    // would delete it first, leaving those reads pointing at freed memory.
    // Only reachable with a proxy registered (snapping with the bar up), which
    // is why it has not shown up as a routine crash.
    for (PlacementMapScreen* screen : std::as_const(m_screens)) {
        delete screen;
    }
    m_screens.clear();
    // Keyed by raw PlacementMapScreen*, so it must not outlive them. The prune
    // timer cannot fire from inside a destructor, but unregisterDropProxy above
    // reaches D-Bus, and anything that ever spins an event loop there would
    // otherwise let pruneMetadata walk freed pointers.
    m_referenced.clear();
}

PlacementMap* PlacementMap::create(QQmlEngine* engine, QJSEngine* scriptEngine)
{
    Q_UNUSED(engine)
    Q_UNUSED(scriptEngine)
    return new PlacementMap();
}

PlacementMapScreen* PlacementMap::forScreen(const QString& screenName)
{
    const QString key = screenKey(screenName, -1);
    if (auto it = m_screens.find(key); it != m_screens.end()) {
        return it.value();
    }
    // Parented here and pinned to C++ ownership: a parentless QObject
    // handed back from a Q_INVOKABLE is collected by the QML engine.
    auto* screen = new PlacementMapScreen(screenName, this);
    QQmlEngine::setObjectOwnership(screen, QQmlEngine::CppOwnership);
    m_screens.insert(key, screen);
    return screen;
}

bool PlacementMap::isAvailable() const
{
    return m_available;
}

Workspaces* PlacementMap::workspaces() const
{
    return m_workspaces;
}

QHash<QString, QStringList> PlacementMap::occupancyForScreen(const QString& screenId) const
{
    QHash<QString, QStringList> out;
    for (auto it = m_occupancy.cbegin(); it != m_occupancy.cend(); ++it) {
        if (it.value().screenId == screenId) {
            out.insert(it.key(), it.value().zoneIds);
        }
    }
    return out;
}

QList<Occupant> PlacementMap::occupantsForScreen(const QString& screenId) const
{
    struct Ranked
    {
        quint64 seq;
        Occupant occupant;
    };
    QList<Ranked> ranked;
    for (auto it = m_occupancy.cbegin(); it != m_occupancy.cend(); ++it) {
        if (it.value().screenId == screenId) {
            ranked.append(Ranked{it.value().seq, Occupant{it.key(), it.value().zoneIds, m_urgent.contains(it.key())}});
        }
    }
    std::sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
        return a.seq < b.seq;
    });
    QList<Occupant> out;
    out.reserve(ranked.size());
    for (const Ranked& r : std::as_const(ranked)) {
        out.append(r.occupant);
    }
    return out;
}

QString PlacementMap::focusedWindowId() const
{
    return m_focusedWindowId;
}

bool PlacementMap::hasHostFocus() const
{
    return m_hostFocus.has_value();
}

QString PlacementMap::hostFocusAmong(const QStringList& windowIds) const
{
    if (!m_hostFocus) {
        return {};
    }
    for (const QString& windowId : windowIds) {
        // The daemon keeps the first `appId|instance` of a window. The app id can change after that, and the host then
        // has the new one, so the instance alone also names the window.
        if (m_hostFocus->contains(windowId)
            || m_hostFocus->contains(windowId.mid(windowId.indexOf(QLatin1Char('|')) + 1))) {
            return windowId;
        }
    }
    return {};
}

const QHash<QString, WindowMeta>& PlacementMap::windowMetadata() const
{
    return m_metadata;
}

void PlacementMap::setWindowMetadata(const QString& windowId, const QString& appId, const QString& title,
                                     const QString& iconName)
{
    if (windowId.isEmpty()) {
        return;
    }
    ExternalWindowMeta& ext = m_externalMetadata[windowId];
    ext.appId = appId;
    ext.title = title;
    if (!iconName.isEmpty()) {
        ext.iconName = iconName;
    } else {
        ext.iconName.reset();
    }
    notifyMetadataChanged(updateMergedMetadata(windowId), windowId);
}

void PlacementMap::setWindowIconName(const QString& windowId, const QString& iconName)
{
    if (windowId.isEmpty()) {
        return;
    }
    if (iconName.isEmpty()) {
        auto it = m_externalMetadata.find(windowId);
        if (it == m_externalMetadata.end() || !it->iconName.has_value()) {
            return;
        }
        it->iconName.reset();
        if (!it->appId.has_value() && !it->title.has_value() && !it->frameGeometry.has_value()) {
            m_externalMetadata.erase(it);
        }
    } else {
        m_externalMetadata[windowId].iconName = iconName;
    }
    notifyMetadataChanged(updateMergedMetadata(windowId), windowId);
}

void PlacementMap::setWindowFrameGeometry(const QString& windowId, const QRectF& frameGeometry)
{
    if (windowId.isEmpty()) {
        return;
    }
    if (!isValidFrameGeometry(frameGeometry)) {
        auto it = m_externalMetadata.find(windowId);
        if (it == m_externalMetadata.end() || !it->frameGeometry.has_value()) {
            return;
        }
        it->frameGeometry.reset();
        if (!it->appId.has_value() && !it->title.has_value() && !it->iconName.has_value()) {
            m_externalMetadata.erase(it);
        }
    } else {
        m_externalMetadata[windowId].frameGeometry = frameGeometry;
    }
    notifyMetadataChanged(updateMergedMetadata(windowId), windowId);
}

void PlacementMap::clearWindowFrameGeometries()
{
    bool changed = false;
    for (auto it = m_externalMetadata.begin(); it != m_externalMetadata.end();) {
        if (!it->frameGeometry.has_value()) {
            ++it;
            continue;
        }
        changed = true;
        it->frameGeometry.reset();
        if (!it->appId.has_value() && !it->title.has_value() && !it->iconName.has_value()) {
            it = m_externalMetadata.erase(it);
        } else {
            ++it;
        }
    }
    if (changed) {
        notifyMetadataChanged(rebuildMergedMetadata());
    }
}

void PlacementMap::setWindowMetadataSnapshot(const QVariantList& entries)
{
    static const QString kWindowId = QStringLiteral("windowId");
    static const QString kAppId = QStringLiteral("appId");
    static const QString kTitle = QStringLiteral("title");
    static const QString kIconName = QStringLiteral("iconName");

    static const QString kFocused = QStringLiteral("focused");

    QHash<QString, ExternalWindowMeta> next;
    next.reserve(entries.size());
    std::optional<QSet<QString>> focus;
    for (const QVariant& item : entries) {
        const QVariantMap map = item.toMap();
        const QString windowId = map.value(kWindowId).toString();
        if (windowId.isEmpty()) {
            continue;
        }
        if (const auto focused = map.constFind(kFocused); focused != map.cend()) {
            if (!focus) {
                focus.emplace();
            }
            if (focused->toBool()) {
                focus->insert(windowId);
            }
        }
        ExternalWindowMeta ext;
        if (map.contains(kAppId)) {
            ext.appId = map.value(kAppId).toString();
        }
        if (map.contains(kTitle)) {
            ext.title = map.value(kTitle).toString();
        }
        if (map.contains(kIconName)) {
            ext.iconName = map.value(kIconName).toString();
        }
        ext.frameGeometry = parseFrameGeometryEntry(map);
        if (ext.appId.has_value() || ext.title.has_value() || ext.iconName.has_value()
            || ext.frameGeometry.has_value()) {
            next.insert(windowId, std::move(ext));
        }
    }
    m_externalMetadata = std::move(next);
    const bool focusChanged = focus != m_hostFocus;
    m_hostFocus = std::move(focus);
    MetadataDiff diff = rebuildMergedMetadata();
    diff.labelsChanged = diff.labelsChanged || focusChanged;
    notifyMetadataChanged(diff);
}

void PlacementMap::removeWindowMetadata(const QString& windowId)
{
    if (windowId.isEmpty() || m_externalMetadata.remove(windowId) == 0) {
        return;
    }
    notifyMetadataChanged(updateMergedMetadata(windowId), windowId);
}

void PlacementMap::notifyMetadataChanged(const MetadataDiff& diff, const QString& singleWindowId)
{
    if (diff.labelsChanged) {
        forEachScreen(&PlacementMapScreen::occupancyChanged);
        return;
    }
    if (!diff.frameGeometryChanged) {
        return;
    }
    for (PlacementMapScreen* s : std::as_const(m_screens)) {
        if (!s->usesPinnedFrameGeometry()) {
            continue;
        }
        if (!singleWindowId.isEmpty() && !s->hasPinnedWindow(singleWindowId)) {
            continue;
        }
        s->occupancyChanged();
    }
}

PlacementMap::MetadataDiff PlacementMap::updateMergedMetadata(const QString& windowId)
{
    const auto dbusIt = m_dbusMetadata.constFind(windowId);
    const auto extIt = m_externalMetadata.constFind(windowId);
    if (dbusIt == m_dbusMetadata.cend() && extIt == m_externalMetadata.cend()) {
        const auto prev = m_metadata.find(windowId);
        if (prev == m_metadata.end()) {
            return {};
        }
        const MetadataDiff diff{
            !prev->appId.isEmpty() || !prev->title.isEmpty() || !prev->iconName.isEmpty(),
            !prev->frameGeometry.isNull(),
        };
        m_metadata.erase(prev);
        return diff;
    }
    WindowMeta merged = (dbusIt != m_dbusMetadata.cend()) ? *dbusIt : WindowMeta{};
    if (extIt != m_externalMetadata.cend()) {
        if (extIt->appId.has_value()) {
            merged.appId = *extIt->appId;
        }
        if (extIt->title.has_value()) {
            merged.title = *extIt->title;
        }
        if (extIt->iconName.has_value()) {
            merged.iconName = *extIt->iconName;
        }
        if (extIt->frameGeometry.has_value()) {
            merged.frameGeometry = *extIt->frameGeometry;
        }
    }
    const auto prev = m_metadata.constFind(windowId);
    if (prev == m_metadata.cend()) {
        const MetadataDiff diff{
            !merged.appId.isEmpty() || !merged.title.isEmpty() || !merged.iconName.isEmpty(),
            !merged.frameGeometry.isNull(),
        };
        m_metadata.insert(windowId, std::move(merged));
        return diff;
    }
    const MetadataDiff diff{
        prev->appId != merged.appId || prev->title != merged.title || prev->iconName != merged.iconName,
        prev->frameGeometry != merged.frameGeometry,
    };
    if (diff.labelsChanged || diff.frameGeometryChanged) {
        m_metadata.insert(windowId, std::move(merged));
    }
    return diff;
}

PlacementMap::MetadataDiff PlacementMap::rebuildMergedMetadata()
{
    QHash<QString, WindowMeta> next;
    next.reserve(m_dbusMetadata.size() + m_externalMetadata.size());
    for (auto it = m_dbusMetadata.cbegin(); it != m_dbusMetadata.cend(); ++it) {
        next.insert(it.key(), it.value());
    }
    for (auto it = m_externalMetadata.cbegin(); it != m_externalMetadata.cend(); ++it) {
        WindowMeta& merged = next[it.key()];
        if (it->appId.has_value()) {
            merged.appId = *it->appId;
        }
        if (it->title.has_value()) {
            merged.title = *it->title;
        }
        if (it->iconName.has_value()) {
            merged.iconName = *it->iconName;
        }
        if (it->frameGeometry.has_value()) {
            merged.frameGeometry = *it->frameGeometry;
        }
    }
    MetadataDiff diff;
    for (auto it = next.cbegin(); it != next.cend(); ++it) {
        const auto cur = m_metadata.constFind(it.key());
        if (cur == m_metadata.cend()) {
            if (!it->appId.isEmpty() || !it->title.isEmpty() || !it->iconName.isEmpty()) {
                diff.labelsChanged = true;
            }
            if (!it->frameGeometry.isNull()) {
                diff.frameGeometryChanged = true;
            }
        } else {
            if (cur->appId != it->appId || cur->title != it->title || cur->iconName != it->iconName) {
                diff.labelsChanged = true;
            }
            if (cur->frameGeometry != it->frameGeometry) {
                diff.frameGeometryChanged = true;
            }
        }
        if (diff.labelsChanged && diff.frameGeometryChanged) {
            break;
        }
    }
    if (!diff.labelsChanged || !diff.frameGeometryChanged) {
        for (auto it = m_metadata.cbegin(); it != m_metadata.cend(); ++it) {
            if (next.contains(it.key())) {
                continue;
            }
            if (!it->appId.isEmpty() || !it->title.isEmpty() || !it->iconName.isEmpty()) {
                diff.labelsChanged = true;
            }
            if (!it->frameGeometry.isNull()) {
                diff.frameGeometryChanged = true;
            }
            if (diff.labelsChanged && diff.frameGeometryChanged) {
                break;
            }
        }
    }
    m_metadata = std::move(next);
    return diff;
}

const QSet<QString>& PlacementMap::urgentWindows() const
{
    return m_urgent;
}

QString PlacementMap::currentActivity() const
{
    return m_activity;
}

void PlacementMap::setAvailable(bool available)
{
    if (available == m_available) {
        return;
    }
    ++m_availabilityGeneration;
    m_available = available;
    Q_EMIT availableChanged();
    if (available) {
        // A restarted daemon may be a newer one: probe every surface again.
        m_caps = Capabilities();
        m_dbusMetadata.clear();
        m_metadataPending.clear();
        rebuildMergedMetadata();
        m_urgent.clear();
        seedWindowStates();
        seedUrgentWindows();
        seedActivity();
        forEachScreen(&PlacementMapScreen::reseed);
    } else {
        m_occupancy.clear();
        m_focusedWindowId.clear();
        m_activity.clear();
        m_dbusMetadata.clear();
        m_metadataPending.clear();
        rebuildMergedMetadata();
        m_urgent.clear();
        forEachScreen(&PlacementMapScreen::serviceLost);
    }
}

void PlacementMap::seedUrgentWindows()
{
    if (!m_caps.urgentWindows) {
        return;
    }
    auto* watcher =
        new QDBusPendingCallWatcher(m_bus->call(Iface::WindowTracking, QStringLiteral("getUrgentWindows"), {}), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        QDBusPendingReply<QStringList> reply = *w;
        if (reply.isError()) {
            // Older daemon: urgency never fires.
            latchUnknownMethod(m_caps.urgentWindows, reply.error());
            return;
        }
        const QStringList ids = reply.value();
        QSet<QString> urgent(ids.cbegin(), ids.cend());
        urgent.remove(QString());
        if (urgent == m_urgent) {
            return;
        }
        m_urgent = urgent;
        forEachScreen(&PlacementMapScreen::occupancyChanged);
    });
}

void PlacementMap::seedActivity()
{
    auto* watcher =
        new QDBusPendingCallWatcher(m_bus->call(Iface::LayoutRegistry, QStringLiteral("getCurrentActivity"), {}), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        QDBusPendingReply<QString> reply = *w;
        if (reply.isError()) {
            qCDebug(lcPlacementMap) << "getCurrentActivity:" << reply.error().message();
            return;
        }
        m_activity = reply.value();
    });
}

void PlacementMap::requestMetadata(const QString& windowId)
{
    if (!m_available || !m_caps.windowMetadata || windowId.isEmpty() || m_dbusMetadata.contains(windowId)
        || m_metadataPending.contains(windowId)) {
        return;
    }
    const quint64 gen = m_availabilityGeneration;
    m_metadataPending.insert(windowId);
    auto* watcher = new QDBusPendingCallWatcher(
        m_bus->call(Iface::WindowTracking, QStringLiteral("getWindowMetadata"), {windowId}), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, windowId, gen](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (gen != m_availabilityGeneration || !m_available || !m_metadataPending.remove(windowId)) {
            return;
        }
        // (appId, title), plus an optional iconName if a later daemon appends it.
        const QDBusMessage msg = w->reply();
        if (msg.type() == QDBusMessage::ErrorMessage) {
            // Older daemon: cells stay unlabeled, and nothing is asked again.
            latchUnknownMethod(m_caps.windowMetadata, QDBusError(msg));
            return;
        }
        const QVariantList args = msg.arguments();
        if (args.size() < 2) {
            return;
        }
        const QString appId = args.at(0).toString();
        const QString title = args.at(1).toString();
        const QString iconName = args.size() >= 3 ? args.at(2).toString() : QString();
        m_dbusMetadata.insert(windowId, WindowMeta{appId, title, iconName});
        notifyMetadataChanged(updateMergedMetadata(windowId), windowId);
    });
}

void PlacementMap::noteReferencedWindows(PlacementMapScreen* screen, const QSet<QString>& windowIds)
{
    m_referenced.insert(screen, windowIds);
    m_prune.start();
}

void PlacementMap::pruneMetadata()
{
    // Liveness is pointer identity against the screens the map owns, not a
    // key rebuilt by dereferencing the entry. Rebuilding it has to read
    // through the key to ask whether the key is safe to read, and it silently
    // drops a screen whose name or pin no longer hashes to the slot it was
    // inserted under — which would prune the metadata of live windows.
    const QSet<PlacementMapScreen*> live(m_screens.cbegin(), m_screens.cend());
    QSet<QString> keep;
    for (auto it = m_referenced.begin(); it != m_referenced.end();) {
        if (!live.contains(it.key())) {
            it = m_referenced.erase(it);
            continue;
        }
        keep.unite(it.value());
        ++it;
    }
    for (auto it = m_occupancy.cbegin(); it != m_occupancy.cend(); ++it) {
        keep.insert(it.key());
    }
    for (auto it = m_dbusMetadata.begin(); it != m_dbusMetadata.end();) {
        if (keep.contains(it.key())) {
            ++it;
        } else {
            const QString removedId = it.key();
            it = m_dbusMetadata.erase(it);
            updateMergedMetadata(removedId);
        }
    }
}

void PlacementMap::seedWindowStates()
{
    auto* watcher =
        new QDBusPendingCallWatcher(m_bus->call(Iface::WindowTracking, QStringLiteral("getAllWindowStates"), {}), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        QDBusPendingReply<PhosphorProtocol::WindowStateList> reply = *w;
        if (reply.isError()) {
            qCDebug(lcPlacementMap) << "getAllWindowStates:" << reply.error().message();
            return;
        }
        m_occupancy.clear();
        const auto states = reply.value();
        for (const auto& e : states) {
            if (!e.validationError().isEmpty()) {
                continue;
            }
            applyWindowState(e.windowId, e.screenId, e.zoneIds.isEmpty() ? QStringList{e.zoneId} : e.zoneIds,
                             e.isFloating);
        }
        forEachScreen(&PlacementMapScreen::windowStatesChanged);
    });
}

void PlacementMap::applyWindowState(const QString& windowId, const QString& screenId, const QStringList& zoneIds,
                                    bool floating)
{
    QStringList zones;
    for (const QString& z : zoneIds) {
        if (!z.isEmpty()) {
            zones.append(z);
        }
    }
    // Float is per-mode state and the map is the engine's view: a floating
    // window occupies nothing.
    if (floating || zones.isEmpty()) {
        m_occupancy.remove(windowId);
        return;
    }
    // The latest state change ranks topmost in its zone (the
    // label is the topmost window's).
    m_occupancy.insert(windowId, WindowOccupancy{screenId, zones, ++m_occupancySeq});
}

void PlacementMap::forEachScreen(void (PlacementMapScreen::*fn)())
{
    for (PlacementMapScreen* s : std::as_const(m_screens)) {
        (s->*fn)();
    }
}

} // namespace PhosphorShell
