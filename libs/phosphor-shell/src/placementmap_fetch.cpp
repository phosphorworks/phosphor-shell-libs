// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The reads of the placement map: the connection to the placement host, the
// singleton's tables (screens, assignments, windows, focus), and what a screen
// reads for its mode (the snapping layout, the strip, the tiles).

#include <PhosphorShell/PlacementMap.h>

#include "placementmap_p.h"

#include <QHash>
#include <QList>
#include <QRectF>
#include <QString>

#include <algorithm>
#include <utility>

namespace {
// The id for no layout, which has no document to read.
constexpr QLatin1String NoneLayout("none");

QRect readRect(const QJsonValue& value)
{
    const QJsonObject rect = value.toObject();
    return QRect(rect[QLatin1String("x")].toInt(), rect[QLatin1String("y")].toInt(),
                 rect[QLatin1String("width")].toInt(), rect[QLatin1String("height")].toInt());
}

QStringList readStrings(const QJsonValue& value)
{
    QStringList list;
    const QJsonArray array = value.toArray();
    for (const QJsonValue& entry : array) {
        if (const QString text = entry.toString(); !text.isEmpty()) {
            list.append(text);
        }
    }
    return list;
}
} // namespace

namespace PhosphorShell {

using namespace PlacementMapParser;

// =====================================================================
// PlacementMapBus
// =====================================================================

PlacementMapBus::PlacementMapBus(const QString& socketPath, QObject* parent)
    : QObject(parent)
{
    using namespace PlacementMapWire;
    if (socketPath.isEmpty()) {
        return;
    }
    m_client = std::make_unique<PhosphorIpc::IpcReconnectingClient>(socketPath);
    for (const auto& [target, event] :
         {std::pair(Placement, WindowsChanged), std::pair(Placement, FocusChanged), std::pair(Placement, TilesChanged),
          std::pair(Screens, Changed), std::pair(Assignments, Changed), std::pair(Layouts, Changed),
          std::pair(Strip, Changed)}) {
        m_client->subscribe(QString(target), QString(event));
    }
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::ready, this, &PlacementMapBus::ready);
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::disconnected, this, [this] {
        unsubscribeModes();
        Q_EMIT lost();
    });
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::eventReceived, this,
            [this](const QString& target, const QString& signalName, const QJsonArray& args) {
                receive(target, signalName, args.at(0).toObject());
            });
}

void PlacementMapBus::start()
{
    if (m_client) {
        m_client->start();
    }
}

void PlacementMapBus::subscribeModes()
{
    if (!m_client || m_modesChangedHandle != 0) {
        return;
    }
    using namespace PlacementMapWire;
    m_modesChangedHandle = m_client->subscribe(QString(Modes), QString(Changed));
    m_modesStateChangedHandle = m_client->subscribe(QString(Modes), QString(StateChanged));
}

void PlacementMapBus::unsubscribeModes()
{
    if (!m_client) {
        return;
    }
    if (const int handle = std::exchange(m_modesChangedHandle, 0); handle != 0) {
        m_client->unsubscribe(handle);
    }
    if (const int handle = std::exchange(m_modesStateChangedHandle, 0); handle != 0) {
        m_client->unsubscribe(handle);
    }
}

void PlacementMapBus::receive(const QString& target, const QString& signalName, const QJsonObject& change)
{
    using namespace PlacementMapWire;
    const QString screenId = change[QLatin1String("screen")].toString();
    if (target == Placement) {
        if (signalName == WindowsChanged) {
            Q_EMIT windowsChanged(change);
        } else if (signalName == FocusChanged) {
            Q_EMIT focusChanged(change[QLatin1String("windowId")].toString());
        } else if (signalName == TilesChanged) {
            Q_EMIT tilesChanged(screenId);
        }
    } else if (target == Screens) {
        Q_EMIT screensChanged();
    } else if (target == Assignments) {
        Q_EMIT assignmentsChanged(readStrings(change[QLatin1String("screens")]));
    } else if (target == Layouts) {
        Q_EMIT layoutsChanged(readStrings(change[QLatin1String("changed")])
                              + readStrings(change[QLatin1String("removed")]));
    } else if (target == Strip) {
        Q_EMIT stripChanged(screenId);
    } else if (target == Modes) {
        if (signalName == Changed) {
            Q_EMIT modesChanged();
        } else if (signalName == StateChanged) {
            Q_EMIT modeStateChanged(screenId, change[QLatin1String("modeId")].toString());
        }
    }
}

