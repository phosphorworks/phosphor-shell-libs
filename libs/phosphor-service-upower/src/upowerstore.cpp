// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceUPower/UPowerStore.h>

#include <QtNumeric>

#include <algorithm>
#include <cmath>
#include <utility>

namespace PhosphorServiceUPower {

namespace {

constexpr QStringView kDevicePrefix = u"/org/freedesktop/UPower/devices/";

void setFlagBit(uint8_t& flags, uint8_t bit, bool value) noexcept
{
    if (value) {
        flags |= bit;
    } else {
        flags &= static_cast<uint8_t>(~bit);
    }
}

bool fuzzyDoubleEqual(double a, double b) noexcept
{
    if (!std::isfinite(a) || !std::isfinite(b)) {
        return a == b || (std::isnan(a) && std::isnan(b));
    }
    return qFuzzyCompare(a + 1.0, b + 1.0);
}

void updateDoubleVariant(double& field, const QVariant& variant, UPowerDeviceChangeFlag flag,
                         UPowerDeviceChangeMask& mask) noexcept
{
    bool ok = false;
    const double value = variant.toDouble(&ok);
    if (!ok || !std::isfinite(value)) {
        return;
    }
    if (!fuzzyDoubleEqual(field, value)) {
        field = value;
        mask |= flag;
    }
}

void updateInt64Variant(int64_t& field, const QVariant& variant, UPowerDeviceChangeFlag flag,
                        UPowerDeviceChangeMask& mask) noexcept
{
    bool ok = false;
    const int64_t value = static_cast<int64_t>(variant.toLongLong(&ok));
    if (!ok) {
        return;
    }
    if (field != value) {
        field = value;
        mask |= flag;
    }
}

void updateString(QString& field, const QString& value, UPowerDeviceChangeFlag flag, UPowerDeviceChangeMask& mask)
{
    if (field != value) {
        field = value;
        mask |= flag;
    }
}

} // namespace

bool UPowerStore::isValidDevicePath(QStringView path) noexcept
{
    return path.size() > kDevicePrefix.size() && path.startsWith(kDevicePrefix);
}

UPowerDeviceChangeMask UPowerStore::applyPropertiesToValues(UPowerDeviceHot& hot, UPowerDeviceCold& cold,
                                                            const QVariantMap& props)
{
    if (props.isEmpty()) {
        return UPowerDeviceChangeNone;
    }

    const bool oldIsLaptop = hot.isLaptopBattery();
    const double oldHealth = hot.healthPercentage();
    UPowerDeviceChangeMask mask = UPowerDeviceChangeNone;

    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const QVariant& value = it.value();
        if (!value.isValid()) {
            continue;
        }
        const QString& key = it.key();
        const qsizetype len = key.size();
        if (len < 4 || len > 16) {
            continue;
        }
        switch (key.at(0).unicode()) {
        case u'E':
            if (len == 6 && key == QLatin1String("Energy")) {
                updateDoubleVariant(hot.energy, value, UPowerDeviceChangeEnergy, mask);
            } else if (len == 10 && key == QLatin1String("EnergyFull")) {
                updateDoubleVariant(hot.energyFull, value, UPowerDeviceChangeEnergyCapacity, mask);
            } else if (len == 10 && key == QLatin1String("EnergyRate")) {
                updateDoubleVariant(hot.energyRate, value, UPowerDeviceChangeEnergyRate, mask);
            } else if (len == 16 && key == QLatin1String("EnergyFullDesign")) {
                updateDoubleVariant(hot.energyFullDesign, value, UPowerDeviceChangeEnergyFullDesign, mask);
            }
            break;
        case u'I':
            if (len == 8 && key == QLatin1String("IconName")) {
                updateString(cold.iconName, value.toString(), UPowerDeviceChangeIconName, mask);
            } else if (len == 9 && key == QLatin1String("IsPresent")) {
                const bool present = value.toBool();
                if (hot.isPresent() != present) {
                    setFlagBit(hot.flags, UPowerDeviceFlagIsPresent, present);
                    mask |= UPowerDeviceChangeIsPresent;
                }
            }
            break;
        case u'M':
            if (len == 5 && key == QLatin1String("Model")) {
                updateString(cold.model, value.toString(), UPowerDeviceChangeModel, mask);
            }
            break;
        case u'N':
            if (len == 10 && key == QLatin1String("NativePath")) {
                updateString(cold.nativePath, value.toString(), UPowerDeviceChangeNativePath, mask);
            }
            break;
        case u'P':
            if (len == 10 && key == QLatin1String("Percentage")) {
                updateDoubleVariant(hot.percentage, value, UPowerDeviceChangePercentage, mask);
            } else if (len == 11 && key == QLatin1String("PowerSupply")) {
                const bool supply = value.toBool();
                if (hot.powerSupply() != supply) {
                    setFlagBit(hot.flags, UPowerDeviceFlagPowerSupply, supply);
                    mask |= UPowerDeviceChangePowerSupply;
                }
            }
            break;
        case u'S':
            if (len == 5 && key == QLatin1String("State")) {
                bool ok = false;
                const uint raw = value.toUInt(&ok);
                if (!ok) {
                    break;
                }
                const UPowerDeviceState next = (raw <= static_cast<uint>(UPowerDeviceState::PendingDischarge))
                    ? static_cast<UPowerDeviceState>(raw)
                    : UPowerDeviceState::Unknown;
                if (hot.state != next) {
                    hot.state = next;
                    mask |= UPowerDeviceChangeState;
                }
            }
            break;
        case u'T':
            if (len == 4 && key == QLatin1String("Type")) {
                bool ok = false;
                const uint raw = value.toUInt(&ok);
                if (!ok) {
                    break;
                }
                const UPowerDeviceType next = (raw <= static_cast<uint>(UPowerDeviceType::BluetoothGeneric))
                    ? static_cast<UPowerDeviceType>(raw)
                    : UPowerDeviceType::Unknown;
                if (hot.type != next) {
                    hot.type = next;
                    mask |= UPowerDeviceChangeType;
                }
            } else if (len == 10 && key == QLatin1String("TimeToFull")) {
                updateInt64Variant(hot.timeToFull, value, UPowerDeviceChangeTimeToFull, mask);
            } else if (len == 11 && key == QLatin1String("TimeToEmpty")) {
                updateInt64Variant(hot.timeToEmpty, value, UPowerDeviceChangeTimeToEmpty, mask);
            }
            break;
        default:
            break;
        }
    }

    if (oldIsLaptop != hot.isLaptopBattery()) {
        mask |= UPowerDeviceChangeIsLaptopBattery;
    }
    const double newHealth = hot.healthPercentage();
    if (!fuzzyDoubleEqual(oldHealth, newHealth)) {
        mask |= UPowerDeviceChangeHealthPercentage;
    }
    return mask;
}

bool UPowerStore::setOnBattery(bool value) noexcept
{
    if (m_onBattery == value) {
        return false;
    }
    m_onBattery = value;
    return true;
}

bool UPowerStore::isValid(UPowerDeviceHandle handle) const noexcept
{
    return denseIndex(handle) != kInvalidDense;
}

uint32_t UPowerStore::denseIndex(UPowerDeviceHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= m_slotGenerations.size()) {
        return kInvalidDense;
    }
    if (m_slotGenerations[handle.index] != handle.generation) {
        return kInvalidDense;
    }
    return m_slotToDense[handle.index];
}

UPowerDeviceHandle UPowerStore::listHandleAt(uint32_t index) const noexcept
{
    if (index >= m_listHandles.size()) {
        return {};
    }
    return m_listHandles[index];
}

const UPowerDeviceHot* UPowerStore::hot(UPowerDeviceHandle handle) const noexcept
{
    const uint32_t idx = denseIndex(handle);
    return idx != kInvalidDense ? &m_denseHot[idx] : nullptr;
}

const UPowerDeviceCold* UPowerStore::cold(UPowerDeviceHandle handle) const noexcept
{
    const uint32_t idx = denseIndex(handle);
    return idx != kInvalidDense ? &m_denseCold[idx] : nullptr;
}

UPowerDeviceHandle UPowerStore::findByPath(const QString& path) const noexcept
{
    const auto it = m_pathToHandle.constFind(path);
    return it != m_pathToHandle.constEnd() ? it.value() : UPowerDeviceHandle{};
}

UPowerDeviceHandle UPowerStore::allocateSlot()
{
    uint32_t slotIndex = 0;
    if (!m_freeSlots.empty()) {
        slotIndex = m_freeSlots.back();
        m_freeSlots.pop_back();
    } else {
        if (m_slotGenerations.size() >= static_cast<std::size_t>(kInvalidDense)) {
            return {};
        }
        const std::size_t newSize = m_slotGenerations.size() + 1;
        if (newSize > m_slotGenerations.capacity()) {
            const std::size_t grown = std::max<std::size_t>(newSize, m_slotGenerations.capacity() * 2);
            m_slotGenerations.reserve(grown);
            m_slotToDense.reserve(grown);
            m_freeSlots.reserve(grown);
        } else {
            if (m_slotToDense.capacity() < newSize) {
                m_slotToDense.reserve(m_slotGenerations.capacity());
            }
            if (m_freeSlots.capacity() < newSize) {
                m_freeSlots.reserve(m_slotGenerations.capacity());
            }
        }
        slotIndex = static_cast<uint32_t>(m_slotGenerations.size());
        m_slotGenerations.push_back(1u);
        m_slotToDense.push_back(kInvalidDense);
    }
    return {slotIndex, m_slotGenerations[slotIndex]};
}

