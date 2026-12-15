// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceBluetooth/phosphorservicebluetooth_export.h>

#include <PhosphorServiceBluetooth/BluetoothStore.h>

#include <QDBusMessage>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <memory>

class QDBusConnection;

namespace PhosphorServiceBluetooth {

class BluetoothAdapter;
class BluetoothAdapterModel;
class BluetoothAgent;
class BluetoothDevice;
class BluetoothDeviceModel;

/**
 * @brief Facade over `org.bluez` that enumerates adapters and devices.
 *
 * Built on `PhosphorDBus::ObjectManager` pointed at the BlueZ root (`/`).
 * Adapter and device state lives in the QObject-free `BluetoothStore`, while
 * `BluetoothAdapter` and `BluetoothDevice` QObject facades materialize lazily
 * on demand. When an adapter goes away, its devices are dropped as well.
 *
 * Stays inert when the bus is unavailable.
 */
class PHOSPHORSERVICEBLUETOOTH_EXPORT BluetoothHost : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int adapterCount READ adapterCount NOTIFY adapterCountChanged)
    Q_PROPERTY(int deviceCount READ deviceCount NOTIFY deviceCountChanged)
    Q_PROPERTY(PhosphorServiceBluetooth::BluetoothAgent* agent READ agent CONSTANT)

public:
    /// Observes the system bus's `org.bluez` (the production wiring).
    explicit BluetoothHost(QObject* parent = nullptr);

    /// Observes @p service on @p connection.
    BluetoothHost(QDBusConnection connection, QString service, QObject* parent = nullptr);

    ~BluetoothHost() override;
    Q_INVOKABLE void refresh();

    [[nodiscard]] QList<BluetoothAdapter*> adapters() const;
    [[nodiscard]] QList<BluetoothDevice*> devices() const;
    [[nodiscard]] int adapterCount() const;
    [[nodiscard]] int deviceCount() const;

    /// Read-only access to the underlying data-oriented adapter and device store.
    [[nodiscard]] const BluetoothStore& store() const noexcept;

    /// The pairing agent registered with BlueZ (KeyboardDisplay capability).
    [[nodiscard]] BluetoothAgent* agent() const;

    /// Adapter or device at @p index, or nullptr when out of range.
    [[nodiscard]] Q_INVOKABLE PhosphorServiceBluetooth::BluetoothAdapter* adapterAt(int index) const;
    [[nodiscard]] Q_INVOKABLE PhosphorServiceBluetooth::BluetoothDevice* deviceAt(int index) const;

Q_SIGNALS:
    void adapterAdded(PhosphorServiceBluetooth::BluetoothAdapter* adapter);
    void adapterRemoved(PhosphorServiceBluetooth::BluetoothAdapter* adapter);
    void deviceAdded(PhosphorServiceBluetooth::BluetoothDevice* device);
    void deviceRemoved(PhosphorServiceBluetooth::BluetoothDevice* device);
    void adapterCountChanged();
    void deviceCountChanged();

private Q_SLOTS:
    void _q_onPropertiesChanged(const QString& interfaceName, const QVariantMap& changed,
                                const QStringList& invalidated, const QDBusMessage& msg);

private:
    friend class BluetoothAdapter;
    friend class BluetoothAdapterModel;
    friend class BluetoothDevice;
    friend class BluetoothDeviceModel;

    Q_DISABLE_COPY_MOVE(BluetoothHost)
    class Private;
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceBluetooth
