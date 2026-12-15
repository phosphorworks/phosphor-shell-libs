// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "bluetoothhost_p.h"

#include <QHashFunctions>
#include <QPointer>

#include <algorithm>

namespace PhosphorServiceBluetooth {

BluetoothDeviceModel::BluetoothDeviceModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

BluetoothDeviceModel::~BluetoothDeviceModel()
{
    if (m_host)
        m_host->d->removeDeviceModel(this);
}

BluetoothHost* BluetoothDeviceModel::host() const
{
    return m_host;
}

void BluetoothDeviceModel::setHost(BluetoothHost* host)
{
    if (m_host == host)
        return;

    const QPointer<BluetoothDeviceModel> selfGuard(this);
    const QPointer<BluetoothHost> nextHost(host);
    const int previousCount = static_cast<int>(m_handles.size());
    beginResetModel();
    if (!selfGuard)
        return;
    if (m_host)
        m_host->d->removeDeviceModel(this);
    m_host = nextHost.data();
    populateHandles();
    if (m_host)
        m_host->d->addDeviceModel(this);
    endResetModel();
    if (!selfGuard)
        return;

    const int newCount = static_cast<int>(m_handles.size());
    Q_EMIT hostChanged();
    if (!selfGuard)
        return;
    if (previousCount != newCount)
        Q_EMIT countChanged();
}

BluetoothAdapter* BluetoothDeviceModel::adapter() const
{
    return m_adapterFilter;
}

void BluetoothDeviceModel::setAdapter(BluetoothAdapter* adapter)
{
    if (m_adapterFilter == adapter)
        return;

    const QPointer<BluetoothDeviceModel> selfGuard(this);
    const QPointer<BluetoothAdapter> nextAdapter(adapter);
    const int previousCount = static_cast<int>(m_handles.size());
    beginResetModel();
    if (!selfGuard)
        return;
    if (m_adapterFilter)
        disconnect(m_adapterFilter, &QObject::destroyed, this, nullptr);
    m_adapterFilter = nextAdapter.data();
    if (m_adapterFilter) {
        m_adapterFilterPath = m_adapterFilter->dbusPath();
        m_adapterFilterHash = m_adapterFilterPath.isEmpty() ? 0u : qHash(m_adapterFilterPath);
        connect(m_adapterFilter, &QObject::destroyed, this, [this]() {
            setAdapter(nullptr);
        });
    } else {
        m_adapterFilterPath.clear();
        m_adapterFilterHash = 0;
    }
    populateHandles();
    endResetModel();
    if (!selfGuard)
        return;

    const int newCount = static_cast<int>(m_handles.size());
    Q_EMIT adapterChanged();
    if (!selfGuard)
        return;
    if (previousCount != newCount)
        Q_EMIT countChanged();
}

int BluetoothDeviceModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_handles.size());
}

QVariant BluetoothDeviceModel::data(const QModelIndex& index, int role) const
{
    if (!m_host || !index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= m_handles.size())
        return {};

    const BluetoothDeviceHandle handle = m_handles[static_cast<std::size_t>(index.row())];
    const BluetoothStore& store = m_host->store();
    const uint32_t dense = store.resolveDeviceDense(handle);
    if (dense != BluetoothDeviceHandle::kInvalidIndex) {
        switch (role) {
        case DeviceRole:
            return QVariant::fromValue<QObject*>(m_host->d->ensureDeviceFacade(handle));
        case AddressRole:
            return store.deviceColdAtDense(dense).address;
        case NameRole:
            return store.deviceColdAtDense(dense).name;
        case AliasRole:
            return store.deviceColdAtDense(dense).alias;
        case IconRole:
            return store.deviceColdAtDense(dense).icon;
        case PairedRole:
            return (store.deviceFlagsAtDense(dense) & DeviceFlagPaired) != 0;
        case TrustedRole:
            return (store.deviceFlagsAtDense(dense) & DeviceFlagTrusted) != 0;
        case BlockedRole:
            return (store.deviceFlagsAtDense(dense) & DeviceFlagBlocked) != 0;
        case ConnectedRole:
            return (store.deviceFlagsAtDense(dense) & DeviceFlagConnected) != 0;
        case RssiRole:
            return store.deviceRssiAtDense(dense);
        case AdapterRole:
            return store.deviceColdAtDense(dense).adapterPath;
        case UuidsRole:
            return store.deviceColdAtDense(dense).uuids;
        default:
            return {};
        }
    }

    if (auto* removing = m_host->d->findRemovingDevice(handle)) {
        switch (role) {
        case DeviceRole:
            return QVariant::fromValue<QObject*>(m_host->d->ensureRemovingDeviceFacade(removing));
        case AddressRole:
            return removing->cold.address;
        case NameRole:
            return removing->cold.name;
        case AliasRole:
            return removing->cold.alias;
        case IconRole:
            return removing->cold.icon;
        case PairedRole:
            return (removing->flags & DeviceFlagPaired) != 0;
        case TrustedRole:
            return (removing->flags & DeviceFlagTrusted) != 0;
        case BlockedRole:
            return (removing->flags & DeviceFlagBlocked) != 0;
        case ConnectedRole:
            return (removing->flags & DeviceFlagConnected) != 0;
        case RssiRole:
            return removing->rssi;
        case AdapterRole:
            return removing->cold.adapterPath;
        case UuidsRole:
            return removing->cold.uuids;
        default:
            return {};
        }
    }

    return {};
}

