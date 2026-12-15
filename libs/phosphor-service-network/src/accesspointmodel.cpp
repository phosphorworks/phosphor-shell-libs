// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/AccessPointModel.h>

#include "networkinternal_p.h"

#include <PhosphorDBus/Client.h>

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLoggingCategory>
#include <QPointer>

#include <array>
#include <cstddef>
#include <memory_resource>
#include <unordered_map>
#include <vector>

Q_LOGGING_CATEGORY(lcAccessPointModel, "phosphor.service.network.apmodel")

namespace {
constexpr auto kService = "org.freedesktop.NetworkManager";
constexpr auto kWirelessIface = "org.freedesktop.NetworkManager.Device.Wireless";
constexpr auto kApIface = "org.freedesktop.NetworkManager.AccessPoint";
constexpr auto kPropsIface = "org.freedesktop.DBus.Properties";
} // namespace

namespace PhosphorServiceNetwork {

class AccessPointModel::Private
{
public:
    struct FacadeSlot
    {
        uint32_t generation = 0;
        AccessPoint* ap = nullptr;
    };

    AccessPointModel* owner = nullptr;
    QPointer<NetworkDevice> device;
    QString subscribedPath;
    bool propsSubscribed = false;
    QDBusConnection bus = QDBusConnection::systemBus();
    quint64 generation = 0;

    NetworkStore store;
    std::vector<AccessPointHandle> handles;
    std::unordered_map<uint32_t, FacadeSlot> facades;
    RemovingAccessPointEntry* removingHead = nullptr;

    [[nodiscard]] int indexOfHandle(AccessPointHandle handle) const noexcept
    {
        for (std::size_t i = 0; i < handles.size(); ++i) {
            if (handles[i] == handle) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    AccessPoint* findFacade(AccessPointHandle handle) const
    {
        const auto it = facades.find(handle.index);
        if (it == facades.end() || it->second.generation != handle.generation) {
            return nullptr;
        }
        return it->second.ap;
    }

    AccessPoint* ensureFacade(AccessPointHandle handle)
    {
        if (!store.isValidAccessPoint(handle)) {
            return nullptr;
        }
        if (AccessPoint* existing = findFacade(handle)) {
            return existing;
        }
        AccessPoint* ap = Detail::AccessPointFacadeAccess::createStoreBacked(&store, handle, owner, owner);
        facades[handle.index] = FacadeSlot{handle.generation, ap};
        return ap;
    }

    AccessPoint* facadeForHandle(AccessPointHandle handle)
    {
        if (AccessPoint* live = ensureFacade(handle)) {
            return live;
        }
        for (RemovingAccessPointEntry* e = removingHead; e != nullptr; e = e->next) {
            if (e->handle == handle) {
                if (!e->facade) {
                    e->facade = Detail::AccessPointFacadeAccess::createDetached(e->hot, e->cold, owner);
                }
                return e->facade;
            }
        }
        return nullptr;
    }

    AccessPoint* takeFacade(AccessPointHandle handle)
    {
        const auto it = facades.find(handle.index);
        if (it == facades.end() || it->second.generation != handle.generation) {
            return nullptr;
        }
        AccessPoint* ap = it->second.ap;
        facades.erase(it);
        return ap;
    }

    void detachAllFacades(bool scheduleDelete)
    {
        auto oldFacades = std::move(facades);
        facades.clear();
        for (const auto& [slotIdx, slot] : oldFacades) {
            if (!slot.ap) {
                continue;
            }
            const AccessPointHandle h{slotIdx, slot.generation};
            const AccessPointHot hot = store.isValidAccessPoint(h) ? *store.accessPointHot(h) : AccessPointHot{};
            const AccessPointCold cold = store.isValidAccessPoint(h) ? *store.accessPointCold(h) : AccessPointCold{};
            Detail::AccessPointFacadeAccess::detachWithSnapshot(slot.ap, hot, cold);
            if (scheduleDelete) {
                slot.ap->deleteLater();
            }
        }
    }

    void subscribe()
    {
        if (!device || !bus.isConnected()) {
            return;
        }
        const QString devPath = device->dbusPath();
        if (devPath.isEmpty()) {
            return;
        }
        subscribedPath = devPath;
        bus.connect(QLatin1String(kService), subscribedPath, QLatin1String(kWirelessIface),
                    QStringLiteral("AccessPointAdded"), owner, SLOT(_q_onAccessPointAdded(QDBusObjectPath)));
        bus.connect(QLatin1String(kService), subscribedPath, QLatin1String(kWirelessIface),
                    QStringLiteral("AccessPointRemoved"), owner, SLOT(_q_onAccessPointRemoved(QDBusObjectPath)));
        if (!propsSubscribed) {
            propsSubscribed = bus.connect(
                QLatin1String(kService), QString(), QLatin1String(kPropsIface), QStringLiteral("PropertiesChanged"),
                owner, SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList, QDBusMessage)));
        }
    }

