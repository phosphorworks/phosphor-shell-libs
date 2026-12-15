// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceBluetooth/BluetoothStore.h>

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QHashFunctions>

#include <algorithm>
#include <utility>

namespace PhosphorServiceBluetooth {

namespace {

[[nodiscard]] bool setFlagBit(uint8_t& flags, uint8_t mask, bool enabled) noexcept
{
    const bool wasEnabled = (flags & mask) != 0;
    if (wasEnabled == enabled)
        return false;
    if (enabled)
        flags = static_cast<uint8_t>(flags | mask);
    else
        flags = static_cast<uint8_t>(flags & ~mask);
    return true;
}

[[nodiscard]] QStringList extractStringList(const QVariant& value)
{
    if (value.canConvert<QStringList>())
        return value.toStringList();
    if (value.canConvert<QDBusArgument>()) {
        QStringList list;
        value.value<QDBusArgument>() >> list;
        return list;
    }
    return {};
}

} // namespace

void BluetoothStore::reserveAdapters(uint32_t capacity)
{
    m_adapterSlots.reserve(capacity);
    m_adapterFreeSlots.reserve(capacity);
    m_adapterHandles.reserve(capacity);
    m_adapterPathHashes.reserve(capacity);
    m_adapterFlags.reserve(capacity);
    m_adapterCold.reserve(capacity);
    m_adapterOrder.reserve(capacity);
}

void BluetoothStore::reserveDevices(uint32_t capacity)
{
    m_deviceSlots.reserve(capacity);
    m_deviceFreeSlots.reserve(capacity);
    m_deviceHandles.reserve(capacity);
    m_devicePathHashes.reserve(capacity);
    m_deviceAdapterPathHashes.reserve(capacity);
    m_deviceFlags.reserve(capacity);
    m_deviceRssi.reserve(capacity);
    m_deviceBattery.reserve(capacity);
    m_deviceCold.reserve(capacity);
    m_deviceOrder.reserve(capacity);
}

uint32_t BluetoothStore::adapterCount() const noexcept
{
    return static_cast<uint32_t>(m_adapterOrder.size());
}

uint32_t BluetoothStore::deviceCount() const noexcept
{
    return static_cast<uint32_t>(m_deviceOrder.size());
}

bool BluetoothStore::isAlive(BluetoothAdapterHandle handle) const noexcept
{
    return resolveAdapterDense(handle) != BluetoothAdapterHandle::kInvalidIndex;
}

bool BluetoothStore::isAlive(BluetoothDeviceHandle handle) const noexcept
{
    return resolveDeviceDense(handle) != BluetoothDeviceHandle::kInvalidIndex;
}

const std::vector<BluetoothAdapterHandle>& BluetoothStore::orderedAdapters() const noexcept
{
    return m_adapterOrder;
}

const std::vector<BluetoothDeviceHandle>& BluetoothStore::orderedDevices() const noexcept
{
    return m_deviceOrder;
}

BluetoothAdapterHandle BluetoothStore::adapterAtRow(uint32_t row) const noexcept
{
    if (row >= m_adapterOrder.size())
        return {};
    return m_adapterOrder[row];
}

BluetoothDeviceHandle BluetoothStore::deviceAtRow(uint32_t row) const noexcept
{
    if (row >= m_deviceOrder.size())
        return {};
    return m_deviceOrder[row];
}

uint32_t BluetoothStore::rowOf(BluetoothAdapterHandle handle) const noexcept
{
    if (!isAlive(handle))
        return BluetoothAdapterHandle::kInvalidIndex;
    const auto it = std::find(m_adapterOrder.cbegin(), m_adapterOrder.cend(), handle);
    if (it == m_adapterOrder.cend())
        return BluetoothAdapterHandle::kInvalidIndex;
    return static_cast<uint32_t>(it - m_adapterOrder.cbegin());
}

uint32_t BluetoothStore::rowOf(BluetoothDeviceHandle handle) const noexcept
{
    if (!isAlive(handle))
        return BluetoothDeviceHandle::kInvalidIndex;
    const auto it = std::find(m_deviceOrder.cbegin(), m_deviceOrder.cend(), handle);
    if (it == m_deviceOrder.cend())
        return BluetoothDeviceHandle::kInvalidIndex;
    return static_cast<uint32_t>(it - m_deviceOrder.cbegin());
}

void BluetoothStore::ensureAdapterInsertCapacity()
{
    const std::size_t denseSize = m_adapterHandles.size();
    if (denseSize == m_adapterHandles.capacity() || denseSize == m_adapterPathHashes.capacity()
        || denseSize == m_adapterFlags.capacity() || denseSize == m_adapterCold.capacity()) {
        const std::size_t nextCap = std::max<std::size_t>(8, std::max(denseSize + 1, m_adapterHandles.capacity() * 2));
        m_adapterHandles.reserve(nextCap);
        m_adapterPathHashes.reserve(nextCap);
        m_adapterFlags.reserve(nextCap);
        m_adapterCold.reserve(nextCap);
    }

    if (m_adapterOrder.size() == m_adapterOrder.capacity()) {
        const std::size_t nextOrder =
            std::max<std::size_t>(8, std::max(m_adapterOrder.size() + 1, m_adapterOrder.capacity() * 2));
        m_adapterOrder.reserve(nextOrder);
    }

    if (m_adapterFreeSlots.empty() && m_adapterSlots.size() == m_adapterSlots.capacity()) {
        const std::size_t nextSlots =
            std::max<std::size_t>(8, std::max(m_adapterSlots.size() + 1, m_adapterSlots.capacity() * 2));
        m_adapterSlots.reserve(nextSlots);
        m_adapterFreeSlots.reserve(nextSlots);
    } else if (m_adapterFreeSlots.capacity() < m_adapterSlots.size() + (m_adapterFreeSlots.empty() ? 1 : 0)) {
        m_adapterFreeSlots.reserve(std::max(m_adapterSlots.capacity(), m_adapterSlots.size() + 1));
    }
}

void BluetoothStore::ensureDeviceInsertCapacity()
{
    const std::size_t denseSize = m_deviceHandles.size();
    if (denseSize == m_deviceHandles.capacity() || denseSize == m_devicePathHashes.capacity()
        || denseSize == m_deviceAdapterPathHashes.capacity() || denseSize == m_deviceFlags.capacity()
        || denseSize == m_deviceRssi.capacity() || denseSize == m_deviceBattery.capacity()
        || denseSize == m_deviceCold.capacity()) {
        const std::size_t nextCap = std::max<std::size_t>(16, std::max(denseSize + 1, m_deviceHandles.capacity() * 2));
        m_deviceHandles.reserve(nextCap);
        m_devicePathHashes.reserve(nextCap);
        m_deviceAdapterPathHashes.reserve(nextCap);
        m_deviceFlags.reserve(nextCap);
        m_deviceRssi.reserve(nextCap);
        m_deviceBattery.reserve(nextCap);
        m_deviceCold.reserve(nextCap);
    }

    if (m_deviceOrder.size() == m_deviceOrder.capacity()) {
        const std::size_t nextOrder =
            std::max<std::size_t>(16, std::max(m_deviceOrder.size() + 1, m_deviceOrder.capacity() * 2));
        m_deviceOrder.reserve(nextOrder);
    }

    if (m_deviceFreeSlots.empty() && m_deviceSlots.size() == m_deviceSlots.capacity()) {
        const std::size_t nextSlots =
            std::max<std::size_t>(16, std::max(m_deviceSlots.size() + 1, m_deviceSlots.capacity() * 2));
        m_deviceSlots.reserve(nextSlots);
        m_deviceFreeSlots.reserve(nextSlots);
    } else if (m_deviceFreeSlots.capacity() < m_deviceSlots.size() + (m_deviceFreeSlots.empty() ? 1 : 0)) {
        m_deviceFreeSlots.reserve(std::max(m_deviceSlots.capacity(), m_deviceSlots.size() + 1));
    }
}

BluetoothAdapterHandle BluetoothStore::allocateAdapterSlot(uint32_t denseIndex) noexcept
{
    if (!m_adapterFreeSlots.empty()) {
        const uint32_t slotIndex = m_adapterFreeSlots.back();
        m_adapterFreeSlots.pop_back();
        Slot& slot = m_adapterSlots[slotIndex];
        slot.denseIndex = denseIndex;
        slot.state = SlotAlive;
        return BluetoothAdapterHandle{slotIndex, slot.generation};
    }

    const uint32_t slotIndex = static_cast<uint32_t>(m_adapterSlots.size());
    m_adapterSlots.push_back(Slot{1, denseIndex, SlotAlive});
    return BluetoothAdapterHandle{slotIndex, 1};
}

BluetoothDeviceHandle BluetoothStore::allocateDeviceSlot(uint32_t denseIndex) noexcept
{
    if (!m_deviceFreeSlots.empty()) {
        const uint32_t slotIndex = m_deviceFreeSlots.back();
        m_deviceFreeSlots.pop_back();
        Slot& slot = m_deviceSlots[slotIndex];
        slot.denseIndex = denseIndex;
        slot.state = SlotAlive;
        return BluetoothDeviceHandle{slotIndex, slot.generation};
    }

    const uint32_t slotIndex = static_cast<uint32_t>(m_deviceSlots.size());
    m_deviceSlots.push_back(Slot{1, denseIndex, SlotAlive});
    return BluetoothDeviceHandle{slotIndex, 1};
}

BluetoothAdapterHandle BluetoothStore::addAdapter(const QString& dbusPath, const QVariantMap& initialProperties)
{
    if (dbusPath.isEmpty() || findAdapterByPath(dbusPath).isValid())
        return {};

    ensureAdapterInsertCapacity();

    const uint32_t dense = static_cast<uint32_t>(m_adapterHandles.size());
    const BluetoothAdapterHandle handle = allocateAdapterSlot(dense);

    m_adapterHandles.push_back(handle);
    m_adapterPathHashes.push_back(qHash(dbusPath));
    m_adapterFlags.push_back(static_cast<uint8_t>(AdapterFlagNone));
    m_adapterCold.push_back(BluetoothAdapterCold{dbusPath, {}, {}, {}});
    m_adapterOrder.push_back(handle);

    if (!initialProperties.isEmpty())
        Q_UNUSED(applyAdapterProperties(handle, initialProperties));
    return handle;
}

BluetoothDeviceHandle BluetoothStore::addDevice(const QString& dbusPath, const QVariantMap& initialProperties)
{
    if (dbusPath.isEmpty() || findDeviceByPath(dbusPath).isValid())
        return {};

    ensureDeviceInsertCapacity();

    const uint32_t dense = static_cast<uint32_t>(m_deviceHandles.size());
    const BluetoothDeviceHandle handle = allocateDeviceSlot(dense);

    m_deviceHandles.push_back(handle);
    m_devicePathHashes.push_back(qHash(dbusPath));
    m_deviceAdapterPathHashes.push_back(0);
    m_deviceFlags.push_back(static_cast<uint8_t>(DeviceFlagNone));
    m_deviceRssi.push_back(0);
    m_deviceBattery.push_back(-1);
    m_deviceCold.push_back(BluetoothDeviceCold{dbusPath, {}, {}, {}, {}, {}, {}});
    m_deviceOrder.push_back(handle);

    if (!initialProperties.isEmpty())
        Q_UNUSED(applyDeviceProperties(handle, initialProperties));
    return handle;
}

void BluetoothStore::removeAdapterDense(uint32_t denseIndex) noexcept
{
    const BluetoothAdapterHandle handle = m_adapterHandles[denseIndex];
    const uint32_t last = static_cast<uint32_t>(m_adapterHandles.size() - 1);
    if (denseIndex != last) {
        const BluetoothAdapterHandle movedHandle = m_adapterHandles[last];
        m_adapterHandles[denseIndex] = movedHandle;
        m_adapterPathHashes[denseIndex] = m_adapterPathHashes[last];
        m_adapterFlags[denseIndex] = m_adapterFlags[last];
        m_adapterCold[denseIndex] = std::move(m_adapterCold[last]);
        m_adapterSlots[movedHandle.index].denseIndex = denseIndex;
    }

    m_adapterHandles.pop_back();
    m_adapterPathHashes.pop_back();
    m_adapterFlags.pop_back();
    m_adapterCold.pop_back();

    Slot& slot = m_adapterSlots[handle.index];
    ++slot.generation;
    if (slot.generation == 0)
        slot.generation = 1;
    slot.denseIndex = BluetoothAdapterHandle::kInvalidIndex;
    slot.state = SlotFree;
    m_adapterFreeSlots.push_back(handle.index);
}

void BluetoothStore::removeDeviceDense(uint32_t denseIndex) noexcept
{
    const BluetoothDeviceHandle handle = m_deviceHandles[denseIndex];
    const uint32_t last = static_cast<uint32_t>(m_deviceHandles.size() - 1);
    if (denseIndex != last) {
        const BluetoothDeviceHandle movedHandle = m_deviceHandles[last];
        m_deviceHandles[denseIndex] = movedHandle;
        m_devicePathHashes[denseIndex] = m_devicePathHashes[last];
        m_deviceAdapterPathHashes[denseIndex] = m_deviceAdapterPathHashes[last];
        m_deviceFlags[denseIndex] = m_deviceFlags[last];
        m_deviceRssi[denseIndex] = m_deviceRssi[last];
        m_deviceBattery[denseIndex] = m_deviceBattery[last];
        m_deviceCold[denseIndex] = std::move(m_deviceCold[last]);
        m_deviceSlots[movedHandle.index].denseIndex = denseIndex;
    }

    m_deviceHandles.pop_back();
    m_devicePathHashes.pop_back();
    m_deviceAdapterPathHashes.pop_back();
    m_deviceFlags.pop_back();
    m_deviceRssi.pop_back();
    m_deviceBattery.pop_back();
    m_deviceCold.pop_back();

    Slot& slot = m_deviceSlots[handle.index];
    ++slot.generation;
    if (slot.generation == 0)
        slot.generation = 1;
    slot.denseIndex = BluetoothDeviceHandle::kInvalidIndex;
    slot.state = SlotFree;
    m_deviceFreeSlots.push_back(handle.index);
}

bool BluetoothStore::removeAdapter(BluetoothAdapterHandle handle) noexcept
{
    const uint32_t dense = resolveAdapterDense(handle);
    if (dense == BluetoothAdapterHandle::kInvalidIndex)
        return false;

    const auto it = std::find(m_adapterOrder.begin(), m_adapterOrder.end(), handle);
    if (it != m_adapterOrder.end())
        m_adapterOrder.erase(it);

    removeAdapterDense(dense);
    return true;
}

bool BluetoothStore::removeDevice(BluetoothDeviceHandle handle) noexcept
{
    const uint32_t dense = resolveDeviceDense(handle);
    if (dense == BluetoothDeviceHandle::kInvalidIndex)
        return false;

    const auto it = std::find(m_deviceOrder.begin(), m_deviceOrder.end(), handle);
    if (it != m_deviceOrder.end())
        m_deviceOrder.erase(it);

    removeDeviceDense(dense);
    return true;
}

BluetoothAdapterHandle BluetoothStore::findAdapterByPath(const QString& dbusPath) const noexcept
{
    if (m_adapterHandles.empty() || dbusPath.isEmpty())
        return {};
    const std::size_t h = qHash(dbusPath);
    const std::size_t n = m_adapterHandles.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (m_adapterPathHashes[i] == h && m_adapterCold[i].dbusPath == dbusPath)
            return m_adapterHandles[i];
    }
    return {};
}

