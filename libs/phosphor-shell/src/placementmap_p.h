// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Private to the sources of PlacementMap: the connection to the placement host, and the D-Bus calls of the actions.
// AUTOMOC picks this header up beside placementmap.cpp.

#include <PhosphorShell/PlacementMap.h>

#include <PhosphorIpc/IpcClient.h>
#include <PhosphorIpc/IpcReconnectingClient.h>

#include <PhosphorProtocol/AutotileMarshalling.h>
#include <PhosphorProtocol/AutotileTypes.h>
#include <PhosphorProtocol/Registration.h>
#include <PhosphorProtocol/ServiceConstants.h>
#include <PhosphorProtocol/WindowMarshalling.h>
#include <PhosphorProtocol/WindowTypes.h>

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QPointer>

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

Q_DECLARE_LOGGING_CATEGORY(lcPlacementMap)

namespace PhosphorShell {

namespace PlacementMapIface {
using PhosphorProtocol::Service::Name;
using PhosphorProtocol::Service::ObjectPath;
namespace Iface = PhosphorProtocol::Service::Interface;
} // namespace PlacementMapIface

/// The targets, functions and events of the placement host that the map uses.
namespace PlacementMapWire {
inline constexpr QLatin1StringView Role("phosphor-placement");
inline constexpr QLatin1StringView Placement("placement");
inline constexpr QLatin1StringView Screens("screens");
inline constexpr QLatin1StringView Assignments("assignments");
inline constexpr QLatin1StringView Layouts("layouts");
inline constexpr QLatin1StringView Strip("strip");
inline constexpr QLatin1StringView Changed("changed");
inline constexpr QLatin1StringView WindowsChanged("windowsChanged");
inline constexpr QLatin1StringView FocusChanged("focusChanged");
inline constexpr QLatin1StringView TilesChanged("tilesChanged");
} // namespace PlacementMapWire

/**
 * The connection to the placement host. Owned by the PlacementMap singleton, so
 * a hot reload of the QML engine never subscribes again. Reads and events use the
 * socket of the host, and the actions use D-Bus.
 */
class PlacementMapBus : public QObject
{
    Q_OBJECT

public:
    /// An empty `socketPath` is no connection.
    PlacementMapBus(const QString& socketPath, QObject* parent);

    void start();

    using OnResult = std::function<void(const QJsonValue& result)>;
    using OnError = std::function<void(const QString& code)>;
    /// Reads from the host. No callback comes after the end of `context`.
    void read(const QObject* context, QLatin1StringView target, const QString& function, const QJsonArray& args,
              OnResult onResult, OnError onError = {});

    QDBusPendingCall call(const QString& interface, const QString& method, const QVariantList& args) const
    {
        using namespace PlacementMapIface;
        QDBusMessage msg = QDBusMessage::createMethodCall(Name, ObjectPath, interface, method);
        msg.setArguments(args);
        return QDBusConnection::sessionBus().asyncCall(msg);
    }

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

private:
    void receive(const QString& target, const QString& signalName, const QJsonObject& change);

    std::unique_ptr<PhosphorIpc::IpcReconnectingClient> m_client;
};

template<typename Reply, typename Fn, typename ErrFn>
void PlacementMapScreen::call(const QString& interface, const QString& method, const QVariantList& args, Fn&& onReply,
                              ErrFn&& onError)
{
    const int generation = m_generation;
    auto* watcher = new QDBusPendingCallWatcher(m_map->m_bus->call(interface, method, args), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, generation, fn = std::forward<Fn>(onReply),
             err = std::forward<ErrFn>(onError)](QDBusPendingCallWatcher* w) {
                w->deleteLater();
                if (generation != m_generation) {
                    return;
                }
                using ReplyT = std::conditional_t<std::is_void_v<Reply>, QDBusPendingReply<>, QDBusPendingReply<Reply>>;
                ReplyT reply = *w;
                if (reply.isError()) {
                    qCDebug(lcPlacementMap) << m_screenName << reply.error().message();
                    err(reply.error());
                    return;
                }
                if constexpr (std::is_void_v<Reply>) {
                    fn();
                } else {
                    fn(reply.value());
                }
            });
}

template<typename Reply, typename Fn>
void PlacementMapScreen::call(const QString& interface, const QString& method, const QVariantList& args, Fn&& onReply)
{
    call<Reply>(interface, method, args, std::forward<Fn>(onReply), [](const QDBusError&) { });
}

/// Latch a capability off when a call failed with UnknownMethod (an older
/// daemon without the surface). Returns true when it did.
inline bool latchUnknownMethod(bool& capability, const QDBusError& error)
{
    if (error.type() != QDBusError::UnknownMethod) {
        return false;
    }
    capability = false;
    return true;
}

} // namespace PhosphorShell