    void unsubscribe()
    {
        if (bus.isConnected()) {
            if (!subscribedPath.isEmpty()) {
                bus.disconnect(QLatin1String(kService), subscribedPath, QLatin1String(kWirelessIface),
                               QStringLiteral("AccessPointAdded"), owner, SLOT(_q_onAccessPointAdded(QDBusObjectPath)));
                bus.disconnect(QLatin1String(kService), subscribedPath, QLatin1String(kWirelessIface),
                               QStringLiteral("AccessPointRemoved"), owner,
                               SLOT(_q_onAccessPointRemoved(QDBusObjectPath)));
            }
            if (propsSubscribed) {
                bus.disconnect(QLatin1String(kService), QString(), QLatin1String(kPropsIface),
                               QStringLiteral("PropertiesChanged"), owner,
                               SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList, QDBusMessage)));
            }
        }
        subscribedPath.clear();
        propsSubscribed = false;
    }

    void requestAccessPointAll(AccessPointHandle handle)
    {
        if (!bus.isConnected() || !store.isValidAccessPoint(handle)) {
            return;
        }
        const QString path = store.accessPointCold(handle)->dbusPath;
        const quint64 modelGen = generation;
        PhosphorDBus::Client client(bus, QLatin1String(kService), path, &lcAccessPointModel());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kApIface)}), owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, handle, modelGen](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             if (modelGen != generation || !store.isValidAccessPoint(handle)) {
                                 return;
                             }
                             const QDBusPendingReply<QVariantMap> reply = *call;
                             if (reply.isError()) {
                                 qCDebug(lcAccessPointModel)
                                     << "GetAll failed for" << store.accessPointCold(handle)->dbusPath << ":"
                                     << reply.error().message();
                                 return;
                             }
                             applyAccessPointProps(handle, reply.value());
                         });
    }

    void applyAccessPointProps(AccessPointHandle handle, const QVariantMap& props)
    {
        const AccessPointChangeMask mask = store.applyAccessPointProperties(handle, props);
        if (!mask.any()) {
            return;
        }
        QList<int> roles;
        if (mask.has(AccessPointChangeMask::Ssid)) {
            roles.append(AccessPointModel::SsidRole);
        }
        if (mask.has(AccessPointChangeMask::Strength)) {
            roles.append(AccessPointModel::StrengthRole);
        }
        if (mask.has(AccessPointChangeMask::Frequency)) {
            roles.append(AccessPointModel::FrequencyRole);
        }
        if (mask.has(AccessPointChangeMask::Bssid)) {
            roles.append(AccessPointModel::BssidRole);
        }
        if (mask.has(AccessPointChangeMask::Security)) {
            roles.append(AccessPointModel::SecurityRole);
            roles.append(AccessPointModel::SecuredRole);
        }
        const QPointer<AccessPointModel> selfGuard(owner);
        const int row = indexOfHandle(handle);
        if (row >= 0 && !roles.isEmpty()) {
            const QModelIndex idx = owner->index(row);
            Q_EMIT owner->dataChanged(idx, idx, roles);
        }
        if (!selfGuard) {
            return;
        }
        if (AccessPoint* facade = findFacade(handle)) {
            Detail::AccessPointFacadeAccess::notifyChanges(facade, mask);
        }
    }

    void rebuild()
    {
        if (!device || !bus.isConnected() || device->dbusPath().isEmpty()) {
            return;
        }
        PhosphorDBus::Client client(bus, QLatin1String(kService), device->dbusPath(), &lcAccessPointModel());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kWirelessIface), QStringLiteral("GetAllAccessPoints")), owner);
        const QPointer<NetworkDevice> queried = device;
        const quint64 modelGen = generation;
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, queried, modelGen](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             const QDBusPendingReply<QList<QDBusObjectPath>> reply = *call;
                             if (reply.isError()) {
                                 qCDebug(lcAccessPointModel) << "GetAllAccessPoints failed:" << reply.error().message();
                                 return;
                             }
                             if (modelGen != generation || !device || device != queried) {
                                 return;
                             }
                             const QPointer<AccessPointModel> selfGuard(owner);
                             const auto paths = reply.value();
                             if (paths.isEmpty()) {
                                 return;
                             }
                             store.reserveAccessPoints(store.accessPointCount()
                                                       + static_cast<std::size_t>(paths.size()));
                             handles.reserve(handles.size() + static_cast<std::size_t>(paths.size()));

                             std::array<std::byte, 2048> stackBuf;
                             std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
                             std::pmr::vector<AccessPointHandle> added(&arena);
                             added.reserve(static_cast<std::size_t>(paths.size()));
                             for (const QDBusObjectPath& p : paths) {
                                 const QString path = p.path();
                                 if (store.findAccessPointByPath(path).isValid()) {
                                     continue;
                                 }
                                 bool created = false;
                                 const AccessPointHandle handle = store.ensureAccessPoint(path, &created);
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
                             if (modelGen == generation) {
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
                             if (!selfGuard || modelGen != generation) {
                                 return;
                             }
                             for (const AccessPointHandle handle : added) {
                                 requestAccessPointAll(handle);
                                 if (!selfGuard || modelGen != generation) {
                                     return;
                                 }
                             }
                         });
    }

    void addAccessPoint(const QString& path)
    {
        if (store.findAccessPointByPath(path).isValid()) {
            return;
        }
        bool created = false;
        const AccessPointHandle handle = store.ensureAccessPoint(path, &created);
        if (!created) {
            return;
        }
        const QPointer<AccessPointModel> selfGuard(owner);
        const quint64 modelGen = generation;
        const int row = static_cast<int>(handles.size());
        owner->beginInsertRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        const bool mutated = (generation == modelGen && store.isValidAccessPoint(handle));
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
            requestAccessPointAll(handle);
        }
    }

    void removeAccessPoint(const QString& path)
    {
        const AccessPointHandle handle = store.findAccessPointByPath(path);
        if (!handle.isValid()) {
            return;
        }
        const int row = indexOfHandle(handle);
        if (row < 0) {
            store.removeAccessPoint(handle);
            return;
        }

        RemovingAccessPointEntry entry;
        entry.handle = handle;
        entry.hot = *store.accessPointHot(handle);
        entry.cold = *store.accessPointCold(handle);
        entry.facade = takeFacade(handle);
        if (entry.facade) {
            Detail::AccessPointFacadeAccess::detachWithSnapshot(entry.facade, entry.hot, entry.cold);
        }

        const QPointer<AccessPointModel> selfGuard(owner);
        const quint64 modelGen = generation;
        entry.next = removingHead;
        removingHead = &entry;
        store.removeAccessPoint(handle);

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
};