BluetoothDeviceHandle BluetoothStore::findDeviceByPath(const QString& dbusPath) const noexcept
{
    if (m_deviceHandles.empty() || dbusPath.isEmpty())
        return {};
    const std::size_t h = qHash(dbusPath);
    const std::size_t n = m_deviceHandles.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (m_devicePathHashes[i] == h && m_deviceCold[i].dbusPath == dbusPath)
            return m_deviceHandles[i];
    }
    return {};
}

void BluetoothStore::collectDevicesUnderAdapterPath(const QString& adapterPath,
                                                    std::pmr::vector<BluetoothDeviceHandle>& out) const
{
    out.clear();
    if (m_deviceOrder.empty() || adapterPath.isEmpty())
        return;

    const qsizetype prefixLen = adapterPath.size();
    out.reserve(m_deviceOrder.size());
    for (const BluetoothDeviceHandle handle : m_deviceOrder) {
        const uint32_t dense = resolveDeviceDense(handle);
        if (dense == BluetoothDeviceHandle::kInvalidIndex)
            continue;
        const QString& path = m_deviceCold[dense].dbusPath;
        if (path.size() > prefixLen && path.at(prefixLen) == QLatin1Char('/') && path.startsWith(adapterPath))
            out.push_back(handle);
    }
}

