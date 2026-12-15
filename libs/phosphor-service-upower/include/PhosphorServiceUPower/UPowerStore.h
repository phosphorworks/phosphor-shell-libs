// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceUPower/phosphorserviceupower_export.h>

#include <QHash>
#include <QString>
#include <QStringView>
#include <QVariantMap>

#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace PhosphorServiceUPower {

/// Generational handle identifying a device slot inside `UPowerStore`.
struct UPowerDeviceHandle
{
    uint32_t index = 0;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return generation != 0u;
    }

    constexpr bool operator==(const UPowerDeviceHandle&) const noexcept = default;
};

/// Wire-compatible UPower device state stored in `UPowerDeviceHot`.
enum class UPowerDeviceState : uint8_t {
    Unknown = 0,
    Charging = 1,
    Discharging = 2,
    Empty = 3,
    FullyCharged = 4,
    PendingCharge = 5,
    PendingDischarge = 6,
};

/// Wire-compatible UPower 1.0 device type stored in `UPowerDeviceHot`.
enum class UPowerDeviceType : uint8_t {
    Unknown = 0,
    LinePower = 1,
    Battery = 2,
    Ups = 3,
    Monitor = 4,
    Mouse = 5,
    Keyboard = 6,
    Pda = 7,
    Phone = 8,
    MediaPlayer = 9,
    Tablet = 10,
    Computer = 11,
    GamingInput = 12,
    Pen = 13,
    Touchpad = 14,
    Modem = 15,
    Network = 16,
    Headset = 17,
    Speakers = 18,
    Headphones = 19,
    Video = 20,
    OtherAudio = 21,
    RemoteControl = 22,
    Printer = 23,
    Scanner = 24,
    Camera = 25,
    Wearable = 26,
    Toy = 27,
    BluetoothGeneric = 28,
};

/// Bit flags for `UPowerDeviceHot`.
enum UPowerDeviceFlag : uint8_t {
    UPowerDeviceFlagNone = 0u,
    UPowerDeviceFlagPowerSupply = 1u << 0,
    UPowerDeviceFlagIsPresent = 1u << 1,
    UPowerDeviceFlagInList = 1u << 2,
    UPowerDeviceFlagDisplayDevice = 1u << 3,
};

/// Narrow change mask returned when applying a UPower device property batch.
enum UPowerDeviceChangeFlag : uint32_t {
    UPowerDeviceChangeNone = 0u,
    UPowerDeviceChangePercentage = 1u << 0,
    UPowerDeviceChangeState = 1u << 1,
    UPowerDeviceChangeType = 1u << 2,
    UPowerDeviceChangeTimeToEmpty = 1u << 3,
    UPowerDeviceChangeTimeToFull = 1u << 4,
    UPowerDeviceChangeEnergy = 1u << 5,
    UPowerDeviceChangeEnergyCapacity = 1u << 6,
    UPowerDeviceChangeEnergyFullDesign = 1u << 7,
    UPowerDeviceChangeEnergyRate = 1u << 8,
    UPowerDeviceChangeNativePath = 1u << 9,
    UPowerDeviceChangeModel = 1u << 10,
    UPowerDeviceChangeIconName = 1u << 11,
    UPowerDeviceChangePowerSupply = 1u << 12,
    UPowerDeviceChangeIsPresent = 1u << 13,
    UPowerDeviceChangeIsLaptopBattery = 1u << 14,
    UPowerDeviceChangeHealthPercentage = 1u << 15,

    UPowerDeviceModelRolesMask = UPowerDeviceChangePercentage | UPowerDeviceChangeState | UPowerDeviceChangeType
        | UPowerDeviceChangeIconName | UPowerDeviceChangeIsLaptopBattery,
};

using UPowerDeviceChangeMask = uint32_t;

/// Contiguous hot telemetry and status fields for one UPower device.
struct UPowerDeviceHot
{
    double percentage = 0.0;
    double energy = 0.0;
    double energyFull = 0.0;
    double energyFullDesign = 0.0;
    double energyRate = 0.0;
    int64_t timeToEmpty = 0;
    int64_t timeToFull = 0;
    UPowerDeviceState state = UPowerDeviceState::Unknown;
    UPowerDeviceType type = UPowerDeviceType::Unknown;
    uint8_t flags = UPowerDeviceFlagNone;
    uint8_t reserved = 0;
    uint32_t slotIndex = 0;

    [[nodiscard]] constexpr bool powerSupply() const noexcept
    {
        return (flags & UPowerDeviceFlagPowerSupply) != 0u;
    }

    [[nodiscard]] constexpr bool isPresent() const noexcept
    {
        return (flags & UPowerDeviceFlagIsPresent) != 0u;
    }

    [[nodiscard]] constexpr bool inList() const noexcept
    {
        return (flags & UPowerDeviceFlagInList) != 0u;
    }

    [[nodiscard]] constexpr bool isDisplayDevice() const noexcept
    {
        return (flags & UPowerDeviceFlagDisplayDevice) != 0u;
    }

    [[nodiscard]] constexpr bool isLaptopBattery() const noexcept
    {
        return type == UPowerDeviceType::Battery && powerSupply();
    }

    [[nodiscard]] constexpr double healthPercentage() const noexcept
    {
        if (energyFullDesign <= 0.0) {
            return 0.0;
        }
        const double health = (energyFull / energyFullDesign) * 100.0;
        constexpr double inf = std::numeric_limits<double>::infinity();
        if (!(health < inf && health > -inf)) {
            return 0.0;
        }
        return health;
    }
};

static_assert(sizeof(UPowerDeviceHot) == 64);

/// Cold string metadata for one UPower device.
struct UPowerDeviceCold
{
    QString dbusPath;
    QString nativePath;
    QString model;
    QString iconName;
};