QHash<int, QByteArray> BluetoothDeviceModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles = {
        {DeviceRole, QByteArrayLiteral("device")},       {AddressRole, QByteArrayLiteral("address")},
        {NameRole, QByteArrayLiteral("name")},           {AliasRole, QByteArrayLiteral("alias")},
        {IconRole, QByteArrayLiteral("icon")},           {PairedRole, QByteArrayLiteral("paired")},
        {TrustedRole, QByteArrayLiteral("trusted")},     {BlockedRole, QByteArrayLiteral("blocked")},
        {ConnectedRole, QByteArrayLiteral("connected")}, {RssiRole, QByteArrayLiteral("rssi")},
        {AdapterRole, QByteArrayLiteral("adapter")},     {UuidsRole, QByteArrayLiteral("uuids")},
    };
    return kRoles;
}

bool BluetoothDeviceModel::acceptsHandle(BluetoothDeviceHandle handle) const noexcept
{
    if (!m_host || !handle.isValid())
        return false;
    if (!m_adapterFilter)
        return true;
    const BluetoothStore& store = m_host->store();
    const uint32_t dense = store.resolveDeviceDense(handle);
    if (dense == BluetoothDeviceHandle::kInvalidIndex)
        return false;
    return store.deviceAdapterHashAtDense(dense) == m_adapterFilterHash
        && store.deviceColdAtDense(dense).adapterPath == m_adapterFilterPath;
}

void BluetoothDeviceModel::populateHandles()
{
    m_handles.clear();
    if (!m_host)
        return;

    const BluetoothStore& store = m_host->store();
    const auto& ordered = store.orderedDevices();
    if (!m_adapterFilter) {
        m_handles.assign(ordered.begin(), ordered.end());
        return;
    }

    m_handles.reserve(ordered.size());
    for (const BluetoothDeviceHandle handle : ordered) {
        const uint32_t dense = store.resolveDeviceDense(handle);
        if (dense != BluetoothDeviceHandle::kInvalidIndex
            && store.deviceAdapterHashAtDense(dense) == m_adapterFilterHash
            && store.deviceColdAtDense(dense).adapterPath == m_adapterFilterPath) {
            m_handles.push_back(handle);
        }
    }
}

void BluetoothDeviceModel::onHandleAdded(BluetoothDeviceHandle handle)
{
    if (!acceptsHandle(handle))
        return;
    if (std::find(m_handles.cbegin(), m_handles.cend(), handle) != m_handles.cend())
        return;

    const QPointer<BluetoothDeviceModel> selfGuard(this);
    const BluetoothHost* expectedHost = m_host;
    const int row = static_cast<int>(m_handles.size());
    beginInsertRows({}, row, row);
    if (!selfGuard)
        return;
    const bool mutated = (m_host == expectedHost && acceptsHandle(handle));
    if (mutated)
        m_handles.push_back(handle);
    endInsertRows();
    if (!selfGuard)
        return;
    if (mutated)
        Q_EMIT countChanged();
}