void BluetoothStore::collectDevicesForAdapter(const QString& adapterPath,
                                              std::pmr::vector<BluetoothDeviceHandle>& out) const
{
    out.clear();
    if (m_deviceOrder.empty())
        return;

    if (adapterPath.isEmpty()) {
        out.reserve(m_deviceOrder.size());
        for (const BluetoothDeviceHandle handle : m_deviceOrder)
            out.push_back(handle);
        return;
    }

    const std::size_t targetHash = qHash(adapterPath);
    out.reserve(m_deviceOrder.size());
    for (const BluetoothDeviceHandle handle : m_deviceOrder) {
        const uint32_t dense = resolveDeviceDense(handle);
        if (dense == BluetoothDeviceHandle::kInvalidIndex)
            continue;
        if (m_deviceAdapterPathHashes[dense] == targetHash && m_deviceCold[dense].adapterPath == adapterPath)
            out.push_back(handle);
    }
}

BluetoothAdapterChangeFlags BluetoothStore::applyAdapterProperties(BluetoothAdapterHandle handle,
                                                                   const QVariantMap& props)
{
    const uint32_t dense = resolveAdapterDense(handle);
    if (dense == BluetoothAdapterHandle::kInvalidIndex || props.isEmpty())
        return AdapterChangeNone;

    BluetoothAdapterChangeFlags changes = AdapterChangeNone;
    BluetoothAdapterCold& cold = m_adapterCold[dense];
    uint8_t& flags = m_adapterFlags[dense];

    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const QVariant& val = it.value();
        if (!val.isValid())
            continue;
        const QString& key = it.key();
        if (key == QLatin1String("Address")) {
            QString s = val.toString();
            if (cold.address != s) {
                cold.address = std::move(s);
                changes |= AdapterChangeAddress;
            }
        } else if (key == QLatin1String("Name")) {
            QString s = val.toString();
            if (cold.name != s) {
                cold.name = std::move(s);
                changes |= AdapterChangeName;
            }
        } else if (key == QLatin1String("Alias")) {
            QString s = val.toString();
            if (cold.alias != s) {
                cold.alias = std::move(s);
                changes |= AdapterChangeAlias;
            }
        } else if (key == QLatin1String("Powered")) {
            if (setFlagBit(flags, AdapterFlagPowered, val.toBool()))
                changes |= AdapterChangePowered;
        } else if (key == QLatin1String("Discoverable")) {
            if (setFlagBit(flags, AdapterFlagDiscoverable, val.toBool()))
                changes |= AdapterChangeDiscoverable;
        } else if (key == QLatin1String("Pairable")) {
            if (setFlagBit(flags, AdapterFlagPairable, val.toBool()))
                changes |= AdapterChangePairable;
        } else if (key == QLatin1String("Discovering")) {
            if (setFlagBit(flags, AdapterFlagDiscovering, val.toBool()))
                changes |= AdapterChangeDiscovering;
        }
    }

    return changes;
}

