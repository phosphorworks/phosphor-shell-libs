// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// PlacementMapScreen pinned to a desktop: the dashboard draws every
// desktop's placement map at once, so a screen needs a view of an inactive
// desktop. `assignments.resolve()` tells the mode and the layout of a desktop,
// and the singleton's table tells its windows. For inactive tiling and
// scrolling desktops, frame geometry from the shell projects the real windows
// onto the work area. Equal columns stand in when no usable frame geometry
// exists. The live screen (forScreen) stays the current desktop's view, and the
// singleton returns it for the current index, so a cell of the dashboard never
// draws a stale copy of the active desktop.

#include <PhosphorShell/PlacementMap.h>

#include "placementmap_p.h"

#include <PhosphorShell/Workspaces.h>

#include <QQmlEngine>

namespace PhosphorShell {

using namespace PlacementMapParser;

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
    return isPinned() && !m_modeId.isEmpty() && m_mode != Snapping;
}

bool PlacementMapScreen::hasPinnedWindow(const QString& windowId) const
{
    return m_pinnedWindowIds.contains(windowId);
}

void PlacementMapScreen::fetchPinnedMode()
{
    const int desktop = m_pinnedDesktop + 1;
    const int generation = m_generation;
    const auto apply = [this, generation](ScreenState state) {
        if (generation == m_generation) {
            if (m_map->modesKnown()) {
                if (m_map->m_availableModes.isEmpty()
                    || (!state.modeId.isEmpty() && !m_map->m_modeDescriptors.contains(state.modeId))) {
                    state.modeId.clear();
                    state.mode = None;
                }
            }
            m_modeKnown = true;
            setState(state);
            fetchModeData();
        }
    };
    m_map->m_bus->call(
        this, PlacementMapWire::Assignments, QStringLiteral("resolve"), {m_screenId, desktop},
        [apply, desktop](const QJsonValue& result) {
            const QJsonObject assignment = result.toObject();
            ScreenState state;
            state.virtualDesktop = desktop;
            state.activity = assignment[QLatin1String("activity")].toString();
            // A host of an older version does not tell it. The placement is on there.
            if (assignment[QLatin1String("enabled")].toBool(true)) {
                state.modeId = canonicalModeId(assignment[QLatin1String("mode")].toString());
                state.mode = legacyModeFromId(state.modeId);
            }
            if (state.mode == Snapping) {
                state.layoutId = assignment[QLatin1String("layout")].toString();
            } else if (state.mode == Tiling) {
                state.algorithmId = assignment[QLatin1String("layout")].toString();
                if (state.algorithmId.startsWith(PlacementMapWire::AlgorithmPrefix)) {
                    state.algorithmId.remove(0, PlacementMapWire::AlgorithmPrefix.size());
                }
                if (state.algorithmId != QLatin1String("none")) {
                    state.activeAlgorithmId = state.algorithmId;
                }
            } else if (state.mode == Scrolling) {
                state.scrollingTemplateId = assignment[QLatin1String("template")].toString();
            }
            apply(state);
        },
        [apply](const PhosphorIpc::IpcReply& reply) {
            // A monitor in parts has no mode of its own. After another error, the map keeps its mode.
            if (reply.errorCode == PlacementMapWire::NoScreen) {
                apply({});
            }
        });
}

void PlacementMapScreen::rebuildPinnedSource()
{
    const QRect ref = !m_workArea.isEmpty() ? m_workArea : m_screenGeometry;
    m_pinnedWindowIds.clear();
    const auto windows = m_map->windowsOn(m_screenId, wireDesktop());
    for (const auto& window : windows) {
        if (!window.floating && !window.free) {
            m_pinnedWindowIds.append(window.windowId);
        }
    }
    const DesktopGeometryParse parse = parseDesktopWindows(m_pinnedWindowIds, m_map->windowMetadata(), ref);
    m_source = parse.cells;
    m_sourceWindows = parse.windows;
    m_sourceLens = QRectF();
    m_sourceOverflowLeft = m_mode == Scrolling ? parse.overflowLeft : 0;
    m_sourceOverflowRight = m_mode == Scrolling ? parse.overflowRight : 0;
    m_sourceStripExtentPx = 0;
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