void PlacementMapBus::call(const QObject* context, QLatin1StringView target, const QString& function,
                           const QJsonArray& args, OnResult onResult, OnError onError, int timeoutMs)
{
    if (!m_client) {
        return;
    }
    m_client->call(
        QString(target), function, args,
        [context = QPointer<const QObject>(context), name = QString(QString(target) + QLatin1Char('.') + function),
         onResult = std::move(onResult), onError = std::move(onError)](const PhosphorIpc::IpcReply& reply) {
            if (!context) {
                return;
            }
            if (!reply.isError()) {
                onResult(reply.result);
                return;
            }
            qCDebug(lcPlacementMap) << name << reply.errorCode << reply.errorMessage;
            if (onError) {
                onError(reply);
            }
        },
        timeoutMs);
}

// =====================================================================
// PlacementMapScreen
// =====================================================================

void PlacementMapScreen::fetchModeData()
{
    if (m_mode == Snapping) {
        fetchLayout();
        return;
    }
    if (m_mode == Scrolling) {
        // The strip is that of the current desktop. The cells of another one are its windows
        // (placementmap_desktop.cpp).
        if (isPinned()) {
            rebuildFromSource();
        } else {
            fetchStrip();
        }
        return;
    }
    if (!m_modeId.isEmpty()) {
        // Autotile and any custom loaded mode share placement.tiles() on live screens and frame geometry when pinned.
        if (isPinned()) {
            rebuildFromSource();
        } else {
            fetchTiles();
        }
        return;
    }
    // No layout, but the desktop can have windows.
    m_source.clear();
    m_sourceWindows.clear();
    m_sourceLens = QRectF();
    m_sourceStripExtentPx = 0;
    rebuildFromSource();
}

void PlacementMapScreen::fetchLayout()
{
    const QString layoutId = m_state.layoutId;
    if (layoutId.isEmpty() || layoutId == NoneLayout) {
        m_layout = QJsonObject();
        m_layoutId.clear();
        applyLayout();
        return;
    }
    if (layoutId == m_layoutId && m_readLayoutChanges == m_layoutChanges) {
        applyLayout();
        return;
    }
    const int generation = m_generation;
    // A late answer must not show the zones of another layout or under another mode.
    const auto isWanted = [this, generation, layoutId] {
        return generation == m_generation && m_mode == Snapping && layoutId == m_state.layoutId;
    };
    m_map->m_bus->call(
        this, PlacementMapWire::Layouts, QStringLiteral("get"), {layoutId},
        [this, isWanted, layoutId, changes = m_layoutChanges](const QJsonValue& result) {
            if (isWanted()) {
                m_layout = result.toObject();
                m_layoutId = layoutId;
                m_readLayoutChanges = changes;
                applyLayout();
            }
        },
        [this, isWanted, layoutId](const PhosphorIpc::IpcReply& reply) {
            if (!isWanted()) {
                return;
            }
            // After another error, the map keeps the zones that it has of this layout.
            if (reply.errorCode == PlacementMapWire::NoLayout || layoutId != m_layoutId) {
                m_layout = QJsonObject();
                m_layoutId.clear();
            }
            applyLayout();
        });
}

void PlacementMapScreen::applyLayout()
{
    m_source = parseSnappingLayout(m_layout, m_workArea.size(), m_deviceScale);
    m_sourceWindows.clear();
    m_sourceLens = QRectF();
    m_sourceStripExtentPx = 0;
    rebuildFromSource();
}

void PlacementMapScreen::fetchStrip()
{
    // The timer slot can fire after a mode flip inside the settle.
    if (m_mode != Scrolling || isPinned()) {
        return;
    }
    // One read at a time. A wake-up during a read arms the timer again when the
    // answer is in.
    if (m_stripFetchInFlight) {
        m_stripRefetchWanted = true;
        return;
    }
    m_stripFetchInFlight = true;
    const int generation = m_generation;
    m_map->m_bus->call(
        this, PlacementMapWire::Strip, QStringLiteral("get"), {m_screenId},
        [this, generation](const QJsonValue& result) {
            if (generation == m_generation) {
                stripFetchFinished();
                applyStrip(parseStripModel(result.toObject()[QLatin1String("model")].toObject()));
            }
        },
        [this, generation](const PhosphorIpc::IpcReply&) {
            // The screen does not scroll yet or any more, and an event tells the rest.
            if (generation == m_generation) {
                stripFetchFinished();
            }
        });
}