AccessPointModel::AccessPointModel(QObject* parent)
    : QAbstractListModel(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
}

AccessPointModel::~AccessPointModel()
{
    if (d) {
        d->unsubscribe();
        d->detachAllFacades(/*scheduleDelete=*/false);
    }
}

NetworkDevice* AccessPointModel::device() const
{
    return d->device;
}

void AccessPointModel::setDevice(NetworkDevice* device)
{
    if (d->device == device) {
        return;
    }
    const QPointer<AccessPointModel> selfGuard(this);
    const QPointer<NetworkDevice> nextDevice(device);
    const int previousCount = static_cast<int>(d->handles.size());

    if (d->device) {
        d->unsubscribe();
        disconnect(d->device, nullptr, this, nullptr);
    }

    const quint64 opGen = ++d->generation;
    d->device = nullptr;
    if (previousCount > 0) {
        beginResetModel();
        if (!selfGuard || d->generation != opGen) {
            return;
        }
        d->device = nextDevice;
        d->detachAllFacades(/*scheduleDelete=*/true);
        d->handles.clear();
        d->store.clearAccessPoints();
        endResetModel();
        if (!selfGuard || d->generation != opGen) {
            return;
        }
    } else {
        d->device = nextDevice;
        d->detachAllFacades(/*scheduleDelete=*/true);
        d->store.clearAccessPoints();
    }

    if (d->device) {
        d->bus = Detail::DeviceFacadeAccess::busOf(d->device);
        connect(d->device, &QObject::destroyed, this, [this]() {
            const QPointer<AccessPointModel> guard(this);
            const quint64 destroyGen = ++d->generation;
            const int prev = static_cast<int>(d->handles.size());
            d->unsubscribe();
            d->device = nullptr;
            if (prev > 0) {
                beginResetModel();
                if (!guard || d->generation != destroyGen) {
                    return;
                }
                d->detachAllFacades(/*scheduleDelete=*/true);
                d->handles.clear();
                d->store.clearAccessPoints();
                endResetModel();
                if (!guard || d->generation != destroyGen) {
                    return;
                }
            } else {
                d->detachAllFacades(/*scheduleDelete=*/true);
                d->store.clearAccessPoints();
            }
            Q_EMIT deviceChanged();
            if (!guard || d->generation != destroyGen) {
                return;
            }
            if (prev > 0) {
                Q_EMIT countChanged();
            }
        });
        d->subscribe();
        d->rebuild();
    }

    Q_EMIT deviceChanged();
    if (!selfGuard || d->generation != opGen) {
        return;
    }
    if (previousCount != static_cast<int>(d->handles.size())) {
        Q_EMIT countChanged();
    }
}

int AccessPointModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(d->handles.size());
}

QVariant AccessPointModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= d->handles.size()) {
        return {};
    }
    const AccessPointHandle handle = d->handles[static_cast<std::size_t>(index.row())];
    const AccessPointHot* hot = d->store.accessPointHot(handle);
    const AccessPointCold* cold = d->store.accessPointCold(handle);
    RemovingAccessPointEntry* removing = nullptr;
    if (!hot || !cold) {
        for (RemovingAccessPointEntry* e = d->removingHead; e != nullptr; e = e->next) {
            if (e->handle == handle) {
                removing = e;
                hot = &e->hot;
                cold = &e->cold;
                break;
            }
        }
        if (!removing) {
            return {};
        }
    }

    switch (role) {
    case AccessPointRole: {
        AccessPoint* ap = d->facadeForHandle(handle);
        return ap ? QVariant::fromValue<QObject*>(ap) : QVariant{};
    }
    case SsidRole:
        return cold->ssid;
    case StrengthRole:
        return hot->strength;
    case FrequencyRole:
        return hot->frequency;
    case BssidRole:
        return cold->bssid;
    case SecurityRole:
        return NetworkStore::securityLabel(hot->securityKind);
    case SecuredRole:
        return hot->securityKind != SecurityKind::Open;
    default:
        return {};
    }
}

QHash<int, QByteArray> AccessPointModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles{
        {AccessPointRole, QByteArrayLiteral("accessPoint")},
        {SsidRole, QByteArrayLiteral("ssid")},
        {StrengthRole, QByteArrayLiteral("strength")},
        {FrequencyRole, QByteArrayLiteral("frequency")},
        {BssidRole, QByteArrayLiteral("bssid")},
        {SecurityRole, QByteArrayLiteral("security")},
        {SecuredRole, QByteArrayLiteral("secured")},
    };
    return kRoles;
}

AccessPoint* AccessPointModel::accessPointAt(int index) const
{
    if (index < 0 || static_cast<std::size_t>(index) >= d->handles.size()) {
        return nullptr;
    }
    const AccessPointHandle handle = d->handles[static_cast<std::size_t>(index)];
    return d->facadeForHandle(handle);
}

void AccessPointModel::_q_onAccessPointAdded(const QDBusObjectPath& path)
{
    d->addAccessPoint(path.path());
}

void AccessPointModel::_q_onAccessPointRemoved(const QDBusObjectPath& path)
{
    d->removeAccessPoint(path.path());
}

void AccessPointModel::_q_onPropertiesChanged(const QString& iface, const QVariantMap& changed,
                                              const QStringList& invalidated, const QDBusMessage& message)
{
    if (iface != QLatin1String(kApIface)) {
        return;
    }
    const AccessPointHandle handle = d->store.findAccessPointByPath(message.path());
    if (!handle.isValid()) {
        return;
    }
    const QPointer<AccessPointModel> selfGuard(this);
    d->applyAccessPointProps(handle, changed);
    if (!selfGuard) {
        return;
    }
    if (!invalidated.isEmpty()) {
        d->requestAccessPointAll(handle);
    }
}

namespace Detail {

void AccessPointModelAccess::onFacadeDestroyed(AccessPointModel* model, AccessPointHandle handle, AccessPoint* facade)
{
    if (!model || !model->d) {
        return;
    }
    const auto it = model->d->facades.find(handle.index);
    if (it != model->d->facades.end() && it->second.generation == handle.generation && it->second.ap == facade) {
        model->d->facades.erase(it);
    }
}

} // namespace Detail

} // namespace PhosphorServiceNetwork
