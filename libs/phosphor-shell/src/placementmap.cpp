// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/PlacementMap.h>

#include "placementmap_p.h"

#include <PhosphorShell/Workspaces.h>

#include <PhosphorIpc/IpcRouter.h>

#include <QJsonObject>
#include <QQmlEngine>
#include <QSize>

#include <algorithm>
#include <cmath>
#include <utility>

Q_LOGGING_CATEGORY(lcPlacementMap, "phosphorshell.placementmap")

namespace {
// Settle window for the wake-ups of strip.changed: long enough to fold a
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

// The connection is in placementmap_p.h, the verbs are in
// placementmap_actions.cpp, and the reads for each mode are in
// placementmap_fetch.cpp, with the tables of the singleton. This file is the
// screen's data flow and the metadata.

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
    m_stripRefetch.setSingleShot(true);
    m_stripRefetch.setInterval(kStripRefetchSettleMs);
    connect(&m_stripRefetch, &QTimer::timeout, this, &PlacementMapScreen::fetchStrip);
    if (Workspaces* ws = m_map->workspaces()) {
        connect(ws, &Workspaces::activeChanged, this, &PlacementMapScreen::desktopsChanged);
        connect(ws, &Workspaces::countChanged, this, &PlacementMapScreen::desktopsChanged);
    }
    desktopsChanged();
    if (m_map->isAvailable()) {
        screensChanged();
    }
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
QString PlacementMapScreen::modeId() const
{
    return m_modeId;
}
QVariantList PlacementMapScreen::availableModes() const
{
    return m_map ? m_map->availableModes() : QVariantList();
}
bool PlacementMapScreen::modesKnown() const
{
    return m_map && m_map->modesKnown();
}
QVariantMap PlacementMapScreen::modeDescriptor() const
{
    return m_modeDescriptor;
}
QVariantMap PlacementMapScreen::modeDescriptorFor(const QString& modeId) const
{
    return m_map ? m_map->modeDescriptor(modeId) : QVariantMap();
}
bool PlacementMapScreen::isCustomMode() const
{
    return !m_modeId.isEmpty() && m_mode == None;
}
bool PlacementMapScreen::supportsDropProxy() const
{
    if (isPinned() || m_modeId.isEmpty()) {
        return false;
    }
    return m_modeDescriptor.value(QLatin1String("dragModel")).toString() != QLatin1String("none");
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

void PlacementMapScreen::clearSource()
{
    ++m_generation;
    ++m_menuGeneration;
    m_source.clear();
    m_sourceWindows.clear();
    m_tiles.clear();
    m_layout = QJsonObject();
    m_layoutId.clear();
    m_sourceLens = QRectF();
    m_sourceOverflowLeft = 0;
    m_sourceOverflowRight = 0;
    m_sourceStripExtentPx = 0;
    // The answer to a read of the strip is dropped now, so it cannot end the read.
    m_stripRefetch.stop();
    m_stripFetchInFlight = false;
    m_stripRefetchWanted = false;
    m_focusedWindowId.clear();
}

void PlacementMapScreen::hostLost(bool availableChanged)
{
    clearSource();
    m_modeKnown = false;
    // A restarted host has no proxy for us. The bar registers again on its next geometry pass.
    m_dropProxy = QJsonObject();
    setState(ScreenState());
    updateModeDescriptor();
    if (availableChanged) {
        Q_EMIT availableModesChanged();
    }
    clearModeFault();
    setMenu({});
    rebuildFromSource();
}

void PlacementMapScreen::refreshGeometry()
{
    m_map->readScreens();
}

void PlacementMapScreen::screensChanged()
{
    const auto found = m_map->m_screenRows.constFind(m_screenName);
    if (found == m_map->m_screenRows.cend()) {
        return;
    }
    const PlacementMap::ScreenRow& row = *found;
    const bool isNewScreen = row.screenId != m_screenId;
    bool hadOtherId = false;
    if (isNewScreen) {
        // An answer for the old id is not for this screen, and the host has the drop proxy under that id.
        const QJsonObject proxy = m_dropProxy;
        unregisterDropProxy();
        clearSource();
        hadOtherId = !m_screenId.isEmpty();
        m_screenId = row.screenId;
        if (!proxy.isEmpty()) {
            sendDropProxy(proxy);
        }
        Q_EMIT screenIdChanged();
    }
    const bool areaChanged = row.workArea != m_workArea;
    const bool originChanged = row.geometry != m_screenGeometry;
    const bool scaleChanged = !qFuzzyCompare(1.0 + row.deviceScale, 1.0 + m_deviceScale);
    m_workArea = row.workArea;
    m_screenGeometry = row.geometry;
    m_deviceScale = row.deviceScale;
    if (hadOtherId && !isPinned()) {
        // The states can be older than the id. Until the new ones are here, the mode stays.
        m_modeKnown = false;
        m_map->readStates(false);
    } else if (isNewScreen) {
        if (m_map->m_statesKnown) {
            statesChanged(true);
        }
    } else if (m_mode == Snapping) {
        // Zones of a fixed size are in parts of the work area on the map.
        if (areaChanged || scaleChanged) {
            applyLayout();
        }
    } else if (usesPinnedFrameGeometry()) {
        if (areaChanged || originChanged) {
            rebuildFromSource();
        }
    } else if (areaChanged && !m_modeId.isEmpty() && m_mode != Snapping && m_mode != Scrolling) {
        applyTiles();
    } else if (areaChanged && m_mode == Scrolling) {
        stripChanged();
    }
    schedulePublish();
}

ScreenState PlacementMapScreen::effectiveScreenState() const
{
    ScreenState state = screenStateFor(m_map->m_states, m_screenId);
    if (m_map->modesKnown()) {
        if (m_map->m_availableModes.isEmpty()) {
            state.modeId.clear();
            state.mode = None;
        } else {
            if (const auto active = m_map->activeModeForScreen(m_screenId); active.has_value()) {
                state.modeId = *active;
                state.mode = legacyModeFromId(state.modeId);
            }
            if (!state.modeId.isEmpty() && !m_map->m_modeDescriptors.contains(state.modeId)) {
                state.modeId.clear();
                state.mode = None;
            }
        }
    }
    return state;
}

void PlacementMapScreen::statesChanged(bool readsAll)
{
    if (m_screenId.isEmpty()) {
        return;
    }
    if (readsAll) {
        ++m_layoutChanges;
    }
    if (isPinned()) {
        fetchPinnedMode();
        return;
    }
    const ScreenState state = effectiveScreenState();
    const bool isFirst = !std::exchange(m_modeKnown, true);
    if (readsAll || isFirst || state != m_state) {
        setState(state);
        fetchModeData();
    }
}

void PlacementMapScreen::modesUpdated(bool availableChanged)
{
    if (availableChanged) {
        Q_EMIT availableModesChanged();
    }
    updateModeDescriptor();
    if (m_screenId.isEmpty() || !m_map->m_statesKnown) {
        return;
    }
    if (isPinned()) {
        fetchPinnedMode();
        return;
    }
    const ScreenState state = effectiveScreenState();
    const bool isFirst = !std::exchange(m_modeKnown, true);
    if (isFirst || state != m_state) {
        setState(state);
        fetchModeData();
    }
}

void PlacementMapScreen::modeStateChanged(const QString& modeId)
{
    Q_UNUSED(modeId)
    if (isPinned() || m_screenId.isEmpty() || !m_map->m_statesKnown) {
        return;
    }
    const ScreenState state = effectiveScreenState();
    const bool isFirst = !std::exchange(m_modeKnown, true);
    if (isFirst || state != m_state) {
        setState(state);
        fetchModeData();
    } else if (isCustomMode()) {
        fetchTiles();
        if (m_isMenuInUse) {
            refreshMenu();
        }
    }
}

void PlacementMapScreen::updateModeDescriptor()
{
    const QVariantMap next = m_modeId.isEmpty() || !m_map ? QVariantMap() : m_map->modeDescriptor(m_modeId);
    if (next == m_modeDescriptor) {
        return;
    }
    m_modeDescriptor = next;
    if (!supportsDropProxy()) {
        unregisterDropProxy();
    }
    Q_EMIT modeDescriptorChanged();
}

void PlacementMapScreen::setState(const ScreenState& state)
{
    const bool layoutsChanged = state.layoutsAvailable != m_state.layoutsAvailable;
    const bool algorithmChanged =
        state.algorithmId != m_state.algorithmId || state.activeAlgorithmId != m_state.activeAlgorithmId;
    const bool idsChanged = algorithmChanged || state.layoutId != m_state.layoutId
        || state.scrollingTemplateId != m_state.scrollingTemplateId;
    const QString nextModeId = !state.modeId.isEmpty() ? canonicalModeId(state.modeId) : modeIdFromLegacy(state.mode);
    const int nextMode = legacyModeFromId(nextModeId);
    const bool modeChanged = nextModeId != m_modeId || nextMode != m_mode;
    // Without a layout, the desktop has the refused mode all the same. The reason goes with another mode or algorithm.
    const bool tiles = nextMode == Tiling && !state.activeAlgorithmId.isEmpty();
    if (m_modeFault == PlacementMapWire::NoLayoutForMode
        && (tiles || (modeChanged ? nextModeId != m_refusedModeId : algorithmChanged))) {
        setModeFault(QString(), QString());
    }
    m_state = state;
    m_state.modeId = nextModeId;
    m_state.mode = nextMode;
    if (layoutsChanged)
        Q_EMIT layoutsAvailableChanged();
    setMode(nextModeId);
    forgetOldModeFault();
    // A menu that somebody asked for re-reads so its `current` mark follows
    // the assignment. Another mode has other choices, and "off" has none.
    if ((modeChanged || idsChanged) && m_isMenuInUse) {
        refreshMenu();
    }
}

void PlacementMapScreen::setMode(const QString& modeId)
{
    const QString canonical = canonicalModeId(modeId);
    const int legacy = legacyModeFromId(canonical);
    if (canonical == m_modeId && legacy == m_mode) {
        updateModeDescriptor();
        return;
    }
    m_modeId = canonical;
    m_mode = legacy;
    if (!m_modeFault.isEmpty() && m_modeFault != PlacementMapWire::NoLayoutForMode && canonical == m_refusedModeId) {
        // The user turned the mode on in another way. The answer to a choice that still runs counts.
        setModeFault(QString(), QString());
    }
    m_sourceWindows.clear();
    m_focusedWindowId.clear();
    updateModeDescriptor();
    // Drop proxies are active across placement modes unless the mode opts out (`dragModel == "none"`).
    // Withdraw when leaving placement modes altogether.
    if (!supportsDropProxy()) {
        unregisterDropProxy();
    }
    if (m_mode != Scrolling) {
        // A strip re-read armed for the mode just left must not land on this
        // one; an answer already in flight is dropped by applyStrip's guard.
        m_stripRefetch.stop();
        m_stripRefetchWanted = false;
    }
    m_changedSincePublish = true;
    Q_EMIT modeChanged();
    schedulePublish();
}

QString PlacementMapScreen::effectiveFocusedWindowId() const
{
    if (m_mode == Tiling || m_mode == Scrolling) {
        return m_focusedWindowId;
    }
    if (isCustomMode() && !m_focusedWindowId.isEmpty()) {
        return m_focusedWindowId;
    }
    if (!m_map->hasHostFocus()) {
        return m_map->focusedWindowId();
    }
    QStringList windowIds;
    const auto windows = m_map->windowsOn(m_screenId, wireDesktop());
    for (const auto& window : windows) {
        windowIds.append(window.windowId);
    }
    return m_map->hostFocusAmong(windowIds);
}

void PlacementMapScreen::layoutsChanged(const QStringList& layoutIds)
{
    // The screen can come back to the layout from another mode.
    if (layoutIds.contains(m_layoutId) || layoutIds.contains(m_state.layoutId)) {
        ++m_layoutChanges;
    }
    if (m_mode == Snapping && layoutIds.contains(m_state.layoutId)) {
        fetchLayout();
    }
}

void PlacementMapScreen::tilesChanged()
{
    if (!m_modeId.isEmpty() && m_mode != Snapping && m_mode != Scrolling && !isPinned()) {
        fetchTiles();
    }
}

void PlacementMapScreen::stripChanged()
{
    if (m_mode == Scrolling && !isPinned()) {
        m_stripRefetch.start();
    }
}

void PlacementMapScreen::windowsUpdated()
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
        // Without a desktop from the host, the row of the workspaces tells the desktop of the windows.
        if (!isPinned() && m_state.virtualDesktop <= 0) {
            rebuildFromSource();
        }
    }
    if (changed) {
        schedulePublish();
    }
}

