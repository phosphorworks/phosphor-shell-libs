// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/NetworkConnection.h>

#include "networkinternal_p.h"

#include <PhosphorDBus/Client.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLoggingCategory>
#include <QPointer>

Q_LOGGING_CATEGORY(lcNetworkConnection, "phosphor.service.network.connection")

namespace {
constexpr auto kService = "org.freedesktop.NetworkManager";
constexpr auto kConnIface = "org.freedesktop.NetworkManager.Settings.Connection";
} // namespace

namespace PhosphorServiceNetwork {

class NetworkConnection::Private
{
public:
    NetworkConnection* owner = nullptr;
    QDBusConnection bus = QDBusConnection::systemBus();

    // Model-backed mode: reads live state from model's NetworkStore.
    const NetworkStore* store = nullptr;
    QPointer<NetworkConnectionModel> model;
    NetworkConnectionHandle handle;

    // Standalone mode: owns a single-entry NetworkStore and D-Bus subscription.
    std::unique_ptr<NetworkStore> standaloneStore;

    // Detached snapshot fallback.
    ConnectionHot snapshotHot;
    ConnectionCold snapshotCold;

    [[nodiscard]] const ConnectionHot& currentHot() const noexcept
    {
        if (store && handle.isValid()) {
            if (const ConnectionHot* h = store->connectionHot(handle)) {
                return *h;
            }
        }
        if (standaloneStore && handle.isValid()) {
            if (const ConnectionHot* h = standaloneStore->connectionHot(handle)) {
                return *h;
            }
        }
        return snapshotHot;
    }

    [[nodiscard]] const ConnectionCold& currentCold() const noexcept
    {
        if (store && handle.isValid()) {
            if (const ConnectionCold* c = store->connectionCold(handle)) {
                return *c;
            }
        }
        if (standaloneStore && handle.isValid()) {
            if (const ConnectionCold* c = standaloneStore->connectionCold(handle)) {
                return *c;
            }
        }
        return snapshotCold;
    }

    void emitChanges(ConnectionChangeMask mask)
    {
        if (!owner || !mask.any()) {
            return;
        }
        const QPointer<NetworkConnection> guard(owner);
        if (mask.has(ConnectionChangeMask::Id)) {
            Q_EMIT owner->idChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ConnectionChangeMask::Uuid)) {
            Q_EMIT owner->uuidChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ConnectionChangeMask::ConnectionType)) {
            Q_EMIT owner->connectionTypeChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ConnectionChangeMask::Settings)) {
            Q_EMIT owner->settingsChanged();
        }
    }

    void requestSettingsStandalone()
    {
        if (!standaloneStore || !bus.isConnected()) {
            return;
        }
        const QString path = currentCold().dbusPath;
        PhosphorDBus::Client client(bus, QLatin1String(kService), path, &lcNetworkConnection());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kConnIface), QStringLiteral("GetSettings")), owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            QDBusPendingReply<> reply = *call;
            if (reply.isError()) {
                qCDebug(lcNetworkConnection)
                    << "GetSettings failed for" << currentCold().dbusPath << ":" << reply.error().message();
                return;
            }
            const QVariantList replyArgs = reply.reply().arguments();
            if (replyArgs.isEmpty() || !replyArgs.at(0).canConvert<QDBusArgument>()) {
                qCDebug(lcNetworkConnection)
                    << "GetSettings returned an unexpected reply shape for" << currentCold().dbusPath;
                return;
            }
            const ParsedConnectionSettings parsed = parseConnectionSettingsArg(replyArgs.at(0).value<QDBusArgument>());
            const ConnectionChangeMask mask =
                standaloneStore->applyConnectionSettings(handle, parsed.id, parsed.uuid, parsed.connectionType,
                                                         parsed.ssid, parsed.security, parsed.autoConnect);
            emitChanges(mask);
        });
    }
};

NetworkConnection::NetworkConnection(const QString& dbusPath, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->standaloneStore = std::make_unique<NetworkStore>();
    d->handle = d->standaloneStore->ensureConnection(dbusPath);
    d->snapshotCold.dbusPath = dbusPath;

    if (!d->bus.isConnected()) {
        qCWarning(lcNetworkConnection) << "system bus unavailable; connection inert:" << dbusPath;
        return;
    }
    const bool ok = d->bus.connect(QLatin1String(kService), dbusPath, QLatin1String(kConnIface),
                                   QStringLiteral("Updated"), this, SLOT(_q_onUpdated()));
    if (!ok) {
        qCWarning(lcNetworkConnection) << "Updated subscription failed for" << dbusPath;
    }
    d->requestSettingsStandalone();
}

NetworkConnection::NetworkConnection(std::unique_ptr<Private> priv, QObject* parent)
    : QObject(parent)
    , d(std::move(priv))
{
    d->owner = this;
}

NetworkConnection::~NetworkConnection()
{
    if (d && d->model && d->handle.isValid()) {
        Detail::ConnectionModelAccess::onFacadeDestroyed(d->model, d->handle, this);
    }
}

QString NetworkConnection::dbusPath() const
{
    return d->currentCold().dbusPath;
}
QString NetworkConnection::id() const
{
    return d->currentCold().id;
}
QString NetworkConnection::uuid() const
{
    return d->currentCold().uuid;
}
QString NetworkConnection::connectionType() const
{
    return d->currentCold().connectionType;
}
QString NetworkConnection::ssid() const
{
    return d->currentCold().ssid;
}
QString NetworkConnection::security() const
{
    return d->currentCold().security;
}
bool NetworkConnection::autoConnect() const
{
    return d->currentHot().autoConnect;
}

void NetworkConnection::_q_onUpdated()
{
    if (d->standaloneStore) {
        d->requestSettingsStandalone();
    }
}

namespace Detail {

NetworkConnection* ConnectionFacadeAccess::createStoreBacked(const NetworkStore* store, NetworkConnectionHandle handle,
                                                             NetworkConnectionModel* model, QObject* parent)
{
    auto priv = std::make_unique<NetworkConnection::Private>();
    priv->store = store;
    priv->model = model;
    priv->handle = handle;
    if (store) {
        if (const ConnectionHot* hot = store->connectionHot(handle)) {
            priv->snapshotHot = *hot;
        }
        if (const ConnectionCold* cold = store->connectionCold(handle)) {
            priv->snapshotCold = *cold;
        }
    }
    return new NetworkConnection(std::move(priv), parent);
}

NetworkConnection* ConnectionFacadeAccess::createDetached(const ConnectionHot& hot, const ConnectionCold& cold,
                                                          QObject* parent)
{
    auto priv = std::make_unique<NetworkConnection::Private>();
    priv->snapshotHot = hot;
    priv->snapshotCold = cold;
    return new NetworkConnection(std::move(priv), parent);
}

void ConnectionFacadeAccess::notifyChanges(NetworkConnection* conn, ConnectionChangeMask mask)
{
    if (conn && conn->d) {
        conn->d->emitChanges(mask);
    }
}

void ConnectionFacadeAccess::detachWithSnapshot(NetworkConnection* conn, const ConnectionHot& hot,
                                                const ConnectionCold& cold)
{
    if (!conn || !conn->d) {
        return;
    }
    conn->d->snapshotHot = hot;
    conn->d->snapshotCold = cold;
    conn->d->store = nullptr;
    conn->d->model = nullptr;
    conn->d->handle = {};
}

} // namespace Detail

} // namespace PhosphorServiceNetwork
