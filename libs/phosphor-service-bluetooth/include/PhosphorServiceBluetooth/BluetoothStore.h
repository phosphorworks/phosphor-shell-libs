// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceBluetooth/phosphorservicebluetooth_export.h>

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <optional>
#include <vector>

namespace PhosphorServiceBluetooth {

class BluetoothAdapter;
class BluetoothAdapterModel;
class BluetoothDevice;
class BluetoothDeviceModel;
class BluetoothHost;

/// Generational handle into the adapter slot map of a BluetoothStore.
struct BluetoothAdapterHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const BluetoothAdapterHandle& other) const noexcept = default;
};

/// Generational handle into the device slot map of a BluetoothStore.
struct BluetoothDeviceHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const BluetoothDeviceHandle& other) const noexcept = default;
};

/// Compact boolean state bits stored in the hot adapter SoA table.
enum BluetoothAdapterFlag : uint8_t {
    AdapterFlagNone = 0,
    AdapterFlagPowered = 1u << 0,
    AdapterFlagDiscoverable = 1u << 1,
    AdapterFlagPairable = 1u << 2,
    AdapterFlagDiscovering = 1u << 3,
};

/// Bitmask describing which adapter fields changed during a property update.
enum BluetoothAdapterChangeFlag : uint16_t {
    AdapterChangeNone = 0,
    AdapterChangeAddress = 1u << 0,
    AdapterChangeName = 1u << 1,
    AdapterChangeAlias = 1u << 2,
    AdapterChangePowered = 1u << 3,
    AdapterChangeDiscoverable = 1u << 4,
    AdapterChangePairable = 1u << 5,
    AdapterChangeDiscovering = 1u << 6,
};
using BluetoothAdapterChangeFlags = uint16_t;

/// Compact boolean state bits stored in the hot device SoA table.
enum BluetoothDeviceFlag : uint8_t {
    DeviceFlagNone = 0,
    DeviceFlagPaired = 1u << 0,
    DeviceFlagTrusted = 1u << 1,
    DeviceFlagBlocked = 1u << 2,
    DeviceFlagConnected = 1u << 3,
};

/// Bitmask describing which device fields changed during a property update.
enum BluetoothDeviceChangeFlag : uint16_t {
    DeviceChangeNone = 0,
    DeviceChangeAddress = 1u << 0,
    DeviceChangeName = 1u << 1,
    DeviceChangeAlias = 1u << 2,
    DeviceChangeIcon = 1u << 3,
    DeviceChangePaired = 1u << 4,
    DeviceChangeTrusted = 1u << 5,
    DeviceChangeBlocked = 1u << 6,
    DeviceChangeConnected = 1u << 7,
    DeviceChangeRssi = 1u << 8,
    DeviceChangeBatteryPercentage = 1u << 9,
    DeviceChangeAdapter = 1u << 10,
    DeviceChangeUuids = 1u << 11,
};
using BluetoothDeviceChangeFlags = uint16_t;

/// Cold adapter strings kept separate from hot adapter lookup and flag columns.
struct BluetoothAdapterCold
{
    QString dbusPath;
    QString address;
    QString name;
    QString alias;
};

/// Cold device strings and UUID list kept separate from hot RSSI, battery, and flag columns.
struct BluetoothDeviceCold
{
    QString dbusPath;
    QString address;
    QString name;
    QString alias;
    QString icon;
    QString adapterPath;
    QStringList uuids;
};

/**
 * @brief Data-oriented state store for BlueZ adapters and devices.
 *
 * Holds no QObject, no D-Bus sockets, and no Qt signals. Live adapters and
 * devices reside in separate generational slot maps with Structure-of-Arrays
 * (SoA) hot/cold separation:
 *
 * - Hot adapter arrays: handles, D-Bus path hashes, and 1-byte state flags.
 * - Hot device arrays: handles, D-Bus path hashes, adapter-path hashes,
 *   1-byte state flags, RSSI readings, and battery percentages.
 * - Cold arrays: D-Bus paths, addresses, names, aliases, icons, and UUID lists.
 *
 * Batch queries (`collectDevicesUnderAdapterPath`, `collectDevicesForAdapter`)
 * write into caller-provided `std::pmr::vector` scratch buffers so steady-state
 * discovery updates, filtering, and cascade lookups allocate zero heap memory.
 */
class PHOSPHORSERVICEBLUETOOTH_EXPORT BluetoothStore
{
public:
    BluetoothStore() = default;
    BluetoothStore(const BluetoothStore&) = delete;
    BluetoothStore& operator=(const BluetoothStore&) = delete;
    BluetoothStore(BluetoothStore&&) noexcept = default;
    BluetoothStore& operator=(BluetoothStore&&) noexcept = default;