BluetoothDeviceChangeFlags BluetoothStore::applyDeviceProperties(BluetoothDeviceHandle handle, const QVariantMap& props)
{
    const uint32_t dense = resolveDeviceDense(handle);
    if (dense == BluetoothDeviceHandle::kInvalidIndex || props.isEmpty())
        return DeviceChangeNone;

    BluetoothDeviceChangeFlags changes = DeviceChangeNone;
    BluetoothDeviceCold& cold = m_deviceCold[dense];
    uint8_t& flags = m_deviceFlags[dense];

    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const QVariant& val = it.value();
        if (!val.isValid())
            continue;
        const QString& key = it.key();
        if (key == QLatin1String("RSSI")) {
            const int32_t nextRssi = static_cast<int32_t>(val.toInt());
            if (m_deviceRssi[dense] != nextRssi) {
                m_deviceRssi[dense] = nextRssi;
                changes |= DeviceChangeRssi;
            }
        } else if (key == QLatin1String("Connected")) {
            if (setFlagBit(flags, DeviceFlagConnected, val.toBool()))
                changes |= DeviceChangeConnected;
        } else if (key == QLatin1String("Paired")) {
            if (setFlagBit(flags, DeviceFlagPaired, val.toBool()))
                changes |= DeviceChangePaired;
        } else if (key == QLatin1String("Trusted")) {
            if (setFlagBit(flags, DeviceFlagTrusted, val.toBool()))
                changes |= DeviceChangeTrusted;
        } else if (key == QLatin1String("Blocked")) {
            if (setFlagBit(flags, DeviceFlagBlocked, val.toBool()))
                changes |= DeviceChangeBlocked;
        } else if (key == QLatin1String("Address")) {
            QString s = val.toString();
            if (cold.address != s) {
                cold.address = std::move(s);
                changes |= DeviceChangeAddress;
            }
        } else if (key == QLatin1String("Name")) {
            QString s = val.toString();
            if (cold.name != s) {
                cold.name = std::move(s);
                changes |= DeviceChangeName;
            }
        } else if (key == QLatin1String("Alias")) {
            QString s = val.toString();
            if (cold.alias != s) {
                cold.alias = std::move(s);
                changes |= DeviceChangeAlias;
            }
        } else if (key == QLatin1String("Icon")) {
            QString s = val.toString();
            if (cold.icon != s) {
                cold.icon = std::move(s);
                changes |= DeviceChangeIcon;
            }
        } else if (key == QLatin1String("Adapter")) {
            QString path = val.value<QDBusObjectPath>().path();
            if (cold.adapterPath != path) {
                m_deviceAdapterPathHashes[dense] = path.isEmpty() ? 0u : qHash(path);
                cold.adapterPath = std::move(path);
                changes |= DeviceChangeAdapter;
            }
        } else if (key == QLatin1String("UUIDs")) {
            QStringList list = extractStringList(val);
            if (cold.uuids != list) {
                cold.uuids = std::move(list);
                changes |= DeviceChangeUuids;
            }
        }
    }

    return changes;
}

