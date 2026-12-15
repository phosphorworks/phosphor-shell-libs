// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/NetworkDeviceModel.h>

#include "networkinternal_p.h"

#include <QPointer>

#include <vector>

namespace PhosphorServiceNetwork {

class NetworkDeviceModel::Private
{
public:
    NetworkDeviceModel* owner = nullptr;
    QPointer<NetworkHost> host;
    quint64 generation = 0;
    std::vector<NetworkDeviceHandle> handles;

    [[nodiscard]] int indexOfHandle(NetworkDeviceHandle handle) const noexcept
    {
        for (std::size_t i = 0; i < handles.size(); ++i) {
            if (handles[i] == handle) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};

NetworkDeviceModel::NetworkDeviceModel(QObject* parent)
    : QAbstractListModel(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
}

NetworkDeviceModel::~NetworkDeviceModel()
{
    if (d && d->host) {
        Detail::HostAccess::unregisterDeviceModel(d->host, this);
    }
}

NetworkHost* NetworkDeviceModel::host() const
{
    return d->host;
}

void NetworkDeviceModel::setHost(NetworkHost* host)
{
    if (d->host == host) {
        return;
    }
    const QPointer<NetworkDeviceModel> selfGuard(this);
    const QPointer<NetworkHost> nextHost(host);
    const quint64 opGen = ++d->generation;
    const int previousCount = static_cast<int>(d->handles.size());

    beginResetModel();
    if (!selfGuard || d->generation != opGen) {
        return;
    }
    if (d->host) {
        Detail::HostAccess::unregisterDeviceModel(d->host, this);
    }
    d->host = nextHost;
    d->handles.clear();
    if (d->host) {
        const auto hostHandles = Detail::HostAccess::store(d->host).deviceHandles();
        d->handles.assign(hostHandles.begin(), hostHandles.end());
        Detail::HostAccess::registerDeviceModel(d->host, this);
    }
    const int newCount = static_cast<int>(d->handles.size());
    endResetModel();
    if (!selfGuard || d->generation != opGen) {
        return;
    }
    Q_EMIT hostChanged();
    if (!selfGuard || d->generation != opGen) {
        return;
    }
    if (previousCount != newCount) {
        Q_EMIT countChanged();
    }
}

int NetworkDeviceModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(d->handles.size());
}

QVariant NetworkDeviceModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= d->handles.size() || !d->host) {
        return {};
    }
    const NetworkDeviceHandle handle = d->handles[static_cast<std::size_t>(index.row())];
    const NetworkStore& store = Detail::HostAccess::store(d->host);

    const DeviceHot* hot = store.deviceHot(handle);
    const DeviceCold* cold = store.deviceCold(handle);
    const RemovingDeviceEntry* removing = nullptr;
    if (!hot || !cold) {
        removing = Detail::HostAccess::findRemovingDevice(d->host, handle);
        if (!removing) {
            return {};
        }
        hot = &removing->hot;
        cold = &removing->cold;
    }

    switch (role) {
    case DeviceRole: {
        NetworkDevice* dev = removing
            ? Detail::HostAccess::ensureRemovingDeviceFacade(d->host, const_cast<RemovingDeviceEntry*>(removing))
            : Detail::HostAccess::ensureDeviceFacade(d->host, handle);
        return dev ? QVariant::fromValue<QObject*>(dev) : QVariant{};
    }
    case InterfaceNameRole:
        return cold->interfaceName;
    case DeviceTypeRole:
        return static_cast<int>(hot->deviceType);
    case StateRole:
        return static_cast<int>(hot->state);
    case ManagedRole:
        return hot->managed;
    default:
        return {};
    }
}

QHash<int, QByteArray> NetworkDeviceModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles{
        {DeviceRole, QByteArrayLiteral("device")},         {InterfaceNameRole, QByteArrayLiteral("interfaceName")},
        {DeviceTypeRole, QByteArrayLiteral("deviceType")}, {StateRole, QByteArrayLiteral("deviceState")},
        {ManagedRole, QByteArrayLiteral("managed")},
    };
    return kRoles;
}