    /// Pre-allocate adapter slot, hot, cold, and order tables for @p capacity adapters.
    void reserveAdapters(uint32_t capacity);
    /// Pre-allocate device slot, hot, cold, and order tables for @p capacity devices.
    void reserveDevices(uint32_t capacity);

    [[nodiscard]] uint32_t adapterCount() const noexcept;
    [[nodiscard]] uint32_t deviceCount() const noexcept;
    [[nodiscard]] bool isAlive(BluetoothAdapterHandle handle) const noexcept;
    [[nodiscard]] bool isAlive(BluetoothDeviceHandle handle) const noexcept;

    [[nodiscard]] const std::vector<BluetoothAdapterHandle>& orderedAdapters() const noexcept;
    [[nodiscard]] const std::vector<BluetoothDeviceHandle>& orderedDevices() const noexcept;
    [[nodiscard]] BluetoothAdapterHandle adapterAtRow(uint32_t row) const noexcept;
    [[nodiscard]] BluetoothDeviceHandle deviceAtRow(uint32_t row) const noexcept;
    [[nodiscard]] uint32_t rowOf(BluetoothAdapterHandle handle) const noexcept;
    [[nodiscard]] uint32_t rowOf(BluetoothDeviceHandle handle) const noexcept;

    /// Add an adapter with @p dbusPath and initial properties.
    /// Returns an invalid handle when @p dbusPath is empty or already present.
    [[nodiscard]] BluetoothAdapterHandle addAdapter(const QString& dbusPath, const QVariantMap& initialProperties = {});
    /// Remove a live adapter. Returns false when @p handle is stale.
    bool removeAdapter(BluetoothAdapterHandle handle) noexcept;
    /// Locate a live adapter by D-Bus object path using hot hash pre-filtering.
    [[nodiscard]] BluetoothAdapterHandle findAdapterByPath(const QString& dbusPath) const noexcept;

    /// Add a device with @p dbusPath and initial properties.
    /// Returns an invalid handle when @p dbusPath is empty or already present.
    [[nodiscard]] BluetoothDeviceHandle addDevice(const QString& dbusPath, const QVariantMap& initialProperties = {});
    /// Remove a live device. Returns false when @p handle is stale.
    bool removeDevice(BluetoothDeviceHandle handle) noexcept;
    /// Locate a live device by D-Bus object path using hot hash pre-filtering.
    [[nodiscard]] BluetoothDeviceHandle findDeviceByPath(const QString& dbusPath) const noexcept;

    /// Collect all live devices whose D-Bus path starts with `@p adapterPath + '/'`.
    void collectDevicesUnderAdapterPath(const QString& adapterPath, std::pmr::vector<BluetoothDeviceHandle>& out) const;

    /// Collect live devices whose `adapterPath` equals @p adapterPath, in discovery order.
    /// An empty @p adapterPath collects all live devices.
    void collectDevicesForAdapter(const QString& adapterPath, std::pmr::vector<BluetoothDeviceHandle>& out) const;

    /// Apply Adapter1 properties in a single pass.
    [[nodiscard]] BluetoothAdapterChangeFlags applyAdapterProperties(BluetoothAdapterHandle handle,
                                                                     const QVariantMap& props);

    /// Apply Device1 properties in a single pass.
    [[nodiscard]] BluetoothDeviceChangeFlags applyDeviceProperties(BluetoothDeviceHandle handle,
                                                                   const QVariantMap& props);

    /// Apply Battery1 properties (empty map resets battery percentage to -1).
    [[nodiscard]] bool applyDeviceBattery(BluetoothDeviceHandle handle, const QVariantMap& props) noexcept;

    /// Clear invalidated Device1 properties (resets RSSI to 0 when listed).
    [[nodiscard]] BluetoothDeviceChangeFlags clearInvalidatedDeviceProperties(BluetoothDeviceHandle handle,
                                                                              const QStringList& invalidated) noexcept;

    /// Remove all adapters and devices while keeping reserved container capacity.
    void clear() noexcept;

    // ─── Hot and cold accessors ──────────────────────────────────────────────
    /// Adapter state flags, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<uint8_t> adapterFlags(BluetoothAdapterHandle handle) const noexcept;
    /// Pointer to the cold adapter record, or nullptr when @p handle is stale.
    [[nodiscard]] const BluetoothAdapterCold* adapterCold(BluetoothAdapterHandle handle) const noexcept;