void PlacementMapScreen::stripFetchFinished()
{
    m_stripFetchInFlight = false;
    if (std::exchange(m_stripRefetchWanted, false) && m_mode == Scrolling) {
        m_stripRefetch.start();
    }
}

void PlacementMapScreen::applyStrip(const StripParse& parse)
{
    if (m_mode != Scrolling || isPinned()) {
        return;
    }
    m_source = parse.cells;
    m_sourceWindows = parse.windows;
    m_sourceLens = parse.lens;
    m_sourceVertical = parse.vertical;
    m_sourceOverflowLeft = parse.overflowLeft;
    m_sourceOverflowRight = parse.overflowRight;
    m_sourceStripExtentPx = parse.stripExtentPx;
    const auto focused = std::ranges::find(parse.windows, true, &Cell::focused);
    m_focusedWindowId = focused == parse.windows.cend() ? QString() : focused->windowId;
    rebuildFromSource();
}

void PlacementMapScreen::fetchTiles()
{
    const int generation = m_generation;
    const QString modeId = m_modeId;
    m_map->m_bus->call(this, PlacementMapWire::Placement, QStringLiteral("tiles"), {m_screenId},
                       [this, generation, modeId](const QJsonValue& result) {
                           if (generation == m_generation && m_modeId == modeId && !m_modeId.isEmpty()
                               && m_mode != Snapping && m_mode != Scrolling && !isPinned()) {
                               m_tiles = tileRectsFromJson(result.toArray(), m_screenId);
                               applyTiles();
                           }
                       });
}

void PlacementMapScreen::applyTiles()
{
    m_source = parseTileBatch(m_tiles, m_screenId, m_workArea);
    auto navigationTiles = m_tiles;
    for (auto& tile : navigationTiles) {
        tile.monocle = false;
    }
    m_sourceWindows = parseTileBatch(navigationTiles, m_screenId, m_workArea);
    m_sourceLens = QRectF();
    m_sourceStripExtentPx = 0;
    const auto focused = std::ranges::find(m_tiles, true, &TileRect::focused);
    m_focusedWindowId = focused == m_tiles.cend() ? QString() : focused->windowId;
    rebuildFromSource();
}

// =====================================================================
// PlacementMap
// =====================================================================

void PlacementMap::readScreens()
{
    if (!m_available) {
        return;
    }
    m_bus->call(this, PlacementMapWire::Screens, QStringLiteral("list"), {}, [this](const QJsonValue& result) {
        m_screenRows.clear();
        const QJsonArray monitors = result.toArray();
        for (const QJsonValue& value : monitors) {
            const QJsonObject monitor = value.toObject();
            ScreenRow row{.screenId = monitor[QLatin1String("screen")].toString(),
                          .geometry = readRect(monitor[QLatin1String("geometry")]),
                          .workArea = readRect(monitor[QLatin1String("availableGeometry")])};
            const QString output = monitor[QLatin1String("output")].toString();
            if (row.screenId.isEmpty() || output.isEmpty()) {
                continue;
            }
            // The scale of the host, and not the one of QScreen: that one is the integer scale of
            // the buffer on Wayland (2 for an output with 1.15).
            const int pixels = monitor[QLatin1String("pixelSize")].toObject()[QLatin1String("width")].toInt();
            if (pixels > 0 && row.geometry.width() > 0) {
                row.deviceScale = qreal(pixels) / row.geometry.width();
            }
            m_screenRows.insert(output, row);
        }
        const auto all = screens();
        for (PlacementMapScreen* s : all) {
            s->screensChanged();
        }
    });
}

void PlacementMap::readStates(bool readsAll)
{
    m_bus->call(this, PlacementMapWire::Assignments, QStringLiteral("states"), {},
                [this, readsAll](const QJsonValue& result) {
                    m_states = result.toArray();
                    m_statesKnown = true;
                    const QString activity = m_states.at(0)[QLatin1String("activity")].toString();
                    const bool isOtherActivity = std::exchange(m_activity, activity) != activity;
                    const auto all = screens();
                    for (PlacementMapScreen* s : all) {
                        s->forgetOldModeFault();
                        // An event names the screens of the other desktops that changed.
                        if (!s->isPinned() || readsAll || isOtherActivity) {
                            s->statesChanged(readsAll);
                        }
                    }
                });
}