bool BluetoothStore::applyDeviceBattery(BluetoothDeviceHandle handle, const QVariantMap& props) noexcept
{
    const uint32_t dense = resolveDeviceDense(handle);
    if (dense == BluetoothDeviceHandle::kInvalidIndex)
        return false;

    bool valid = false;
    const auto it = props.constFind(QStringLiteral("Percentage"));
    const int value = (it != props.cend()) ? it.value().toInt(&valid) : -1;
    const int8_t nextBattery = (valid && value >= 0 && value <= 100) ? static_cast<int8_t>(value) : int8_t{-1};
    if (m_deviceBattery[dense] == nextBattery)
        return false;
    m_deviceBattery[dense] = nextBattery;
    return true;
}

BluetoothDeviceChangeFlags BluetoothStore::clearInvalidatedDeviceProperties(BluetoothDeviceHandle handle,
                                                                            const QStringList& invalidated) noexcept
{
    const uint32_t dense = resolveDeviceDense(handle);
    if (dense == BluetoothDeviceHandle::kInvalidIndex)
        return DeviceChangeNone;

    if (invalidated.contains(QLatin1String("RSSI")) && m_deviceRssi[dense] != 0) {
        m_deviceRssi[dense] = 0;
        return DeviceChangeRssi;
    }
    return DeviceChangeNone;
}

