// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceBrightness/phosphorservicebrightness_export.h>

#include <QHash>
#include <QString>

#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace PhosphorServiceBrightness {

/// Generational handle identifying a device slot inside `BrightnessStore`.
struct BrightnessDeviceHandle
{
    uint32_t index = 0;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return generation != 0u;
    }

    constexpr bool operator==(const BrightnessDeviceHandle&) const noexcept = default;
};

/// Tagged device kind stored in `BrightnessDeviceHot`.
enum class BrightnessKind : uint8_t {
    Display = 0,
    Keyboard = 1,
    ExternalDisplay = 2,
};

/// Bit flags for `BrightnessDeviceHot`.
enum BrightnessDeviceFlag : uint8_t {
    BrightnessDeviceFlagNone = 0u,
    BrightnessDeviceFlagSysfs = 1u << 0,
};

/// Contiguous hot state for one brightness device.
struct BrightnessDeviceHot
{
    int32_t brightness = 0;
    int32_t maxBrightness = 0;
    BrightnessKind kind = BrightnessKind::Display;
    uint8_t flags = BrightnessDeviceFlagNone;
    uint16_t reserved = 0;
    uint32_t slotIndex = 0;

    [[nodiscard]] constexpr bool isSysfs() const noexcept
    {
        return (flags & BrightnessDeviceFlagSysfs) != 0u;
    }

    [[nodiscard]] constexpr double percentage() const noexcept
    {
        if (maxBrightness <= 0) {
            return 0.0;
        }
        const double ratio = static_cast<double>(brightness) / static_cast<double>(maxBrightness);
        if (ratio < 0.0) {
            return 0.0;
        }
        if (ratio > 1.0) {
            return 1.0;
        }
        return ratio;
    }
};

static_assert(sizeof(BrightnessDeviceHot) == 16);

/// Cold metadata and cached sysfs paths for one brightness device.
struct BrightnessDeviceCold
{
    QString id;
    QString name;
    QString sysfsDir;
    QString brightnessPath;
    std::string brightnessPathUtf8;
};

/// QObject-free, D-Bus-free, DDC-free store for brightness devices.
///
/// Holds devices in a generational slot map backed by dense hot and cold arrays.
/// Supports zero-allocation sysfs integer reads and deterministic sysfs
/// enumeration.
class PHOSPHORSERVICEBRIGHTNESS_EXPORT BrightnessStore
{
public:
    static constexpr uint32_t kInvalidDense = std::numeric_limits<uint32_t>::max();

    BrightnessStore() = default;
    BrightnessStore(const BrightnessStore&) = delete;
    BrightnessStore& operator=(const BrightnessStore&) = delete;
    BrightnessStore(BrightnessStore&&) = delete;
    BrightnessStore& operator=(BrightnessStore&&) = delete;

    [[nodiscard]] bool isValid(BrightnessDeviceHandle handle) const noexcept;
    [[nodiscard]] uint32_t count() const noexcept
    {
        return static_cast<uint32_t>(m_denseHandles.size());
    }
    [[nodiscard]] bool isEmpty() const noexcept
    {
        return m_denseHandles.empty();
    }
    [[nodiscard]] bool hasSysfsDevices() const noexcept
    {
        return m_sysfsCount > 0u;
    }

    [[nodiscard]] std::span<const BrightnessDeviceHandle> handles() const noexcept
    {
        return m_denseHandles;
    }
    [[nodiscard]] std::span<const BrightnessDeviceHot> hotSpan() const noexcept
    {
        return m_denseHot;
    }
    [[nodiscard]] std::span<const BrightnessDeviceCold> coldSpan() const noexcept
    {
        return m_denseCold;
    }

    [[nodiscard]] uint32_t denseIndex(BrightnessDeviceHandle handle) const noexcept;
    [[nodiscard]] BrightnessDeviceHandle handleAt(uint32_t denseIdx) const noexcept;
    [[nodiscard]] const BrightnessDeviceHot* hot(BrightnessDeviceHandle handle) const noexcept;
    [[nodiscard]] const BrightnessDeviceCold* cold(BrightnessDeviceHandle handle) const noexcept;
    [[nodiscard]] BrightnessDeviceHandle findById(const QString& id) const noexcept;
    [[nodiscard]] BrightnessDeviceHandle findByBrightnessPath(const QString& path) const noexcept;

