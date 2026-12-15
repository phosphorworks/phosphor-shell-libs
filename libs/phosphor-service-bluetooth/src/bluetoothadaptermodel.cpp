// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "bluetoothhost_p.h"

#include <QPointer>

#include <algorithm>

namespace PhosphorServiceBluetooth {

BluetoothAdapterModel::BluetoothAdapterModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

BluetoothAdapterModel::~BluetoothAdapterModel()
{
    if (m_host)
        m_host->d->removeAdapterModel(this);
}

BluetoothHost* BluetoothAdapterModel::host() const
{
    return m_host;
}

void BluetoothAdapterModel::setHost(BluetoothHost* host)
{
    if (m_host == host)
        return;

    const QPointer<BluetoothAdapterModel> selfGuard(this);
    const QPointer<BluetoothHost> nextHost(host);
    const int previousCount = static_cast<int>(m_handles.size());
    beginResetModel();
    if (!selfGuard)
        return;
    if (m_host)
        m_host->d->removeAdapterModel(this);
    m_host = nextHost.data();
    m_handles.clear();
    if (m_host) {
        const auto& ordered = m_host->store().orderedAdapters();
        m_handles.assign(ordered.begin(), ordered.end());
        m_host->d->addAdapterModel(this);
    }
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

int BluetoothAdapterModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_handles.size());
}

QVariant BluetoothAdapterModel::data(const QModelIndex& index, int role) const
{
    if (!m_host || !index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= m_handles.size())
        return {};

    const BluetoothAdapterHandle handle = m_handles[static_cast<std::size_t>(index.row())];
    const BluetoothStore& store = m_host->store();
    const uint32_t dense = store.resolveAdapterDense(handle);
    if (dense != BluetoothAdapterHandle::kInvalidIndex) {
        switch (role) {
        case AdapterRole:
            return QVariant::fromValue<QObject*>(m_host->d->ensureAdapterFacade(handle));
        case AddressRole:
            return store.adapterColdAtDense(dense).address;
        case NameRole:
            return store.adapterColdAtDense(dense).name;
        case AliasRole:
            return store.adapterColdAtDense(dense).alias;
        case PoweredRole:
            return (store.adapterFlagsAtDense(dense) & AdapterFlagPowered) != 0;
        case DiscoverableRole:
            return (store.adapterFlagsAtDense(dense) & AdapterFlagDiscoverable) != 0;
        case PairableRole:
            return (store.adapterFlagsAtDense(dense) & AdapterFlagPairable) != 0;
        case DiscoveringRole:
            return (store.adapterFlagsAtDense(dense) & AdapterFlagDiscovering) != 0;
        default:
            return {};
        }
    }

    if (auto* removing = m_host->d->findRemovingAdapter(handle)) {
        switch (role) {
        case AdapterRole:
            return QVariant::fromValue<QObject*>(m_host->d->ensureRemovingAdapterFacade(removing));
        case AddressRole:
            return removing->cold.address;
        case NameRole:
            return removing->cold.name;
        case AliasRole:
            return removing->cold.alias;
        case PoweredRole:
            return (removing->flags & AdapterFlagPowered) != 0;
        case DiscoverableRole:
            return (removing->flags & AdapterFlagDiscoverable) != 0;
        case PairableRole:
            return (removing->flags & AdapterFlagPairable) != 0;
        case DiscoveringRole:
            return (removing->flags & AdapterFlagDiscovering) != 0;
        default:
            return {};
        }
    }

    return {};
}

QHash<int, QByteArray> BluetoothAdapterModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles = {
        {AdapterRole, QByteArrayLiteral("adapter")},   {AddressRole, QByteArrayLiteral("address")},
        {NameRole, QByteArrayLiteral("name")},         {AliasRole, QByteArrayLiteral("alias")},
        {PoweredRole, QByteArrayLiteral("powered")},   {DiscoverableRole, QByteArrayLiteral("discoverable")},
        {PairableRole, QByteArrayLiteral("pairable")}, {DiscoveringRole, QByteArrayLiteral("discovering")},
    };
    return kRoles;
}

void BluetoothAdapterModel::onHandleAdded(BluetoothAdapterHandle handle)
{
    if (!handle.isValid())
        return;
    if (std::find(m_handles.cbegin(), m_handles.cend(), handle) != m_handles.cend())
        return;

    const QPointer<BluetoothAdapterModel> selfGuard(this);
    const BluetoothHost* expectedHost = m_host;
    const int row = static_cast<int>(m_handles.size());
    beginInsertRows({}, row, row);
    if (!selfGuard)
        return;
    const bool mutated = (m_host == expectedHost);
    if (mutated)
        m_handles.push_back(handle);
    endInsertRows();
    if (!selfGuard)
        return;
    if (mutated)
        Q_EMIT countChanged();
}

void BluetoothAdapterModel::onHandleRemoved(BluetoothAdapterHandle handle, uint32_t rowHint)
{
    std::size_t row = m_handles.size();
    if (rowHint < m_handles.size() && m_handles[rowHint] == handle) {
        row = rowHint;
    } else {
        const auto it = std::find(m_handles.cbegin(), m_handles.cend(), handle);
        if (it == m_handles.cend())
            return;
        row = static_cast<std::size_t>(it - m_handles.cbegin());
    }

    const QPointer<BluetoothAdapterModel> selfGuard(this);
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

void BluetoothAdapterModel::onHandleChanged(BluetoothAdapterHandle handle, uint32_t rowHint,
                                            BluetoothAdapterChangeFlags changes)
{
    if (changes == AdapterChangeNone)
        return;

    std::size_t row = m_handles.size();
    if (rowHint < m_handles.size() && m_handles[rowHint] == handle) {
        row = rowHint;
    } else {
        const auto it = std::find(m_handles.cbegin(), m_handles.cend(), handle);
        if (it == m_handles.cend())
            return;
        row = static_cast<std::size_t>(it - m_handles.cbegin());
    }

    const QModelIndex idx = index(static_cast<int>(row));
    if (changes == AdapterChangePowered) {
        static const QList<int> kPoweredRoles = {PoweredRole};
        Q_EMIT dataChanged(idx, idx, kPoweredRoles);
        return;
    }
    if (changes == AdapterChangeDiscovering) {
        static const QList<int> kDiscoveringRoles = {DiscoveringRole};
        Q_EMIT dataChanged(idx, idx, kDiscoveringRoles);
        return;
    }

    QList<int> roles;
    roles.reserve(7);
    if ((changes & AdapterChangeAddress) != 0)
        roles.append(AddressRole);
    if ((changes & AdapterChangeName) != 0)
        roles.append(NameRole);
    if ((changes & AdapterChangeAlias) != 0)
        roles.append(AliasRole);
    if ((changes & AdapterChangePowered) != 0)
        roles.append(PoweredRole);
    if ((changes & AdapterChangeDiscoverable) != 0)
        roles.append(DiscoverableRole);
    if ((changes & AdapterChangePairable) != 0)
        roles.append(PairableRole);
    if ((changes & AdapterChangeDiscovering) != 0)
        roles.append(DiscoveringRole);
    if (!roles.isEmpty())
        Q_EMIT dataChanged(idx, idx, roles);
}

void BluetoothAdapterModel::onHostDestroyed()
{
    const QPointer<BluetoothAdapterModel> selfGuard(this);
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