void BluetoothStore::clear() noexcept
{
    for (const BluetoothAdapterHandle handle : m_adapterHandles) {
        Slot& slot = m_adapterSlots[handle.index];
        ++slot.generation;
        if (slot.generation == 0)
            slot.generation = 1;
        slot.denseIndex = BluetoothAdapterHandle::kInvalidIndex;
        slot.state = SlotFree;
        m_adapterFreeSlots.push_back(handle.index);
    }
    m_adapterHandles.clear();
    m_adapterPathHashes.clear();
    m_adapterFlags.clear();
    m_adapterCold.clear();
    m_adapterOrder.clear();

    for (const BluetoothDeviceHandle handle : m_deviceHandles) {
        Slot& slot = m_deviceSlots[handle.index];
        ++slot.generation;
        if (slot.generation == 0)
            slot.generation = 1;
        slot.denseIndex = BluetoothDeviceHandle::kInvalidIndex;
        slot.state = SlotFree;
        m_deviceFreeSlots.push_back(handle.index);
    }
    m_deviceHandles.clear();
    m_devicePathHashes.clear();
    m_deviceAdapterPathHashes.clear();
    m_deviceFlags.clear();
    m_deviceRssi.clear();
    m_deviceBattery.clear();
    m_deviceCold.clear();
    m_deviceOrder.clear();
}