void BluetoothDeviceModel::onHandleRemoved(BluetoothDeviceHandle handle, uint32_t rowHint)
{
    std::size_t row = m_handles.size();
    if (!m_adapterFilter && rowHint < m_handles.size() && m_handles[rowHint] == handle) {
        row = rowHint;
    } else {
        const auto it = std::find(m_handles.cbegin(), m_handles.cend(), handle);
        if (it == m_handles.cend())
            return;
        row = static_cast<std::size_t>(it - m_handles.cbegin());
    }

    const QPointer<BluetoothDeviceModel> selfGuard(this);
    const BluetoothHost* expectedHost = m_host;
    const int rowInt = static_cast<int>(row);
    beginRemoveRows({}, rowInt, rowInt);
    if (!selfGuard)
        return;
    bool mutated = false;
    if (m_host == expectedHost && row < m_handles.size() && m_handles[row] == handle) {
        m_handles.erase(m_handles.begin() + static_cast<std::ptrdiff_t>(row));
        mutated = true;
    } else if (m_host == expectedHost) {
        const auto it = std::find(m_handles.begin(), m_handles.end(), handle);
        if (it != m_handles.end()) {
            m_handles.erase(it);
            mutated = true;
        }
    }
    endRemoveRows();
    if (!selfGuard)
        return;
    if (mutated)
        Q_EMIT countChanged();
}

void BluetoothDeviceModel::onHandleChanged(BluetoothDeviceHandle handle, uint32_t rowHint,
                                           BluetoothDeviceChangeFlags changes)
{
    const BluetoothDeviceChangeFlags modelChanges =
        static_cast<BluetoothDeviceChangeFlags>(changes & ~static_cast<uint16_t>(DeviceChangeBatteryPercentage));
    if (modelChanges == DeviceChangeNone)
        return;

    std::size_t row = m_handles.size();
    if (!m_adapterFilter && rowHint < m_handles.size() && m_handles[rowHint] == handle) {
        row = rowHint;
    } else {
        const auto it = std::find(m_handles.cbegin(), m_handles.cend(), handle);
        if (it == m_handles.cend())
            return;
        row = static_cast<std::size_t>(it - m_handles.cbegin());
    }

    const QModelIndex idx = index(static_cast<int>(row));
    // Zero-allocation fast paths for frequent single-property scan updates.
    if (modelChanges == DeviceChangeRssi) {
        static const QList<int> kRssiRoles = {RssiRole};
        Q_EMIT dataChanged(idx, idx, kRssiRoles);
        return;
    }
    if (modelChanges == DeviceChangeConnected) {
        static const QList<int> kConnectedRoles = {ConnectedRole};
        Q_EMIT dataChanged(idx, idx, kConnectedRoles);
        return;
    }
    if (modelChanges == DeviceChangePaired) {
        static const QList<int> kPairedRoles = {PairedRole};
        Q_EMIT dataChanged(idx, idx, kPairedRoles);
        return;
    }

    QList<int> roles;
    roles.reserve(11);
    if ((modelChanges & DeviceChangeAddress) != 0)
        roles.append(AddressRole);
    if ((modelChanges & DeviceChangeName) != 0)
        roles.append(NameRole);
    if ((modelChanges & DeviceChangeAlias) != 0)
        roles.append(AliasRole);
    if ((modelChanges & DeviceChangeIcon) != 0)
        roles.append(IconRole);
    if ((modelChanges & DeviceChangePaired) != 0)
        roles.append(PairedRole);
    if ((modelChanges & DeviceChangeTrusted) != 0)
        roles.append(TrustedRole);
    if ((modelChanges & DeviceChangeBlocked) != 0)
        roles.append(BlockedRole);
    if ((modelChanges & DeviceChangeConnected) != 0)
        roles.append(ConnectedRole);
    if ((modelChanges & DeviceChangeRssi) != 0)
        roles.append(RssiRole);
    if ((modelChanges & DeviceChangeAdapter) != 0)
        roles.append(AdapterRole);
    if ((modelChanges & DeviceChangeUuids) != 0)
        roles.append(UuidsRole);
    if (!roles.isEmpty())
        Q_EMIT dataChanged(idx, idx, roles);
}

void BluetoothDeviceModel::onHostDestroyed()
{
    const QPointer<BluetoothDeviceModel> selfGuard(this);
    const int prev = static_cast<int>(m_handles.size());
    beginResetModel();
    if (!selfGuard)
        return;
    m_handles.clear();
    m_host = nullptr;
    endResetModel();
    if (!selfGuard)
        return;
    Q_EMIT hostChanged();
    if (!selfGuard)
        return;
    if (prev != 0)
        Q_EMIT countChanged();
}

} // namespace PhosphorServiceBluetooth