void PlacementMapScreen::rebuildFromSource()
{
    if (usesPinnedFrameGeometry()) {
        rebuildPinnedSource();
    }
    const auto windows = m_modeKnown ? m_map->windowsOn(m_screenId, wireDesktop()) : QList<PlacementMap::WindowRow>();
    // The live map in tiling and scrolling has its windows from the tiles or the strip. On another desktop, a window
    // that floats counts too, and one in no zone is not of a desktop that tiles or scrolls.
    m_hasWindow = isPinned() && std::ranges::any_of(windows, [this](const PlacementMap::WindowRow& window) {
                      return !window.free || !usesPinnedFrameGeometry();
                  });
    // The windows in a zone. The last one that came is on top.
    QList<Occupant> occupants;
    if (m_mode == Snapping) {
        QList<PlacementMap::WindowRow> placed = windows;
        placed.removeIf([](const PlacementMap::WindowRow& window) {
            return window.floating || window.zoneIds.isEmpty();
        });
        std::ranges::stable_sort(placed, {}, &PlacementMap::WindowRow::placed);
        for (const auto& window : std::as_const(placed)) {
            occupants.append(Occupant{window.windowId, window.zoneIds, window.urgent});
        }
    }
    m_resolved = m_source;
    // The engine's focus is the current desktop's; a pinned screen shows
    // no focus, and its snapping occupancy is its own desktop's read.
    const QString focused = isPinned() ? QString() : effectiveFocusedWindowId();
    if (m_mode == Snapping) {
        applyOccupancy(m_resolved, occupants, focused);
    } else if (m_mode == Scrolling) {
        // The strip model marks the active column itself.
        applyUrgency(m_resolved, m_map->urgentWindows());
    } else if (!m_modeId.isEmpty()) {
        applyFocusByWindowId(m_resolved, focused);
        applyUrgency(m_resolved, m_map->urgentWindows());
    }
    applyMetadata(m_resolved, m_map->windowMetadata());
    m_resolvedWindows = m_sourceWindows.isEmpty() ? m_resolved : m_sourceWindows;
    if (m_mode == Snapping || (m_modeId.isEmpty() && m_modeKnown)) {
        // With no mode, no window has a place.
        m_resolvedWindows.clear();
        QSet<QString> placed;
        for (const auto& occupant : std::as_const(occupants)) {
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
        for (const auto& row : windows) {
            if (placed.contains(row.windowId)) {
                continue;
            }
            Cell window;
            window.id = row.windowId;
            window.windowId = row.windowId;
            window.occupied = true;
            window.focused = row.windowId == focused;
            m_resolvedWindows.append(window);
        }
    } else if (!m_modeId.isEmpty() && m_mode != Scrolling) {
        applyFocusByWindowId(m_resolvedWindows, focused);
    }
    applyMetadata(m_resolvedWindows, m_map->windowMetadata());
    applyUrgency(m_resolvedWindows, m_map->urgentWindows());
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
    const bool occupied = m_hasWindow || !m_resolvedWindows.isEmpty();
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
    : PlacementMap(nullptr, parent, {})
{
}

PlacementMap::PlacementMap(Workspaces* workspaces, QObject* parent, const QString& socketPath)
    : QObject(parent)
    , m_bus(new PlacementMapBus(socketPath.isEmpty()
                                    ? PhosphorIpc::IpcRouter::displaySocketPathForApp(QString(PlacementMapWire::Role))
                                    : socketPath,
                                this))
    , m_workspaces(workspaces ? workspaces : new Workspaces(this))
{
    connect(m_bus, &PlacementMapBus::ready, this, &PlacementMap::hostReady);
    connect(m_bus, &PlacementMapBus::lost, this, &PlacementMap::hostLost);
    connect(m_bus, &PlacementMapBus::screensChanged, this, &PlacementMap::readScreens);
    connect(m_bus, &PlacementMapBus::windowsChanged, this, &PlacementMap::changeWindows);
    connect(m_bus, &PlacementMapBus::focusChanged, this, &PlacementMap::setFocusedWindow);
    connect(m_bus, &PlacementMapBus::assignmentsChanged, this, [this](const QStringList& screenIds) {
        readStates(false);
        if (!m_modesFromTarget && (m_modesKnown || !m_activeModeByScreen.isEmpty())) {
            readFocus();
        }
        const auto all = screens();
        for (PlacementMapScreen* s : all) {
            if (s->isPinned() && screenIds.contains(s->screenId())) {
                s->statesChanged(false);
            }
        }
    });
    connect(m_bus, &PlacementMapBus::layoutsChanged, this, [this](const QStringList& layoutIds) {
        const auto all = screens();
        for (PlacementMapScreen* s : all) {
            s->layoutsChanged(layoutIds);
        }
    });
    const auto forScreenId = [this](void (PlacementMapScreen::*fn)()) {
        return [this, fn](const QString& screenId) {
            const auto all = screens();
            for (PlacementMapScreen* s : all) {
                if (s->screenId() == screenId) {
                    (s->*fn)();
                }
            }
        };
    };
    connect(m_bus, &PlacementMapBus::tilesChanged, this, forScreenId(&PlacementMapScreen::tilesChanged));
    connect(m_bus, &PlacementMapBus::stripChanged, this, forScreenId(&PlacementMapScreen::stripChanged));
    connect(m_bus, &PlacementMapBus::modesChanged, this, &PlacementMap::readModes);
    connect(m_bus, &PlacementMapBus::modeStateChanged, this, &PlacementMap::handleModeStateChanged);
    m_bus->start();
}

PlacementMap::~PlacementMap()
{
    // The screens have to die BEFORE this object's own members and before
    // ~QObject reaps the children. Every PlacementMapScreen destructor calls
    // unregisterDropProxy(), which calls through m_bus, and
    // m_bus is built in the init list, so it is child index 0 and ~QObject
    // would delete it first, leaving those reads pointing at freed memory.
    // Only reachable with a proxy registered (snapping with the bar up), which
    // is why it has not shown up as a routine crash.
    for (PlacementMapScreen* screen : std::as_const(m_screens)) {
        delete screen;
    }
    m_screens.clear();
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

QVariantList PlacementMap::availableModes() const
{
    return m_availableModes;
}

bool PlacementMap::modesKnown() const
{
    return m_modesKnown;
}

QVariantMap PlacementMap::modeDescriptor(const QString& modeId) const
{
    const QString canonical = canonicalModeId(modeId);
    return canonical.isEmpty() ? QVariantMap() : m_modeDescriptors.value(canonical);
}

std::optional<QString> PlacementMap::activeModeForScreen(const QString& screenId) const
{
    if (screenId.isEmpty()) {
        return std::nullopt;
    }
    const auto it = m_activeModeByScreen.constFind(screenId);
    if (it == m_activeModeByScreen.cend()) {
        return std::nullopt;
    }
    return it.value();
}

Workspaces* PlacementMap::workspaces() const
{
    return m_workspaces;
}

QList<PlacementMap::WindowRow> PlacementMap::windowsOn(const QString& screenId, int desktop) const
{
    QList<WindowRow> rows;
    for (const WindowRow& row : m_windows) {
        const bool isOnDesktop =
            desktop <= 0 || row.desktop == 0 || row.desktop == desktop || row.desktops.contains(desktop);
        if (row.screenId == screenId && isOnDesktop && !row.isHidden) {
            rows.append(row);
        }
    }
    std::ranges::sort(rows, {}, &WindowRow::order);
    return rows;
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
        // The placement host keeps the first `appId|instance` of a window. The app id can change after that, and the
        // shell then has the new one, so the instance alone also names the window.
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
        updateScreens();
        return;
    }
    if (!diff.frameGeometryChanged) {
        return;
    }
    const auto all = screens();
    for (PlacementMapScreen* s : all) {
        if (!s->usesPinnedFrameGeometry()) {
            continue;
        }
        if (!singleWindowId.isEmpty() && !s->hasPinnedWindow(singleWindowId)) {
            continue;
        }
        s->windowsUpdated();
    }
}

PlacementMap::MetadataDiff PlacementMap::updateMergedMetadata(const QString& windowId)
{
    const auto row = m_windows.constFind(windowId);
    const auto extIt = m_externalMetadata.constFind(windowId);
    if (row == m_windows.cend() && extIt == m_externalMetadata.cend()) {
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
    WindowMeta merged = row != m_windows.cend() ? WindowMeta{row->appId, row->title} : WindowMeta{};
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
    next.reserve(m_windows.size() + m_externalMetadata.size());
    for (const WindowRow& row : std::as_const(m_windows)) {
        next.insert(row.windowId, WindowMeta{row.appId, row.title});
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

void PlacementMap::hostReady()
{
    if (!std::exchange(m_available, true)) {
        Q_EMIT availableChanged();
    }
    // The answers come in this order. The mode is the last one, so a map does not show its windows with no place first.
    readScreens();
    readModes();
    readFocus();
    readWindows();
    readStates(true);
}

void PlacementMap::hostLost()
{
    if (!std::exchange(m_available, false)) {
        return;
    }
    const bool hadModes = m_modesKnown || !m_availableModes.isEmpty();
    m_statesKnown = false;
    m_windowsKnown = false;
    m_modesKnown = false;
    m_modesFromTarget = false;
    m_states = QJsonArray();
    m_availableModes.clear();
    m_modeDescriptors.clear();
    m_activeModeByScreen.clear();
    m_windows.clear();
    m_urgent.clear();
    m_focusedWindowId.clear();
    m_activity.clear();
    rebuildMergedMetadata();
    Q_EMIT availableChanged();
    if (hadModes) {
        Q_EMIT availableModesChanged();
    }
    const auto all = screens();
    for (PlacementMapScreen* s : all) {
        s->hostLost(hadModes);
    }
}

QList<PlacementMapScreen*> PlacementMap::screens() const
{
    return m_screens.values();
}

void PlacementMap::updateScreens()
{
    const auto all = screens();
    for (PlacementMapScreen* s : all) {
        s->windowsUpdated();
    }
}

} // namespace PhosphorShell