std::optional<uint8_t> BluetoothStore::adapterFlags(BluetoothAdapterHandle handle) const noexcept
{
    const uint32_t dense = resolveAdapterDense(handle);
    if (dense == BluetoothAdapterHandle::kInvalidIndex)
        return std::nullopt;
    return m_adapterFlags[dense];
}

const BluetoothAdapterCold* BluetoothStore::adapterCold(BluetoothAdapterHandle handle) const noexcept
{
    const uint32_t dense = resolveAdapterDense(handle);
    if (dense == BluetoothAdapterHandle::kInvalidIndex)
        return nullptr;
    return &m_adapterCold[dense];
}

std::optional<uint8_t> BluetoothStore::deviceFlags(BluetoothDeviceHandle handle) const noexcept
{
    const uint32_t dense = resolveDeviceDense(handle);
    if (dense == BluetoothDeviceHandle::kInvalidIndex)
        return std::nullopt;
    return m_deviceFlags[dense];
}

std::optional<int> BluetoothStore::deviceRssi(BluetoothDeviceHandle handle) const noexcept
{
    const uint32_t dense = resolveDeviceDense(handle);
    if (dense == BluetoothDeviceHandle::kInvalidIndex)
        return std::nullopt;
    return m_deviceRssi[dense];
}

std::optional<int> BluetoothStore::deviceBatteryPercentage(BluetoothDeviceHandle handle) const noexcept
{
    const uint32_t dense = resolveDeviceDense(handle);
    if (dense == BluetoothDeviceHandle::kInvalidIndex)
        return std::nullopt;
    return static_cast<int>(m_deviceBattery[dense]);
}

const BluetoothDeviceCold* BluetoothStore::deviceCold(BluetoothDeviceHandle handle) const noexcept
{
    const uint32_t dense = resolveDeviceDense(handle);
    if (dense == BluetoothDeviceHandle::kInvalidIndex)
        return nullptr;
    return &m_deviceCold[dense];
}

} // namespace PhosphorServiceBluetooth
