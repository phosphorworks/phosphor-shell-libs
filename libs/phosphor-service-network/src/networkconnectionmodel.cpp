// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/NetworkConnectionModel.h>

#include "networkinternal_p.h"

#include <PhosphorDBus/Client.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QLoggingCategory>
#include <QPointer>

#include <array>
#include <cstddef>
#include <memory_resource>
#include <unordered_map>
#include <vector>

Q_LOGGING_CATEGORY(lcNetworkConnectionModel, "phosphor.service.network.connectionmodel")

namespace {
constexpr auto kService = "org.freedesktop.NetworkManager";
constexpr auto kSettingsPath = "/org/freedesktop/NetworkManager/Settings";
constexpr auto kSettingsIface = "org.freedesktop.NetworkManager.Settings";
constexpr auto kConnIface = "org.freedesktop.NetworkManager.Settings.Connection";
} // namespace

namespace PhosphorServiceNetwork {

class NetworkConnectionModel::Private
{
public:
    struct FacadeSlot
    {
        uint32_t generation = 0;
        NetworkConnection* conn = nullptr;
    };

    NetworkConnectionModel* owner = nullptr;
    QDBusConnection bus = QDBusConnection::systemBus();
    quint64 generation = 0;

    NetworkStore store;
    std::vector<NetworkConnectionHandle> handles;
    std::unordered_map<uint32_t, FacadeSlot> facades;
    RemovingConnectionEntry* removingHead = nullptr;