void PlacementMap::readModes()
{
    if (!m_available) {
        return;
    }
    m_bus->call(
        this, PlacementMapWire::Modes, QStringLiteral("list"), {},
        [this](const QJsonValue& result) {
            const QJsonObject obj = result.toObject();
            m_modesFromTarget = true;
            m_bus->subscribeModes();
            applyModesList(obj[QLatin1String("modes")].toArray(), true);
        },
        [](const PhosphorIpc::IpcReply&) {
            // Older hosts do not expose the `modes` target. Stay quiet and keep legacy fallback.
        });
}

void PlacementMap::applyModesList(const QJsonArray& modes, bool fromModesTarget, const QJsonObject& activeByScreenObj)
{
    QVariantList parsed;
    QHash<QString, QVariantMap> descriptors;
    QHash<QString, QString> activeByScreen;
    parsed.reserve(modes.size());
    for (const QJsonValue& value : modes) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject obj = value.toObject();
        const QString id = canonicalModeId(obj[QLatin1String("id")].toString());
        if (id.isEmpty() || descriptors.contains(id)) {
            continue;
        }
        QVariantMap map = obj.toVariantMap();
        map.insert(QStringLiteral("id"), id);
        descriptors.insert(id, map);
        parsed.append(std::move(map));
        const QJsonArray activeScreens = obj[QLatin1String("activeScreens")].toArray();
        for (const QJsonValue& screenVal : activeScreens) {
            if (const QString screenId = screenVal.toString(); !screenId.isEmpty()) {
                activeByScreen.insert(screenId, id);
            }
        }
    }
    std::ranges::stable_sort(parsed, [](const QVariant& a, const QVariant& b) {
        return a.toMap().value(QLatin1String("order"), 0).toInt() < b.toMap().value(QLatin1String("order"), 0).toInt();
    });
    for (auto it = activeByScreenObj.constBegin(); it != activeByScreenObj.constEnd(); ++it) {
        if (!it.key().isEmpty()) {
            activeByScreen.insert(it.key(), canonicalModeId(it.value().toString()));
        }
    }

    const bool updateDescriptors = fromModesTarget || !m_modesFromTarget;
    const bool modesDiffer = updateDescriptors && (!m_modesKnown || parsed != m_availableModes);
    const bool activeDiffers = updateDescriptors && activeByScreen != m_activeModeByScreen;
    if (updateDescriptors) {
        m_availableModes = std::move(parsed);
        m_modeDescriptors = std::move(descriptors);
        m_activeModeByScreen = std::move(activeByScreen);
        m_modesKnown = true;
    }
    if (modesDiffer) {
        Q_EMIT availableModesChanged();
    }
    if (modesDiffer || activeDiffers) {
        const auto all = screens();
        for (PlacementMapScreen* s : all) {
            s->modesUpdated(modesDiffer);
        }
    }
}

void PlacementMap::handleModeStateChanged(const QString& screenId, const QString& modeId)
{
    if (screenId.isEmpty()) {
        return;
    }
    const QString canonical = canonicalModeId(modeId);
    m_activeModeByScreen.insert(screenId, canonical);
    const auto all = screens();
    for (PlacementMapScreen* s : all) {
        if (s->screenId() == screenId) {
            s->modeStateChanged(canonical);
        }
    }
}

void PlacementMap::readFocus()
{
    m_bus->call(this, PlacementMapWire::Placement, QStringLiteral("status"), {}, [this](const QJsonValue& result) {
        const QJsonObject status = result.toObject();
        setFocusedWindow(status[QLatin1String("focusedWindow")].toString());
        const bool hasModes = status.contains(QLatin1String("modes")) && status[QLatin1String("modes")].isArray();
        const bool hasActiveByScreen = status.contains(QLatin1String("activeModeByScreen"))
            && status[QLatin1String("activeModeByScreen")].isObject();
        const QJsonObject activeByScreen = status[QLatin1String("activeModeByScreen")].toObject();
        if (hasModes && !m_modesFromTarget) {
            applyModesList(status[QLatin1String("modes")].toArray(), false, activeByScreen);
        } else if (!m_modesFromTarget && (hasActiveByScreen || !m_activeModeByScreen.isEmpty())) {
            QHash<QString, QString> nextActive;
            for (auto it = activeByScreen.constBegin(); it != activeByScreen.constEnd(); ++it) {
                if (it.key().isEmpty()) {
                    continue;
                }
                nextActive.insert(it.key(), canonicalModeId(it.value().toString()));
            }
            if (nextActive != m_activeModeByScreen) {
                m_activeModeByScreen = std::move(nextActive);
                const auto all = screens();
                for (PlacementMapScreen* s : all) {
                    s->modesUpdated(false);
                }
            }
        }
    });
}