    /// Device state flags, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<uint8_t> deviceFlags(BluetoothDeviceHandle handle) const noexcept;
    /// Device RSSI reading, or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<int> deviceRssi(BluetoothDeviceHandle handle) const noexcept;
    /// Device battery percentage (-1 when unavailable), or std::nullopt when @p handle is stale.
    [[nodiscard]] std::optional<int> deviceBatteryPercentage(BluetoothDeviceHandle handle) const noexcept;
    /// Pointer to the cold device record, or nullptr when @p handle is stale.
    [[nodiscard]] const BluetoothDeviceCold* deviceCold(BluetoothDeviceHandle handle) const noexcept;

private:
    friend class BluetoothAdapter;
    friend class BluetoothAdapterModel;
    friend class BluetoothDevice;
    friend class BluetoothDeviceModel;
    friend class BluetoothHost;

    enum SlotState : uint8_t {
        SlotFree = 0,
        SlotAlive = 1,
    };

    struct Slot
    {
        uint32_t generation = 1;
        uint32_t denseIndex = BluetoothAdapterHandle::kInvalidIndex;
        uint8_t state = SlotFree;
    };

    [[nodiscard]] uint32_t resolveAdapterDense(BluetoothAdapterHandle handle) const noexcept
    {
        if (handle.index >= m_adapterSlots.size() || handle.generation == 0)
            return BluetoothAdapterHandle::kInvalidIndex;
        const Slot& slot = m_adapterSlots[handle.index];
        if (slot.state != SlotAlive || slot.generation != handle.generation)
            return BluetoothAdapterHandle::kInvalidIndex;
        return slot.denseIndex;
    }

    [[nodiscard]] uint32_t resolveDeviceDense(BluetoothDeviceHandle handle) const noexcept
    {
        if (handle.index >= m_deviceSlots.size() || handle.generation == 0)
            return BluetoothDeviceHandle::kInvalidIndex;
        const Slot& slot = m_deviceSlots[handle.index];
        if (slot.state != SlotAlive || slot.generation != handle.generation)
            return BluetoothDeviceHandle::kInvalidIndex;
        return slot.denseIndex;
    }

    [[nodiscard]] uint8_t adapterFlagsAtDense(uint32_t dense) const noexcept
    {
        return m_adapterFlags[dense];
    }
    [[nodiscard]] const BluetoothAdapterCold& adapterColdAtDense(uint32_t dense) const noexcept
    {
        return m_adapterCold[dense];
    }

    [[nodiscard]] uint8_t deviceFlagsAtDense(uint32_t dense) const noexcept
    {
        return m_deviceFlags[dense];
    }
    [[nodiscard]] int deviceRssiAtDense(uint32_t dense) const noexcept
    {
        return m_deviceRssi[dense];
    }
    [[nodiscard]] int deviceBatteryAtDense(uint32_t dense) const noexcept
    {
        return static_cast<int>(m_deviceBattery[dense]);
    }
    [[nodiscard]] std::size_t deviceAdapterHashAtDense(uint32_t dense) const noexcept
    {
        return m_deviceAdapterPathHashes[dense];
    }
    [[nodiscard]] const BluetoothDeviceCold& deviceColdAtDense(uint32_t dense) const noexcept
    {
        return m_deviceCold[dense];
    }

    void ensureAdapterInsertCapacity();
    void ensureDeviceInsertCapacity();
    [[nodiscard]] BluetoothAdapterHandle allocateAdapterSlot(uint32_t denseIndex) noexcept;
    [[nodiscard]] BluetoothDeviceHandle allocateDeviceSlot(uint32_t denseIndex) noexcept;
    void removeAdapterDense(uint32_t denseIndex) noexcept;
    void removeDeviceDense(uint32_t denseIndex) noexcept;

    // Adapter tables.
    std::vector<Slot> m_adapterSlots;
    std::vector<uint32_t> m_adapterFreeSlots;
    std::vector<BluetoothAdapterHandle> m_adapterHandles;
    std::vector<std::size_t> m_adapterPathHashes;
    std::vector<uint8_t> m_adapterFlags;
    std::vector<BluetoothAdapterCold> m_adapterCold;
    std::vector<BluetoothAdapterHandle> m_adapterOrder;

    // Device tables.
    std::vector<Slot> m_deviceSlots;
    std::vector<uint32_t> m_deviceFreeSlots;
    std::vector<BluetoothDeviceHandle> m_deviceHandles;
    std::vector<std::size_t> m_devicePathHashes;
    std::vector<std::size_t> m_deviceAdapterPathHashes;
    std::vector<uint8_t> m_deviceFlags;
    std::vector<int32_t> m_deviceRssi;
    std::vector<int8_t> m_deviceBattery;
    std::vector<BluetoothDeviceCold> m_deviceCold;
    std::vector<BluetoothDeviceHandle> m_deviceOrder;
};

} // namespace PhosphorServiceBluetooth