    [[nodiscard]] int indexOfHandle(NetworkConnectionHandle handle) const noexcept
    {
        for (std::size_t i = 0; i < handles.size(); ++i) {
            if (handles[i] == handle) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    NetworkConnection* findFacade(NetworkConnectionHandle handle) const
    {
        const auto it = facades.find(handle.index);
        if (it == facades.end() || it->second.generation != handle.generation) {
            return nullptr;
        }
        return it->second.conn;
    }

    NetworkConnection* ensureFacade(NetworkConnectionHandle handle)
    {
        if (!store.isValidConnection(handle)) {
            return nullptr;
        }
        if (NetworkConnection* existing = findFacade(handle)) {
            return existing;
        }
        NetworkConnection* conn = Detail::ConnectionFacadeAccess::createStoreBacked(&store, handle, owner, owner);
        facades[handle.index] = FacadeSlot{handle.generation, conn};
        return conn;
    }

    NetworkConnection* facadeForHandle(NetworkConnectionHandle handle)
    {
        if (NetworkConnection* live = ensureFacade(handle)) {
            return live;
        }
        for (RemovingConnectionEntry* e = removingHead; e != nullptr; e = e->next) {
            if (e->handle == handle) {
                if (!e->facade) {
                    e->facade = Detail::ConnectionFacadeAccess::createDetached(e->hot, e->cold, owner);
                }
                return e->facade;
            }
        }
        return nullptr;
    }

    NetworkConnection* takeFacade(NetworkConnectionHandle handle)
    {
        const auto it = facades.find(handle.index);
        if (it == facades.end() || it->second.generation != handle.generation) {
            return nullptr;
        }
        NetworkConnection* conn = it->second.conn;
        facades.erase(it);
        return conn;
    }

    void detachAllFacades(bool scheduleDelete)
    {
        auto oldFacades = std::move(facades);
        facades.clear();
        for (const auto& [slotIdx, slot] : oldFacades) {
            if (!slot.conn) {
                continue;
            }
            const NetworkConnectionHandle h{slotIdx, slot.generation};
            const ConnectionHot hot = store.isValidConnection(h) ? *store.connectionHot(h) : ConnectionHot{};
            const ConnectionCold cold = store.isValidConnection(h) ? *store.connectionCold(h) : ConnectionCold{};
            Detail::ConnectionFacadeAccess::detachWithSnapshot(slot.conn, hot, cold);
            if (scheduleDelete) {
                slot.conn->deleteLater();
            }
        }
    }

    void requestConnectionSettings(NetworkConnectionHandle handle)
    {
        if (!bus.isConnected() || !store.isValidConnection(handle)) {
            return;
        }
        const QString path = store.connectionCold(handle)->dbusPath;
        const quint64 modelGen = generation;
        PhosphorDBus::Client client(bus, QLatin1String(kService), path, &lcNetworkConnectionModel());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kConnIface), QStringLiteral("GetSettings")), owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, handle, modelGen](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             if (modelGen != generation || !store.isValidConnection(handle)) {
                                 return;
                             }
                             const QDBusPendingReply<> reply = *call;
                             if (reply.isError()) {
                                 qCDebug(lcNetworkConnectionModel)
                                     << "GetSettings failed for" << store.connectionCold(handle)->dbusPath << ":"
                                     << reply.error().message();
                                 return;
                             }
                             const QVariantList replyArgs = reply.reply().arguments();
                             if (replyArgs.isEmpty() || !replyArgs.at(0).canConvert<QDBusArgument>()) {
                                 qCDebug(lcNetworkConnectionModel)
                                     << "GetSettings returned an unexpected reply shape for"
                                     << store.connectionCold(handle)->dbusPath;
                                 return;
                             }
                             const ParsedConnectionSettings parsed =
                                 parseConnectionSettingsArg(replyArgs.at(0).value<QDBusArgument>());
                             const ConnectionChangeMask mask =
                                 store.applyConnectionSettings(handle, parsed.id, parsed.uuid, parsed.connectionType,
                                                               parsed.ssid, parsed.security, parsed.autoConnect);
                             if (!mask.any()) {
                                 return;
                             }
                             QList<int> roles;
                             if (mask.has(ConnectionChangeMask::Id)) {
                                 roles.append(NetworkConnectionModel::IdRole);
                             }
                             if (mask.has(ConnectionChangeMask::Uuid)) {
                                 roles.append(NetworkConnectionModel::UuidRole);
                             }
                             if (mask.has(ConnectionChangeMask::ConnectionType)) {
                                 roles.append(NetworkConnectionModel::ConnectionTypeRole);
                             }
                             const QPointer<NetworkConnectionModel> selfGuard(owner);
                             const int row = indexOfHandle(handle);
                             if (row >= 0 && !roles.isEmpty()) {
                                 const QModelIndex idx = owner->index(row);
                                 Q_EMIT owner->dataChanged(idx, idx, roles);
                             }
                             if (!selfGuard) {
                                 return;
                             }
                             if (NetworkConnection* facade = findFacade(handle)) {
                                 Detail::ConnectionFacadeAccess::notifyChanges(facade, mask);
                             }
                         });
    }

    void refresh()
    {
        const quint64 gen = ++generation;
        PhosphorDBus::Client client(bus, QLatin1String(kService), QLatin1String(kSettingsPath),
                                    &lcNetworkConnectionModel());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kSettingsIface), QStringLiteral("ListConnections")), owner);
        QObject::connect(
            watcher, &QDBusPendingCallWatcher::finished, owner, [this, gen](QDBusPendingCallWatcher* call) {
                call->deleteLater();
                if (gen != generation) {
                    return;
                }
                const QDBusPendingReply<QList<QDBusObjectPath>> reply = *call;
                if (reply.isError()) {
                    qCWarning(lcNetworkConnectionModel) << "ListConnections failed:" << reply.error().message();
                    return;
                }
                const QPointer<NetworkConnectionModel> selfGuard(owner);
                const auto paths = reply.value();
                if (paths.isEmpty()) {
                    return;
                }
                store.reserveConnections(store.connectionCount() + static_cast<std::size_t>(paths.size()));
                handles.reserve(handles.size() + static_cast<std::size_t>(paths.size()));

                std::array<std::byte, 1024> stackBuf;
                std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
                std::pmr::vector<NetworkConnectionHandle> added(&arena);
                added.reserve(static_cast<std::size_t>(paths.size()));
                for (const QDBusObjectPath& p : paths) {
                    const QString path = p.path();
                    if (store.findConnectionByPath(path).isValid()) {
                        continue;
                    }
                    bool created = false;
                    const NetworkConnectionHandle handle = store.ensureConnection(path, &created);
                    if (created && handle.isValid()) {
                        added.push_back(handle);
                    }
                }
                if (added.empty()) {
                    return;
                }
                const int firstRow = static_cast<int>(handles.size());
                const int lastRow = firstRow + static_cast<int>(added.size()) - 1;
                owner->beginInsertRows({}, firstRow, lastRow);
                if (!selfGuard) {
                    return;
                }
                bool mutated = false;
                if (gen == generation) {
                    handles.insert(handles.end(), added.begin(), added.end());
                    mutated = true;
                }
                owner->endInsertRows();
                if (!selfGuard) {
                    return;
                }
                if (mutated) {
                    Q_EMIT owner->countChanged();
                }
                if (!selfGuard || gen != generation) {
                    return;
                }
                for (const NetworkConnectionHandle handle : added) {
                    requestConnectionSettings(handle);
                    if (!selfGuard || gen != generation) {
                        return;
                    }
                }
            });
    }

    void addConnection(const QString& path)
    {
        if (store.findConnectionByPath(path).isValid()) {
            return;
        }
        bool created = false;
        const NetworkConnectionHandle handle = store.ensureConnection(path, &created);
        if (!created) {
            return;
        }
        const QPointer<NetworkConnectionModel> selfGuard(owner);
        const quint64 modelGen = generation;
        const int row = static_cast<int>(handles.size());
        owner->beginInsertRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        const bool mutated = (generation == modelGen && store.isValidConnection(handle));
        if (mutated) {
            handles.push_back(handle);
        }
        owner->endInsertRows();
        if (!selfGuard) {
            return;
        }
        if (mutated) {
            Q_EMIT owner->countChanged();
            if (!selfGuard || generation != modelGen) {
                return;
            }
            requestConnectionSettings(handle);
        }
    }

    void removeConnection(const QString& path)
    {
        const NetworkConnectionHandle handle = store.findConnectionByPath(path);
        if (!handle.isValid()) {
            return;
        }
        const int row = indexOfHandle(handle);
        if (row < 0) {
            store.removeConnection(handle);
            return;
        }

        RemovingConnectionEntry entry;
        entry.handle = handle;
        entry.hot = *store.connectionHot(handle);
        entry.cold = *store.connectionCold(handle);
        entry.facade = takeFacade(handle);
        if (entry.facade) {
            Detail::ConnectionFacadeAccess::detachWithSnapshot(entry.facade, entry.hot, entry.cold);
        }

        const QPointer<NetworkConnectionModel> selfGuard(owner);
        const quint64 modelGen = generation;
        entry.next = removingHead;
        removingHead = &entry;
        store.removeConnection(handle);

        owner->beginRemoveRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        bool mutated = false;
        if (generation == modelGen) {
            const int curRow = indexOfHandle(handle);
            if (curRow >= 0) {
                handles.erase(handles.begin() + curRow);
                mutated = true;
            }
        }
        owner->endRemoveRows();
        if (!selfGuard) {
            return;
        }
        removingHead = entry.next;
        if (entry.facade) {
            entry.facade->deleteLater();
        }
        if (mutated) {
            Q_EMIT owner->countChanged();
        }
    }

    void resetAll()
    {
        const QPointer<NetworkConnectionModel> selfGuard(owner);
        const int prev = static_cast<int>(handles.size());
        if (prev > 0) {
            owner->beginResetModel();
            if (!selfGuard) {
                return;
            }
            detachAllFacades(/*scheduleDelete=*/true);
            handles.clear();
            store.clearConnections();
            owner->endResetModel();
            if (!selfGuard) {
                return;
            }
            Q_EMIT owner->countChanged();
        } else {
            detachAllFacades(/*scheduleDelete=*/true);
            store.clearConnections();
        }
    }
};

