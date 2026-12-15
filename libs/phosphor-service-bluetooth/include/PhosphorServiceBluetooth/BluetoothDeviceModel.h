// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceBluetooth/phosphorservicebluetooth_export.h>

#include <PhosphorServiceBluetooth/BluetoothAdapter.h>
#include <PhosphorServiceBluetooth/BluetoothDevice.h>
#include <PhosphorServiceBluetooth/BluetoothHost.h>
#include <PhosphorServiceBluetooth/BluetoothStore.h>

#include <QAbstractListModel>

#include <cstddef>
#include <vector>

namespace PhosphorServiceBluetooth {

/// List model over a BluetoothHost's devices backed directly by BluetoothStore,
/// optionally filtered to a single adapter.
class PHOSPHORSERVICEBLUETOOTH_EXPORT BluetoothDeviceModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(BluetoothDeviceModel)
    Q_PROPERTY(PhosphorServiceBluetooth::BluetoothHost* host READ host WRITE setHost NOTIFY hostChanged)
    Q_PROPERTY(PhosphorServiceBluetooth::BluetoothAdapter* adapter READ adapter WRITE setAdapter NOTIFY adapterChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        DeviceRole = Qt::UserRole + 1,
        AddressRole,
        NameRole,
        AliasRole,
        IconRole,
        PairedRole,
        TrustedRole,
        BlockedRole,
        ConnectedRole,
        RssiRole,
        AdapterRole,
        UuidsRole,
    };
    Q_ENUM(Roles)

    explicit BluetoothDeviceModel(QObject* parent = nullptr);
    ~BluetoothDeviceModel() override;

    [[nodiscard]] BluetoothHost* host() const;
    void setHost(BluetoothHost* host);

    /// Adapter filter. Null shows every device across all adapters.
    [[nodiscard]] BluetoothAdapter* adapter() const;
    void setAdapter(BluetoothAdapter* adapter);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
    void hostChanged();
    void adapterChanged();
    void countChanged();

private:
    friend class BluetoothHost;

    void populateHandles();
    [[nodiscard]] bool acceptsHandle(BluetoothDeviceHandle handle) const noexcept;
    void onHandleAdded(BluetoothDeviceHandle handle);
    void onHandleRemoved(BluetoothDeviceHandle handle, uint32_t rowHint);
    void onHandleChanged(BluetoothDeviceHandle handle, uint32_t rowHint, BluetoothDeviceChangeFlags changes);
    void onHostDestroyed();

    BluetoothHost* m_host = nullptr;
    BluetoothAdapter* m_adapterFilter = nullptr;
    QString m_adapterFilterPath;
    std::size_t m_adapterFilterHash = 0;
    std::vector<BluetoothDeviceHandle> m_handles;
};

} // namespace PhosphorServiceBluetooth
