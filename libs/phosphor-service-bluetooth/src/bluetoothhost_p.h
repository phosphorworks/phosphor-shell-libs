// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceBluetooth/BluetoothAdapter.h>
#include <PhosphorServiceBluetooth/BluetoothAdapterModel.h>
#include <PhosphorServiceBluetooth/BluetoothAgent.h>
#include <PhosphorServiceBluetooth/BluetoothDevice.h>
#include <PhosphorServiceBluetooth/BluetoothDeviceModel.h>
#include <PhosphorServiceBluetooth/BluetoothHost.h>
#include <PhosphorServiceBluetooth/BluetoothStore.h>

#include <PhosphorDBus/ObjectManager.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QLoggingCategory>
#include <QPointer>

#include <memory>
#include <vector>

Q_DECLARE_LOGGING_CATEGORY(lcBluetoothHost)
Q_DECLARE_LOGGING_CATEGORY(lcBluetoothAdapter)
Q_DECLARE_LOGGING_CATEGORY(lcBluetoothDevice)

namespace PhosphorServiceBluetooth {

inline constexpr auto kDefaultBluezService = "org.bluez";
inline constexpr auto kRootPath = "/";
inline constexpr auto kManagerPath = "/org/bluez";
inline constexpr auto kAgentManagerIface = "org.bluez.AgentManager1";
inline constexpr auto kAdapterIface = "org.bluez.Adapter1";
inline constexpr auto kDeviceIface = "org.bluez.Device1";
inline constexpr auto kBatteryIface = "org.bluez.Battery1";
inline constexpr auto kPropsIface = "org.freedesktop.DBus.Properties";
inline constexpr auto kAgentCapability = "KeyboardDisplay";

class BluetoothHost::Private
{
public:
    struct RemovingAdapterEntry
    {
        BluetoothAdapterHandle handle;
        BluetoothAdapterCold cold;
        uint8_t flags = AdapterFlagNone;
        QPointer<BluetoothAdapter> facade;
        RemovingAdapterEntry* prev = nullptr;
    };

    struct RemovingDeviceEntry
    {
        BluetoothDeviceHandle handle;
        BluetoothDeviceCold cold;
        uint8_t flags = DeviceFlagNone;
        int rssi = 0;
        int batteryPercentage = -1;
        QPointer<BluetoothDevice> facade;
        RemovingDeviceEntry* prev = nullptr;
    };

    BluetoothHost* owner = nullptr;
    QDBusConnection bus;
    QString service;
    PhosphorDBus::ObjectManager* objectManager = nullptr;
    std::shared_ptr<BluetoothAgent> agent;
    BluetoothStore store;
    std::vector<BluetoothAdapter*> adapterFacades;
    std::vector<BluetoothDevice*> deviceFacades;
    std::vector<QPointer<BluetoothAdapterModel>> adapterModels;
    std::vector<QPointer<BluetoothDeviceModel>> deviceModels;
    RemovingAdapterEntry* removingAdapterHead = nullptr;
    RemovingDeviceEntry* removingDeviceHead = nullptr;
    bool busConnected = false;

    explicit Private(QDBusConnection connection)
        : bus(std::move(connection))
    {
    }

    void handleInterfacesAdded(const QString& path, const PhosphorDBus::InterfaceMap& interfaces);
    void handleInterfacesRemoved(const QString& path, const QStringList& interfaces);

    void addAdapter(const QString& path, const QVariantMap& properties);
    void removeAdapterHandle(BluetoothAdapterHandle handle);
    bool addDevice(const QString& path, const QVariantMap& properties, const QVariantMap* initialBattery = nullptr);
    void removeDeviceHandle(BluetoothDeviceHandle handle);
    void removeDevicesUnder(const QString& adapterPath);

    [[nodiscard]] BluetoothAdapter* adapterFacadeFor(BluetoothAdapterHandle handle) const noexcept;
    [[nodiscard]] BluetoothAdapter* ensureAdapterFacade(BluetoothAdapterHandle handle);
    [[nodiscard]] RemovingAdapterEntry* findRemovingAdapter(BluetoothAdapterHandle handle) const noexcept;
    [[nodiscard]] BluetoothAdapter* ensureRemovingAdapterFacade(RemovingAdapterEntry* entry);
    void clearAdapterFacadeSlot(BluetoothAdapterHandle handle, const BluetoothAdapter* expected) noexcept;

    [[nodiscard]] BluetoothDevice* deviceFacadeFor(BluetoothDeviceHandle handle) const noexcept;
    [[nodiscard]] BluetoothDevice* ensureDeviceFacade(BluetoothDeviceHandle handle);
    [[nodiscard]] RemovingDeviceEntry* findRemovingDevice(BluetoothDeviceHandle handle) const noexcept;
    [[nodiscard]] BluetoothDevice* ensureRemovingDeviceFacade(RemovingDeviceEntry* entry);
    void clearDeviceFacadeSlot(BluetoothDeviceHandle handle, const BluetoothDevice* expected) noexcept;

    void addAdapterModel(BluetoothAdapterModel* model);
    void removeAdapterModel(BluetoothAdapterModel* model) noexcept;
    void addDeviceModel(BluetoothDeviceModel* model);
    void removeDeviceModel(BluetoothDeviceModel* model) noexcept;

    void applyAdapterPropertiesChanged(BluetoothAdapterHandle handle, const QVariantMap& changed,
                                       const QStringList& invalidated);
    void applyDevicePropertiesChanged(BluetoothDeviceHandle handle, const QString& interfaceName,
                                      const QVariantMap& changed, const QStringList& invalidated);
    void applyDeviceBattery(BluetoothDeviceHandle handle, const QVariantMap& properties);

    void dispatchAdapterChanges(BluetoothAdapterHandle handle, BluetoothAdapterChangeFlags changes);
    void dispatchDeviceChanges(BluetoothDeviceHandle handle, BluetoothDeviceChangeFlags changes);

    void requestAdapterAll(BluetoothAdapterHandle handle, const QString& path);
    void requestDeviceAll(BluetoothDeviceHandle handle, const QString& path);

    void observe();
    void registerAgent();
    void detachAllFacades();
    void notifyHostDestroyed();
};

} // namespace PhosphorServiceBluetooth