NetworkConnectionModel::NetworkConnectionModel(QObject* parent)
    : QAbstractListModel(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;

    if (!d->bus.isConnected()) {
        qCWarning(lcNetworkConnectionModel) << "system bus unavailable: NetworkManager settings not accessible";
        return;
    }

    const bool newOk =
        d->bus.connect(QLatin1String(kService), QLatin1String(kSettingsPath), QLatin1String(kSettingsIface),
                       QStringLiteral("NewConnection"), this, SLOT(_q_onNewConnection(QDBusObjectPath)));
    const bool removedOk =
        d->bus.connect(QLatin1String(kService), QLatin1String(kSettingsPath), QLatin1String(kSettingsIface),
                       QStringLiteral("ConnectionRemoved"), this, SLOT(_q_onConnectionRemoved(QDBusObjectPath)));
    const bool updatedOk = d->bus.connect(QLatin1String(kService), QString(), QLatin1String(kConnIface),
                                          QStringLiteral("Updated"), this, SLOT(_q_onConnectionUpdated(QDBusMessage)));
    if (!newOk || !removedOk || !updatedOk) {
        qCWarning(lcNetworkConnectionModel)
            << "subscription failed: new=" << newOk << " removed=" << removedOk << " updated=" << updatedOk;
    }

    auto* serviceWatcher =
        new QDBusServiceWatcher(QLatin1String(kService), d->bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(serviceWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString&, const QString&, const QString& newOwner) {
                ++d->generation;
                const QPointer<NetworkConnectionModel> selfGuard(this);
                d->resetAll();
                if (!selfGuard) {
                    return;
                }
                if (!newOwner.isEmpty()) {
                    d->refresh();
                }
            });
    d->refresh();
}

NetworkConnectionModel::~NetworkConnectionModel()
{
    if (d) {
        d->detachAllFacades(/*scheduleDelete=*/false);
    }
}

int NetworkConnectionModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(d->handles.size());
}

QVariant NetworkConnectionModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= d->handles.size()) {
        return {};
    }
    const NetworkConnectionHandle handle = d->handles[static_cast<std::size_t>(index.row())];
    const ConnectionCold* cold = d->store.connectionCold(handle);
    RemovingConnectionEntry* removing = nullptr;
    if (!cold) {
        for (RemovingConnectionEntry* e = d->removingHead; e != nullptr; e = e->next) {
            if (e->handle == handle) {
                removing = e;
                cold = &e->cold;
                break;
            }
        }
        if (!removing) {
            return {};
        }
    }

    switch (role) {
    case ConnectionRole: {
        NetworkConnection* conn = d->facadeForHandle(handle);
        return conn ? QVariant::fromValue<QObject*>(conn) : QVariant{};
    }
    case IdRole:
        return cold->id;
    case UuidRole:
        return cold->uuid;
    case ConnectionTypeRole:
        return cold->connectionType;
    default:
        return {};
    }
}

QHash<int, QByteArray> NetworkConnectionModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles{
        {ConnectionRole, QByteArrayLiteral("connection")},
        {IdRole, QByteArrayLiteral("id")},
        {UuidRole, QByteArrayLiteral("uuid")},
        {ConnectionTypeRole, QByteArrayLiteral("connectionType")},
    };
    return kRoles;
}

NetworkConnection* NetworkConnectionModel::connectionAt(int index) const
{
    if (index < 0 || static_cast<std::size_t>(index) >= d->handles.size()) {
        return nullptr;
    }
    const NetworkConnectionHandle handle = d->handles[static_cast<std::size_t>(index)];
    return d->facadeForHandle(handle);
}

void NetworkConnectionModel::_q_onNewConnection(const QDBusObjectPath& path)
{
    d->addConnection(path.path());
}

void NetworkConnectionModel::_q_onConnectionRemoved(const QDBusObjectPath& path)
{
    d->removeConnection(path.path());
}

void NetworkConnectionModel::_q_onConnectionUpdated(const QDBusMessage& message)
{
    const NetworkConnectionHandle handle = d->store.findConnectionByPath(message.path());
    if (handle.isValid()) {
        d->requestConnectionSettings(handle);
    }
}

namespace Detail {

void ConnectionModelAccess::onFacadeDestroyed(NetworkConnectionModel* model, NetworkConnectionHandle handle,
                                              NetworkConnection* facade)
{
    if (!model || !model->d) {
        return;
    }
    const auto it = model->d->facades.find(handle.index);
    if (it != model->d->facades.end() && it->second.generation == handle.generation && it->second.conn == facade) {
        model->d->facades.erase(it);
    }
}

} // namespace Detail

} // namespace PhosphorServiceNetwork
