// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// PlacementMapScreen pinned to a desktop: the dashboard draws every
// desktop's placement map at once, so a screen needs a view of an inactive
// desktop. The daemon resolves mode and snapping layout per (screen,
// desktop), and WindowTracking.getWindowStatesForDesktop supplies snapping
// occupancy and window lists. For inactive tiling and scrolling desktops,
// shell-supplied frame geometry projects real window rects onto the work
// area. Equal columns stand in when no usable frame geometry exists. The
// live screen (forScreen) stays the current desktop's view, and the
// singleton returns it for the current index so a dashboard cell never
// draws a stale copy of the active desktop.

#include <PhosphorShell/PlacementMap.h>

#include "placementmap_p.h"

#include <PhosphorShell/Workspaces.h>

#include <QQmlEngine>

#include <algorithm>

namespace PhosphorShell {

using namespace PlacementMapParser;
using namespace PlacementMapIface;

int PlacementMapScreen::pinnedDesktop() const
{
    return m_pinnedDesktop;
}

bool PlacementMapScreen::isPinned() const
{
    return m_pinnedDesktop >= 0;
}

bool PlacementMapScreen::usesPinnedFrameGeometry() const
{
    return isPinned() && (m_mode == Tiling || m_mode == Scrolling);
}

bool PlacementMapScreen::hasPinnedWindow(const QString& windowId) const
{
    return m_pinnedWindowIds.contains(windowId);
}

bool PlacementMapScreen::readsDesktopWindows() const
{
    return isPinned() || m_mode == Snapping || (m_mode == None && m_modeKnown);
}

void PlacementMapScreen::forgetDesktopWindows()
{
    m_desktopWindowIds.clear();
    m_knowsDesktopWindows = false;
}

QList<Occupant> PlacementMapScreen::snappingOccupants() const
{
    if (isPinned()) {
        return m_pinnedOccupants;
    }
    QList<Occupant> occupants = m_map->occupantsForScreen(m_screenId);
    if (m_knowsDesktopWindows) {
        occupants.removeIf([this](const Occupant& occupant) {
            return !m_desktopWindowIds.contains(occupant.windowId);
        });
    }
    return occupants;
}

void PlacementMapScreen::clearPinnedSource()
{
    m_pinnedOccupants.clear();
    m_pinnedWindowIds.clear();
    forgetDesktopWindows();
    m_pinnedHasWindow = false;
    m_desktopRefetch.stop();
}

void PlacementMapScreen::fetchPinnedMode()
{
    // getScreenStates carries the CURRENT context only; the per-desktop
    // read is the assignment cascade resolved for this desktop.
    const int desktop = m_pinnedDesktop + 1;
    call<int>(Iface::LayoutRegistry, QStringLiteral("getModeForScreenDesktop"), {m_screenId, desktop},
              [this, desktop](int mode) {
                  m_modeKnown = true;
                  ScreenState state;
                  state.mode = mode >= Snapping && mode <= Scrolling ? mode : None;
                  state.virtualDesktop = desktop;
                  state.activity = m_map->currentActivity();
                  // The resolved ids are read by the mode's own fetch; keep
                  // whatever the last one found so the menu's current mark
                  // survives a mode re-read that lands on the same mode.
                  state.layoutId = m_state.layoutId;
                  state.algorithmId = m_state.algorithmId;
                  state.scrollingTemplateId = m_state.scrollingTemplateId;
                  setState(state);
                  fetchModeData();
              });
}

void PlacementMapScreen::fetchPinnedSnappingLayout()
{
    const int desktop = m_pinnedDesktop + 1;
    call<QString>(Iface::LayoutRegistry, QStringLiteral("getLayoutForScreenDesktop"), {m_screenId, desktop},
                  [this](const QString& layoutId) {
                      // Mode-guarded like the live twin: a late answer must not
                      // publish zone cells under another mode.
                      if (m_mode != Snapping || !isPinned()) {
                          return;
                      }
                      // "none", the autotile sentinel, or nothing: an empty map.
                      if (layoutId.isEmpty() || layoutId == QLatin1String("none")
                          || layoutId.startsWith(QLatin1String("autotile:"))) {
                          m_state.layoutId.clear();
                          m_source.clear();
                          rebuildFromSource();
                          return;
                      }
                      m_state.layoutId = layoutId;
                      call<QString>(Iface::LayoutRegistry, QStringLiteral("getLayout"), {layoutId},
                                    [this](const QString& json) {
                                        if (m_mode != Snapping || !isPinned()) {
                                            return;
                                        }
                                        m_source = parseSnappingLayout(json, m_workArea.size(), m_deviceScale);
                                        m_sourceLens = QRectF();
                                        rebuildFromSource();
                                    });
                  });
    // The occupancy is the desktop's own read, fetched alongside.
    fetchDesktopWindows();
}

void PlacementMapScreen::fetchDesktopWindows()
{
    if (m_screenId.isEmpty() || !readsDesktopWindows()) {
        return;
    }
    // Older daemon: no per-desktop read. A pinned map has nothing to draw
    // beyond the snapping layout's empty cells: the singleton's table does
    // not tell the desktop of a window. The live map keeps that table.
    if (!m_map->m_caps.windowStatesForDesktop) {
        applyDesktopWindows({}, false);
        return;
    }
    const int desktop = wireDesktop();
    const QString activity = m_map->m_activity;
    call<PhosphorProtocol::WindowStateList>(
        Iface::WindowTracking, QStringLiteral("getWindowStatesForDesktop"), {m_screenId, desktop},
        [this, desktop, activity](const PhosphorProtocol::WindowStateList& states) {
            // Not a late answer for the desktop before a change.
            if (desktop == wireDesktop()) {
                m_desktopOfWindows = desktop;
                m_activityOfWindows = activity;
                applyDesktopWindows(states);
            }
        },
        [this, desktop, activity](const QDBusError& error) {
            latchUnknownMethod(m_map->m_caps.windowStatesForDesktop, error);
            // One read that fails does not make the last answer for this desktop wrong.
            const bool keepsLast = m_map->m_caps.windowStatesForDesktop && m_knowsDesktopWindows
                && m_desktopOfWindows == desktop && m_activityOfWindows == activity;
            if (desktop == wireDesktop() && !keepsLast) {
                applyDesktopWindows({}, false);
            }
        });
}

void PlacementMapScreen::applyDesktopWindows(const PhosphorProtocol::WindowStateList& states, bool answered)
{
    if (!readsDesktopWindows()) {
        return;
    }
    // Snapping: the desktop's non-floating windows, in the daemon's order
    // (the last row of a zone is drawn as its topmost occupant, the same
    // convention the singleton's table keeps). Tiling and scrolling: the
    // same windows as the cells themselves.
    QList<Occupant> occupants;
    QStringList windowIds;
    QStringList desktopWindowIds;
    const QSet<QString>& urgent = m_map->urgentWindows();
    m_pinnedHasWindow = false;
    for (const auto& e : states) {
        if (!e.validationError().isEmpty()) {
            continue;
        }
        m_pinnedHasWindow = true;
        desktopWindowIds.append(e.windowId);
        if (e.isFloating) {
            continue;
        }
        QStringList zones;
        const QStringList& ids = e.zoneIds.isEmpty() ? QStringList{e.zoneId} : e.zoneIds;
        for (const QString& z : ids) {
            if (!z.isEmpty()) {
                zones.append(z);
            }
        }
        if (!zones.isEmpty()) {
            occupants.append(Occupant{e.windowId, zones, urgent.contains(e.windowId)});
        }
        windowIds.append(e.windowId);
    }
    // The windows that the map knows keep their order: the service has no order for the floating ones.
    std::stable_sort(desktopWindowIds.begin(), desktopWindowIds.end(), [this](const QString& a, const QString& b) {
        const auto place = [this](const QString& id) {
            const qsizetype index = m_desktopWindowIds.indexOf(id);
            return index < 0 ? m_desktopWindowIds.size() : index;
        };
        return place(a) < place(b);
    });
    m_desktopWindowIds = desktopWindowIds;
    m_knowsDesktopWindows = answered;
    if (isPinned()) {
        m_pinnedOccupants = occupants;
        m_pinnedWindowIds = windowIds;
    } else {
        // The occupants and the windows of the live map are those of the singleton's table.
        m_pinnedHasWindow = false;
    }
    rebuildFromSource();
}

void PlacementMapScreen::rebuildPinnedSource()
{
    const QRect ref = !m_workArea.isEmpty() ? m_workArea : m_screenGeometry;
    const DesktopGeometryParse parse = parseDesktopWindows(m_pinnedWindowIds, m_map->windowMetadata(), ref);
    m_source = parse.cells;
    m_sourceWindows = parse.windows;
    m_sourceLens = QRectF();
    m_sourceOverflowLeft = m_mode == Scrolling ? parse.overflowLeft : 0;
    m_sourceOverflowRight = m_mode == Scrolling ? parse.overflowRight : 0;
    m_sourceStripExtentPx = 0;
}

void PlacementMapScreen::windowStateChanged(const PhosphorProtocol::WindowStateEntry& entry)
{
    // The next read of the desktop settles which windows it has: an entry does
    // not name its desktop. Until then, a window that leaves its zone stays on
    // the map, and one that closes or goes to a different screen does not.
    if (entry.changeType == QLatin1String("closed") || (!entry.screenId.isEmpty() && entry.screenId != m_screenId)) {
        m_desktopWindowIds.removeOne(entry.windowId);
    }
    windowStatesChanged();
}

void PlacementMapScreen::windowStatesChanged()
{
    if (!isPinned()) {
        occupancyChanged();
        if (!readsDesktopWindows()) {
            return;
        }
    }
    // Coalesced: a seed lands one edge per window.
    m_desktopRefetch.start();
}

// =====================================================================
// PlacementMap
// =====================================================================

QString PlacementMap::screenKey(const QString& screenName, int desktopIndex)
{
    if (desktopIndex < 0) {
        return screenName;
    }
    return screenName + QLatin1Char('\n') + QString::number(desktopIndex);
}

PlacementMapScreen* PlacementMap::forScreenDesktop(const QString& screenName, int desktopIndex)
{
    // The current desktop's map is the live one: it follows the engine's
    // focus and tile batches, which a pinned copy could not.
    const int current = m_workspaces ? m_workspaces->activeIndex() - 1 : -1;
    if (desktopIndex < 0 || desktopIndex == current) {
        return forScreen(screenName);
    }
    const QString key = screenKey(screenName, desktopIndex);
    if (auto it = m_screens.find(key); it != m_screens.end()) {
        return it.value();
    }
    // Same ownership rule as forScreen: parented here, C++-owned, so the
    // QML engine never collects it.
    auto* screen = new PlacementMapScreen(screenName, desktopIndex, this);
    QQmlEngine::setObjectOwnership(screen, QQmlEngine::CppOwnership);
    m_screens.insert(key, screen);
    return screen;
}

} // namespace PhosphorShell