void UPowerStore::releaseSlot(uint32_t slotIndex) noexcept
{
    uint32_t nextGen = m_slotGenerations[slotIndex] + 1u;
    if (nextGen == 0u) {
        nextGen = 1u;
    }
    m_slotGenerations[slotIndex] = nextGen;
    m_slotToDense[slotIndex] = kInvalidDense;
    m_freeSlots.push_back(slotIndex);
}

UPowerDeviceHandle UPowerStore::createSlot(const QString& path, uint8_t initialFlags)
{
    UPowerDeviceCold coldEntry{};
    coldEntry.dbusPath = path;

    const std::size_t newDenseSize = m_denseHandles.size() + 1;
    const std::size_t grownDense = std::max<std::size_t>(newDenseSize, m_denseHandles.capacity() * 2);
    if (m_denseHandles.capacity() < newDenseSize) {
        m_denseHandles.reserve(grownDense);
    }
    if (m_denseHot.capacity() < newDenseSize) {
        m_denseHot.reserve(std::max(grownDense, m_denseHandles.capacity()));
    }
    if (m_denseCold.capacity() < newDenseSize) {
        m_denseCold.reserve(std::max(grownDense, m_denseHandles.capacity()));
    }
    m_pathToHandle.reserve(m_pathToHandle.size() + 1);

    const UPowerDeviceHandle handle = allocateSlot();
    if (!handle.isValid()) {
        return {};
    }

    const uint32_t denseIdx = static_cast<uint32_t>(m_denseHandles.size());
    UPowerDeviceHot hotEntry{};
    hotEntry.flags = initialFlags;
    hotEntry.slotIndex = handle.index;

    m_pathToHandle.insert(coldEntry.dbusPath, handle);
    m_denseHandles.push_back(handle);
    m_denseHot.push_back(hotEntry);
    m_denseCold.push_back(std::move(coldEntry));
    m_slotToDense[handle.index] = denseIdx;
    return handle;
}