void PlacementMap::setFocusedWindow(const QString& windowId)
{
    if (windowId != m_focusedWindowId) {
        m_focusedWindowId = windowId;
        updateScreens();
    }
}

void PlacementMap::readWindows()
{
    m_bus->call(this, PlacementMapWire::Placement, QStringLiteral("windows"), {}, [this](const QJsonValue& result) {
        // A window that the map knows keeps its order.
        const QHash<QString, WindowRow> known = std::exchange(m_windows, {});
        m_urgent.clear();
        const QJsonArray windows = result.toArray();
        for (const QJsonValue& value : windows) {
            const QJsonObject window = value.toObject();
            if (const auto old = known.constFind(window[QLatin1String("windowId")].toString()); old != known.cend()) {
                m_windows.insert(old.key(), *old);
            }
            putWindow(window);
        }
        m_windowsKnown = true;
        rebuildMergedMetadata();
        updateScreens();
    });
}

void PlacementMap::changeWindows(const QJsonObject& change)
{
    // An event before the first answer is older than that answer.
    if (!m_windowsKnown) {
        return;
    }
    bool changed = false;
    const QStringList removed = readStrings(change[QLatin1String("removed")]);
    for (const QString& windowId : removed) {
        changed |= m_windows.remove(windowId) > 0;
        m_urgent.remove(windowId);
        updateMergedMetadata(windowId);
    }
    const QJsonArray windows = change[QLatin1String("changed")].toArray();
    for (const QJsonValue& value : windows) {
        const QJsonObject window = value.toObject();
        if (putWindow(window)) {
            changed = true;
            updateMergedMetadata(window[QLatin1String("windowId")].toString());
        }
    }
    if (changed) {
        updateScreens();
    }
}

bool PlacementMap::putWindow(const QJsonObject& window)
{
    WindowRow row{.windowId = window[QLatin1String("windowId")].toString(),
                  .appId = window[QLatin1String("appId")].toString(),
                  .title = window[QLatin1String("title")].toString(),
                  .screenId = window[QLatin1String("screen")].toString(),
                  .desktop = window[QLatin1String("desktop")].toInt(),
                  .desktops = {},
                  .zoneIds = readStrings(window[QLatin1String("zones")]),
                  .floating = window[QLatin1String("floating")].toBool(),
                  .free = window[QLatin1String("state")].toString() == QLatin1String("free"),
                  .isHidden = !PlacementMapWire::isShownState(window[QLatin1String("state")].toString()),
                  .urgent = window[QLatin1String("urgent")].toBool()};
    if (row.windowId.isEmpty()) {
        return false;
    }
    const QJsonArray desktops = window[QLatin1String("desktops")].toArray();
    for (const QJsonValue& desktop : desktops) {
        row.desktops.append(desktop.toInt());
    }
    const auto old = m_windows.constFind(row.windowId);
    const bool isNew = old == m_windows.cend();
    row.order = isNew ? ++m_windowOrder : old->order;
    if (!isNew && row.isHidden) {
        // It comes back to the place that it had, and is not placed again then.
        row.screenId = old->screenId;
        row.zoneIds = old->zoneIds;
        row.floating = old->floating;
    }
    // The window that went to its zone last is on top there.
    const bool isPlacedAgain =
        isNew || old->screenId != row.screenId || old->zoneIds != row.zoneIds || old->floating != row.floating;
    row.placed = isPlacedAgain ? ++m_windowOrder : old->placed;
    if (row.urgent) {
        m_urgent.insert(row.windowId);
    } else {
        m_urgent.remove(row.windowId);
    }
    if (!isNew && *old == row) {
        return false;
    }
    m_windows.insert(row.windowId, row);
    return true;
}

} // namespace PhosphorShell