    /// Insert a sysfs-backed device (Display or Keyboard). Returns an invalid
    /// handle when `name` is empty or already present.
    [[nodiscard]] BrightnessDeviceHandle addSysfsDevice(BrightnessKind kind, QString name, QString sysfsDir,
                                                        int32_t brightness, int32_t maxBrightness);

    /// Insert an external (DDC/CI) device. Clamps initial brightness when
    /// `maxBrightness > 0`. Returns an invalid handle when `id` is empty or
    /// already present.
    [[nodiscard]] BrightnessDeviceHandle addExternalDevice(QString id, QString name, int32_t brightness,
                                                           int32_t maxBrightness);

    /// Remove a device by generational handle while preserving dense order.
    /// Returns true if the handle was live.
    [[nodiscard]] bool removeDevice(BrightnessDeviceHandle handle);

    /// Update raw sysfs brightness (unclamped, matching sysfs semantics).
    /// Returns true when the cached value changed.
    [[nodiscard]] bool setSysfsBrightness(BrightnessDeviceHandle handle, int32_t value) noexcept;

    /// Update external-display brightness (drops when maxBrightness <= 0,
    /// clamps to [0, maxBrightness]). Returns true when the value changed.
    [[nodiscard]] bool applyExternalBrightness(BrightnessDeviceHandle handle, int32_t value) noexcept;

    /// Re-read the cached sysfs `brightness` attribute with zero heap
    /// allocation. Returns true when the cached value changed.
    [[nodiscard]] bool refreshSysfsDevice(BrightnessDeviceHandle handle) noexcept;

    /// Scan `<sysfsRoot>/class/backlight` and `<sysfsRoot>/class/leds`
    /// (`*::kbd_backlight` only) in sorted name order and insert all found
    /// devices. Appends added handles to `*addedOut` when non-null.
    [[nodiscard]] uint32_t enumerateSysfs(const QString& sysfsRoot,
                                          std::vector<BrightnessDeviceHandle>* addedOut = nullptr);

    /// Remove all devices and invalidate all existing handles.
    void clear();

    /// Return true when a `/sys/class/leds` entry name ends in `:<kbd_backlight>`
    /// (requires a colon prefix and exact `kbd_backlight` function segment).
    [[nodiscard]] static bool isKbdBacklightName(std::string_view name) noexcept;

    /// Read a base-10 integer from the first line of a sysfs attribute file
    /// using a stack buffer and zero heap allocation.
    [[nodiscard]] static bool readSysfsIntFile(const char* path, int32_t& outValue) noexcept;

    /// Clamp a requested brightness value into `[0, maxBrightness]`.
    [[nodiscard]] static int32_t clampBrightness(int32_t value, int32_t maxBrightness) noexcept;

    /// Convert a finite `[0.0, 1.0]` percentage into a rounded integer brightness
    /// in `[0, maxBrightness]`. Returns false when `maxBrightness <= 0` or
    /// `percentage` is non-finite.
    [[nodiscard]] static bool percentageToBrightness(double percentage, int32_t maxBrightness,
                                                     int32_t& outBrightness) noexcept;

    /// Compute clamped percentage in `[0.0, 1.0]`, returning `0.0` when
    /// `maxBrightness <= 0`.
    [[nodiscard]] static double computePercentage(int32_t brightness, int32_t maxBrightness) noexcept;

private:
    [[nodiscard]] BrightnessDeviceHandle allocateSlot();
    void releaseSlot(uint32_t slotIndex) noexcept;

    std::vector<uint32_t> m_slotGenerations;
    std::vector<uint32_t> m_slotToDense;
    std::vector<uint32_t> m_freeSlots;

    std::vector<BrightnessDeviceHandle> m_denseHandles;
    std::vector<BrightnessDeviceHot> m_denseHot;
    std::vector<BrightnessDeviceCold> m_denseCold;

    QHash<QString, BrightnessDeviceHandle> m_idToHandle;
    QHash<QString, BrightnessDeviceHandle> m_pathToHandle;
    uint32_t m_sysfsCount = 0;
};

} // namespace PhosphorServiceBrightness