void UPowerStore::destroySlot(UPowerDeviceHandle handle)
{
    const uint32_t denseIdx = denseIndex(handle);
    if (denseIdx == kInvalidDense) {
        return;
    }

    if (const auto it = m_pathToHandle.find(m_denseCold[denseIdx].dbusPath);
        it != m_pathToHandle.end() && it.value() == handle) {
        m_pathToHandle.erase(it);
    }

    m_denseHandles.erase(m_denseHandles.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_denseHot.erase(m_denseHot.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_denseCold.erase(m_denseCold.begin() + static_cast<std::ptrdiff_t>(denseIdx));

    for (uint32_t i = denseIdx; i < m_denseHandles.size(); ++i) {
        m_slotToDense[m_denseHandles[i].index] = i;
    }
    releaseSlot(handle.index);
}

UPowerDeviceHandle UPowerStore::addListDevice(const QString& path, bool* outCreatedSlot)
{
    if (outCreatedSlot) {
        *outCreatedSlot = false;
    }
    if (!isValidDevicePath(path)) {
        return {};
    }

    if (const UPowerDeviceHandle existing = findByPath(path); existing.isValid()) {
        const uint32_t idx = denseIndex(existing);
        if ((m_denseHot[idx].flags & UPowerDeviceFlagInList) != 0u) {
            return {};
        }
        m_listHandles.push_back(existing);
        m_denseHot[idx].flags |= UPowerDeviceFlagInList;
        return existing;
    }

    const std::size_t newListSize = m_listHandles.size() + 1;
    if (m_listHandles.capacity() < newListSize) {
        m_listHandles.reserve(std::max<std::size_t>(newListSize, m_listHandles.capacity() * 2));
    }
    const UPowerDeviceHandle handle = createSlot(path, UPowerDeviceFlagInList);
    if (!handle.isValid()) {
        return {};
    }
    m_listHandles.push_back(handle);
    if (outCreatedSlot) {
        *outCreatedSlot = true;
    }
    return handle;
}

bool UPowerStore::removeListDevice(const QString& path, UPowerDeviceHandle* outRemovedHandle,
                                   bool* outShouldDestroySlot, bool deferSlotDestroy)
{
    if (outRemovedHandle) {
        *outRemovedHandle = {};
    }
    if (outShouldDestroySlot) {
        *outShouldDestroySlot = false;
    }
    const UPowerDeviceHandle handle = findByPath(path);
    const uint32_t idx = denseIndex(handle);
    if (idx == kInvalidDense || (m_denseHot[idx].flags & UPowerDeviceFlagInList) == 0u) {
        return false;
    }

    if (outRemovedHandle) {
        *outRemovedHandle = handle;
    }
    m_denseHot[idx].flags &= static_cast<uint8_t>(~UPowerDeviceFlagInList);
    const auto listIt = std::find(m_listHandles.begin(), m_listHandles.end(), handle);
    if (listIt != m_listHandles.end()) {
        m_listHandles.erase(listIt);
    }

    const bool shouldDestroy = (m_denseHot[idx].flags & UPowerDeviceFlagDisplayDevice) == 0u;
    if (outShouldDestroySlot) {
        *outShouldDestroySlot = shouldDestroy;
    }
    if (shouldDestroy && !deferSlotDestroy) {
        destroySlot(handle);
    }
    return true;
}

bool UPowerStore::finalizeRemovedSlot(UPowerDeviceHandle handle)
{
    const uint32_t idx = denseIndex(handle);
    if (idx == kInvalidDense) {
        return false;
    }
    if ((m_denseHot[idx].flags & (UPowerDeviceFlagInList | UPowerDeviceFlagDisplayDevice)) != 0u) {
        return false;
    }
    destroySlot(handle);
    return true;
}

bool UPowerStore::setDisplayDevice(const QString& path, UPowerDeviceHandle* outOldHandle, bool* outOldDestroyed,
                                   bool* outNewCreated)
{
    if (outOldHandle) {
        *outOldHandle = {};
    }
    if (outOldDestroyed) {
        *outOldDestroyed = false;
    }
    if (outNewCreated) {
        *outNewCreated = false;
    }

    const QString normalized = isValidDevicePath(path) ? path : QString();
    const QString currentPath = m_displayDeviceHandle.isValid() && cold(m_displayDeviceHandle)
        ? cold(m_displayDeviceHandle)->dbusPath
        : QString();
    if (normalized == currentPath) {
        return false;
    }

    const UPowerDeviceHandle oldHandle = m_displayDeviceHandle;
    if (outOldHandle) {
        *outOldHandle = oldHandle;
    }

    if (oldHandle.isValid()) {
        const uint32_t oldIdx = denseIndex(oldHandle);
        if (oldIdx != kInvalidDense) {
            m_denseHot[oldIdx].flags &= static_cast<uint8_t>(~UPowerDeviceFlagDisplayDevice);
            if ((m_denseHot[oldIdx].flags & UPowerDeviceFlagInList) == 0u) {
                destroySlot(oldHandle);
                if (outOldDestroyed) {
                    *outOldDestroyed = true;
                }
            }
        }
        m_displayDeviceHandle = {};
    }

    if (!normalized.isEmpty()) {
        if (const UPowerDeviceHandle existing = findByPath(normalized); existing.isValid()) {
            const uint32_t idx = denseIndex(existing);
            m_denseHot[idx].flags |= UPowerDeviceFlagDisplayDevice;
            m_displayDeviceHandle = existing;
        } else {
            const UPowerDeviceHandle created = createSlot(normalized, UPowerDeviceFlagDisplayDevice);
            m_displayDeviceHandle = created;
            if (outNewCreated) {
                *outNewCreated = created.isValid();
            }
        }
    }
    return true;
}

UPowerDeviceChangeMask UPowerStore::applyDeviceProperties(UPowerDeviceHandle handle, const QVariantMap& props)
{
    const uint32_t idx = denseIndex(handle);
    if (idx == kInvalidDense) {
        return UPowerDeviceChangeNone;
    }
    return applyPropertiesToValues(m_denseHot[idx], m_denseCold[idx], props);
}

void UPowerStore::clear()
{
    for (const UPowerDeviceHandle handle : m_denseHandles) {
        releaseSlot(handle.index);
    }
    m_denseHandles.clear();
    m_denseHot.clear();
    m_denseCold.clear();
    m_listHandles.clear();
    m_displayDeviceHandle = {};
    m_pathToHandle.clear();
    m_onBattery = false;
}

} // namespace PhosphorServiceUPower
