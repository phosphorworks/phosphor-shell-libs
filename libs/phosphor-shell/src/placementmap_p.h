// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Private to the sources of PlacementMap: the connection to the placement host.
// AUTOMOC picks this header up beside placementmap.cpp.

#include <PhosphorShell/PlacementMap.h>

#include <PhosphorIpc/IpcClient.h>
#include <PhosphorIpc/IpcReconnectingClient.h>

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QPointer>

#include <functional>
#include <memory>

Q_DECLARE_LOGGING_CATEGORY(lcPlacementMap)

namespace PhosphorShell {

/// The targets, functions, events and errors of the placement host that the map uses.
namespace PlacementMapWire {
inline constexpr QLatin1StringView Role("phosphor-placement");
inline constexpr QLatin1StringView Placement("placement");
inline constexpr QLatin1StringView Screens("screens");
inline constexpr QLatin1StringView Assignments("assignments");
inline constexpr QLatin1StringView Layouts("layouts");
inline constexpr QLatin1StringView Strip("strip");
inline constexpr QLatin1StringView Modes("modes");
inline constexpr QLatin1StringView Changed("changed");
inline constexpr QLatin1StringView StateChanged("stateChanged");
inline constexpr QLatin1StringView WindowsChanged("windowsChanged");
inline constexpr QLatin1StringView FocusChanged("focusChanged");
inline constexpr QLatin1StringView TilesChanged("tilesChanged");
inline constexpr QLatin1StringView NoScreen("NO_SCREEN");
inline constexpr QLatin1StringView NoLayout("NO_LAYOUT");
inline constexpr QLatin1StringView ModeUnavailable("MODE_UNAVAILABLE");
/// The ID of an algorithm starts with this.
inline constexpr QLatin1StringView AlgorithmPrefix("autotile:");
/// The reason of `assignments.choose` for a mode that is saved, but has no layout to use.
inline constexpr QLatin1StringView NoLayoutForMode("no_layout");
/// A window with another state, such as `waiting` on a monitor that is off, is on no map.
inline bool isShownState(const QString& state)
{
    return state.isEmpty() || state == QLatin1StringView("snapped") || state == QLatin1StringView("tiled")
        || state == QLatin1StringView("floating") || state == QLatin1StringView("free");
}
} // namespace PlacementMapWire

/**
 * The connection to the placement host. Owned by the PlacementMap singleton, so
 * a hot reload of the QML engine never subscribes again. Reads and events use the
 * socket of the host, and so do the actions.
 */
class PlacementMapBus : public QObject
{
    Q_OBJECT

public:
    /// An empty `socketPath` is no connection.
    PlacementMapBus(const QString& socketPath, QObject* parent);

    void start();
    /// Subscribe to optional `modes.changed` and `modes.stateChanged` events once the host proves it exposes `modes`.
    void subscribeModes();
    void unsubscribeModes();

    using OnResult = std::function<void(const QJsonValue& result)>;
    using OnError = std::function<void(const PhosphorIpc::IpcReply& reply)>;
    /// Calls a function of the host. No callback comes after the end of `context`. Without a limit, an answer counts
    /// also when it comes late: the map does not ask for a lost one again.
    void call(const QObject* context, QLatin1StringView target, const QString& function, const QJsonArray& args,
              OnResult onResult, OnError onError = {}, int timeoutMs = 0);

Q_SIGNALS:
    /// Each subscription is active. Events can be missing before it, so the map reads everything again.
    void ready();
    void lost();
    void windowsChanged(const QJsonObject& change);
    void focusChanged(const QString& windowId);
    void tilesChanged(const QString& screenId);
    void screensChanged();
    void assignmentsChanged(const QStringList& screenIds);
    void layoutsChanged(const QStringList& layoutIds);
    void stripChanged(const QString& screenId);
    void modesChanged();
    void modeStateChanged(const QString& screenId, const QString& modeId);

private:
    void receive(const QString& target, const QString& signalName, const QJsonObject& change);

    std::unique_ptr<PhosphorIpc::IpcReconnectingClient> m_client;
    int m_modesChangedHandle = 0;
    int m_modesStateChangedHandle = 0;
};

} // namespace PhosphorShell
