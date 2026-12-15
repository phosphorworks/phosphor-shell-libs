// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceBluetooth/phosphorservicebluetooth_export.h>

#include <PhosphorServiceBluetooth/BluetoothAdapter.h>
#include <PhosphorServiceBluetooth/BluetoothHost.h>
#include <PhosphorServiceBluetooth/BluetoothStore.h>

#include <QAbstractListModel>

#include <vector>

namespace PhosphorServiceBluetooth {

/// List model over a BluetoothHost's adapters backed directly by BluetoothStore.
class PHOSPHORSERVICEBLUETOOTH_EXPORT BluetoothAdapterModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(BluetoothAdapterModel)
    Q_PROPERTY(PhosphorServiceBluetooth::BluetoothHost* host READ host WRITE setHost NOTIFY hostChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        AdapterRole = Qt::UserRole + 1,
        AddressRole,
        NameRole,
        AliasRole,
        PoweredRole,
        DiscoverableRole,
        PairableRole,
        DiscoveringRole,
    };
    Q_ENUM(Roles)

    explicit BluetoothAdapterModel(QObject* parent = nullptr);
    ~BluetoothAdapterModel() override;

    [[nodiscard]] BluetoothHost* host() const;
    void setHost(BluetoothHost* host);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
    void hostChanged();
    void countChanged();

private:
    friend class BluetoothHost;

    void onHandleAdded(BluetoothAdapterHandle handle);
    void onHandleRemoved(BluetoothAdapterHandle handle, uint32_t rowHint);
    void onHandleChanged(BluetoothAdapterHandle handle, uint32_t rowHint, BluetoothAdapterChangeFlags changes);
    void onHostDestroyed();

    BluetoothHost* m_host = nullptr;
    std::vector<BluetoothAdapterHandle> m_handles;
};

} // namespace PhosphorServiceBluetooth