/// QObject-free, D-Bus-free store for UPower host and device state.
///
/// Tracks enumerated devices and the aggregate display device in one
/// generational slot map with dense hot and cold arrays and single-pass
/// property batch updates.
class PHOSPHORSERVICEUPOWER_EXPORT UPowerStore
{
public:
    static constexpr uint32_t kInvalidDense = std::numeric_limits<uint32_t>::max();

    UPowerStore() = default;
    UPowerStore(const UPowerStore&) = delete;
    UPowerStore& operator=(const UPowerStore&) = delete;
    UPowerStore(UPowerStore&&) = delete;
    UPowerStore& operator=(UPowerStore&&) = delete;

    [[nodiscard]] bool onBattery() const noexcept
    {
        return m_onBattery;
    }
    [[nodiscard]] bool setOnBattery(bool value) noexcept;

    [[nodiscard]] bool isValid(UPowerDeviceHandle handle) const noexcept;
    [[nodiscard]] uint32_t slotCount() const noexcept
    {
        return static_cast<uint32_t>(m_denseHandles.size());
    }
    [[nodiscard]] uint32_t listCount() const noexcept
    {
        return static_cast<uint32_t>(m_listHandles.size());
    }
    [[nodiscard]] bool isEmpty() const noexcept
    {
        return m_denseHandles.empty();
    }

    [[nodiscard]] std::span<const UPowerDeviceHandle> handles() const noexcept
    {
        return m_denseHandles;
    }
    [[nodiscard]] std::span<const UPowerDeviceHandle> listHandles() const noexcept
    {
        return m_listHandles;
    }
    [[nodiscard]] std::span<const UPowerDeviceHot> hotSpan() const noexcept
    {
        return m_denseHot;
    }
    [[nodiscard]] std::span<const UPowerDeviceCold> coldSpan() const noexcept
    {
        return m_denseCold;
    }

    [[nodiscard]] uint32_t denseIndex(UPowerDeviceHandle handle) const noexcept;
    [[nodiscard]] UPowerDeviceHandle listHandleAt(uint32_t index) const noexcept;
    [[nodiscard]] UPowerDeviceHandle displayDeviceHandle() const noexcept
    {
        return m_displayDeviceHandle;
    }
    [[nodiscard]] const UPowerDeviceHot* hot(UPowerDeviceHandle handle) const noexcept;
    [[nodiscard]] const UPowerDeviceCold* cold(UPowerDeviceHandle handle) const noexcept;
    [[nodiscard]] UPowerDeviceHandle findByPath(const QString& path) const noexcept;

    /// Add a device path to the enumerated device list, reusing an existing
    /// display-device slot if present. Returns an invalid handle when the path
    /// is invalid or already in the list.
    [[nodiscard]] UPowerDeviceHandle addListDevice(const QString& path, bool* outCreatedSlot = nullptr);

    /// Remove a device path from the enumerated device list. When
    /// `deferSlotDestroy` is false (default), frees the slot immediately if it
    /// is not also held as the display device. When `deferSlotDestroy` is true,
    /// sets `*outShouldDestroySlot` and keeps the slot readable until the
    /// caller invokes `finalizeRemovedSlot()`.
    [[nodiscard]] bool removeListDevice(const QString& path, UPowerDeviceHandle* outRemovedHandle = nullptr,
                                        bool* outShouldDestroySlot = nullptr, bool deferSlotDestroy = false);

    /// Destroy a slot previously deferred by `removeListDevice(..., true)` if
    /// it is still neither in the list nor held as the display device.
    [[nodiscard]] bool finalizeRemovedSlot(UPowerDeviceHandle handle);

    /// Update the aggregate display device path. Invalid or empty paths clear
    /// the display device. Returns true when the display device changed.
    [[nodiscard]] bool setDisplayDevice(const QString& path, UPowerDeviceHandle* outOldHandle = nullptr,
                                        bool* outOldDestroyed = nullptr, bool* outNewCreated = nullptr);

    /// Apply a full `GetAll` or partial `PropertiesChanged` map to `handle` in
    /// one pass and return a bitmask of changed properties and derived fields.
    [[nodiscard]] UPowerDeviceChangeMask applyDeviceProperties(UPowerDeviceHandle handle, const QVariantMap& props);

    /// Clear all devices, release all handles, and reset `onBattery` to false.
    void clear();

    /// Return true when `path` is under `/org/freedesktop/UPower/devices/` with
    /// a non-empty device suffix.
    [[nodiscard]] static bool isValidDevicePath(QStringView path) noexcept;

    /// Single-pass property applier shared by `UPowerStore` and standalone
    /// `UPowerDevice` instances.
    [[nodiscard]] static UPowerDeviceChangeMask applyPropertiesToValues(UPowerDeviceHot& hot, UPowerDeviceCold& cold,
                                                                        const QVariantMap& props);

private:
    [[nodiscard]] UPowerDeviceHandle allocateSlot();
    [[nodiscard]] UPowerDeviceHandle createSlot(const QString& path, uint8_t initialFlags);
    void destroySlot(UPowerDeviceHandle handle);
    void releaseSlot(uint32_t slotIndex) noexcept;

    std::vector<uint32_t> m_slotGenerations;
    std::vector<uint32_t> m_slotToDense;
    std::vector<uint32_t> m_freeSlots;

    std::vector<UPowerDeviceHandle> m_denseHandles;
    std::vector<UPowerDeviceHot> m_denseHot;
    std::vector<UPowerDeviceCold> m_denseCold;

    std::vector<UPowerDeviceHandle> m_listHandles;
    UPowerDeviceHandle m_displayDeviceHandle;
    QHash<QString, UPowerDeviceHandle> m_pathToHandle;
    bool m_onBattery = false;
};

} // namespace PhosphorServiceUPower