namespace Detail {

void DeviceModelObserverAccess::onDeviceAdded(NetworkDeviceModel* model, NetworkHost* expectedHost,
                                              NetworkDeviceHandle handle)
{
    if (!model || model->d->host != expectedHost || !handle.isValid()) {
        return;
    }
    if (model->d->indexOfHandle(handle) >= 0) {
        return;
    }
    const QPointer<NetworkDeviceModel> selfGuard(model);
    const int row = static_cast<int>(model->d->handles.size());
    model->beginInsertRows({}, row, row);
    if (!selfGuard) {
        return;
    }
    const bool mutated = (model->d->host == expectedHost);
    if (mutated) {
        model->d->handles.push_back(handle);
    }
    model->endInsertRows();
    if (!selfGuard) {
        return;
    }
    if (mutated) {
        Q_EMIT model->countChanged();
    }
}

void DeviceModelObserverAccess::onDeviceRemoved(NetworkDeviceModel* model, NetworkHost* expectedHost,
                                                NetworkDeviceHandle handle)
{
    if (!model || model->d->host != expectedHost) {
        return;
    }
    const int row = model->d->indexOfHandle(handle);
    if (row < 0) {
        return;
    }
    const QPointer<NetworkDeviceModel> selfGuard(model);
    model->beginRemoveRows({}, row, row);
    if (!selfGuard) {
        return;
    }
    bool mutated = false;
    if (model->d->host == expectedHost) {
        const int curRow = model->d->indexOfHandle(handle);
        if (curRow >= 0) {
            model->d->handles.erase(model->d->handles.begin() + curRow);
            mutated = true;
        }
    }
    model->endRemoveRows();
    if (!selfGuard) {
        return;
    }
    if (mutated) {
        Q_EMIT model->countChanged();
    }
}

void DeviceModelObserverAccess::onDeviceChanged(NetworkDeviceModel* model, NetworkHost* expectedHost,
                                                NetworkDeviceHandle handle, DeviceChangeMask mask)
{
    if (!model || model->d->host != expectedHost) {
        return;
    }
    QList<int> roles;
    if (mask.has(DeviceChangeMask::InterfaceName)) {
        roles.append(NetworkDeviceModel::InterfaceNameRole);
    }
    if (mask.has(DeviceChangeMask::DeviceType)) {
        roles.append(NetworkDeviceModel::DeviceTypeRole);
    }
    if (mask.has(DeviceChangeMask::State)) {
        roles.append(NetworkDeviceModel::StateRole);
    }
    if (mask.has(DeviceChangeMask::Managed)) {
        roles.append(NetworkDeviceModel::ManagedRole);
    }
    if (roles.isEmpty()) {
        return;
    }
    const int row = model->d->indexOfHandle(handle);
    if (row >= 0) {
        const QModelIndex idx = model->index(row);
        Q_EMIT model->dataChanged(idx, idx, roles);
    }
}

void DeviceModelObserverAccess::onHostDestroyed(NetworkDeviceModel* model, NetworkHost* expectedHost)
{
    if (!model || model->d->host != expectedHost) {
        return;
    }
    const QPointer<NetworkDeviceModel> selfGuard(model);
    const quint64 opGen = ++model->d->generation;
    const int previousCount = static_cast<int>(model->d->handles.size());
    model->beginResetModel();
    if (!selfGuard || model->d->generation != opGen || model->d->host != expectedHost) {
        return;
    }
    model->d->handles.clear();
    model->d->host = nullptr;
    model->endResetModel();
    if (!selfGuard || model->d->generation != opGen) {
        return;
    }
    Q_EMIT model->hostChanged();
    if (!selfGuard || model->d->generation != opGen) {
        return;
    }
    if (previousCount != 0) {
        Q_EMIT model->countChanged();
    }
}

} // namespace Detail

} // namespace PhosphorServiceNetwork
