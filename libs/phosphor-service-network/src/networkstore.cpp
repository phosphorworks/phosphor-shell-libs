// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/NetworkStore.h>

#include <QDBusArgument>
#include <QDBusObjectPath>

#include <algorithm>
#include <utility>

namespace {

constexpr uint kApFlagPrivacy = 0x1;
constexpr uint kSecKeyMgmt8021x = 0x200;
constexpr uint kSecKeyMgmtSae = 0x400;

template<typename Vec>
void growGeometric(Vec& vec, std::size_t minSize)
{
    if (minSize > vec.capacity()) {
        const std::size_t doubled = vec.capacity() * 2;
        vec.reserve(std::max(minSize, std::max<std::size_t>(doubled, 8)));
    }
}

} // namespace

namespace PhosphorServiceNetwork {

NetworkStore::NetworkStore() = default;
NetworkStore::~NetworkStore() = default;

NetworkStore::NetworkStore(NetworkStore&& other) noexcept
    : m_manager(std::exchange(other.m_manager, ManagerState{}))
    , m_deviceSlots(std::move(other.m_deviceSlots))
    , m_freeDeviceSlots(std::move(other.m_freeDeviceSlots))
    , m_deviceHandles(std::move(other.m_deviceHandles))
    , m_deviceHot(std::move(other.m_deviceHot))
    , m_deviceCold(std::move(other.m_deviceCold))
    , m_devicePathToSlot(std::move(other.m_devicePathToSlot))
    , m_apSlots(std::move(other.m_apSlots))
    , m_freeApSlots(std::move(other.m_freeApSlots))
    , m_apHandles(std::move(other.m_apHandles))
    , m_apHot(std::move(other.m_apHot))
    , m_apCold(std::move(other.m_apCold))
    , m_apPathToSlot(std::move(other.m_apPathToSlot))
    , m_connSlots(std::move(other.m_connSlots))
    , m_freeConnSlots(std::move(other.m_freeConnSlots))
    , m_connHandles(std::move(other.m_connHandles))
    , m_connHot(std::move(other.m_connHot))
    , m_connCold(std::move(other.m_connCold))
    , m_connPathToSlot(std::move(other.m_connPathToSlot))
{
}

NetworkStore& NetworkStore::operator=(NetworkStore&& other) noexcept
{
    if (this == &other) {
        return *this;
    }
    m_manager = std::exchange(other.m_manager, ManagerState{});
    m_deviceSlots = std::move(other.m_deviceSlots);
    m_freeDeviceSlots = std::move(other.m_freeDeviceSlots);
    m_deviceHandles = std::move(other.m_deviceHandles);
    m_deviceHot = std::move(other.m_deviceHot);
    m_deviceCold = std::move(other.m_deviceCold);
    m_devicePathToSlot = std::move(other.m_devicePathToSlot);
    m_apSlots = std::move(other.m_apSlots);
    m_freeApSlots = std::move(other.m_freeApSlots);
    m_apHandles = std::move(other.m_apHandles);
    m_apHot = std::move(other.m_apHot);
    m_apCold = std::move(other.m_apCold);
    m_apPathToSlot = std::move(other.m_apPathToSlot);
    m_connSlots = std::move(other.m_connSlots);
    m_freeConnSlots = std::move(other.m_freeConnSlots);
    m_connHandles = std::move(other.m_connHandles);
    m_connHot = std::move(other.m_connHot);
    m_connCold = std::move(other.m_connCold);
    m_connPathToSlot = std::move(other.m_connPathToSlot);
    return *this;
}

bool NetworkStore::isValidDevicePath(const QString& path) noexcept
{
    static constexpr QLatin1String kPrefix("/org/freedesktop/NetworkManager/Devices/");
    return path.size() > kPrefix.size() && path.startsWith(kPrefix);
}

bool NetworkStore::isValidWpaPassphrase(const QString& passphrase) noexcept
{
    const qsizetype length = passphrase.size();
    if (length >= 8 && length <= 63) {
        for (const QChar ch : passphrase) {
            if (ch.unicode() < 32 || ch.unicode() > 126) {
                return false;
            }
        }
        return true;
    }
    if (length != 64) {
        return false;
    }
    for (const QChar ch : passphrase) {
        const bool isHexDigit = (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
            || (ch >= QLatin1Char('a') && ch <= QLatin1Char('f')) || (ch >= QLatin1Char('A') && ch <= QLatin1Char('F'));
        if (!isHexDigit) {
            return false;
        }
    }
    return true;
}

NetworkDevice::DeviceType NetworkStore::deviceTypeFromRaw(uint raw) noexcept
{
    using DT = NetworkDevice::DeviceType;
    switch (raw) {
    case DT::Ethernet:
    case DT::Wifi:
    case DT::Bluetooth:
    case DT::OlpcMesh:
    case DT::Wimax:
    case DT::Modem:
    case DT::Infiniband:
    case DT::Bond:
    case DT::Vlan:
    case DT::Adsl:
    case DT::Bridge:
    case DT::Generic:
    case DT::Team:
    case DT::Tun:
    case DT::IpTunnel:
    case DT::Macvlan:
    case DT::Vxlan:
    case DT::Veth:
    case DT::Macsec:
    case DT::Dummy:
    case DT::Ppp:
    case DT::Wireguard:
        return static_cast<DT>(raw);
    default:
        return DT::Unknown;
    }
}

NetworkDevice::DeviceState NetworkStore::deviceStateFromRaw(uint raw) noexcept
{
    using DS = NetworkDevice::DeviceState;
    switch (raw) {
    case DS::Unmanaged:
    case DS::Unavailable:
    case DS::Disconnected:
    case DS::Prepare:
    case DS::Config:
    case DS::NeedAuth:
    case DS::IpConfig:
    case DS::IpCheck:
    case DS::Secondaries:
    case DS::Activated:
    case DS::Deactivating:
    case DS::Failed:
        return static_cast<DS>(raw);
    default:
        return DS::UnknownState;
    }
}

NetworkHost::Connectivity NetworkStore::connectivityFromRaw(uint raw) noexcept
{
    return raw <= static_cast<uint>(NetworkHost::Full) ? static_cast<NetworkHost::Connectivity>(raw)
                                                       : NetworkHost::UnknownConnectivity;
}

SecurityKind NetworkStore::securityKindFromFlags(uint flags, uint wpaFlags, uint rsnFlags) noexcept
{
    if ((rsnFlags & kSecKeyMgmtSae) != 0) {
        return SecurityKind::Wpa3;
    }
    if ((rsnFlags & kSecKeyMgmt8021x) != 0 || (wpaFlags & kSecKeyMgmt8021x) != 0) {
        return SecurityKind::Enterprise8021x;
    }
    if (rsnFlags != 0) {
        return SecurityKind::Wpa2;
    }
    if (wpaFlags != 0) {
        return SecurityKind::Wpa;
    }
    if ((flags & kApFlagPrivacy) != 0) {
        return SecurityKind::Wep;
    }
    return SecurityKind::Open;
}

QString NetworkStore::securityLabel(SecurityKind kind)
{
    switch (kind) {
    case SecurityKind::Wpa3:
        return QStringLiteral("WPA3");
    case SecurityKind::Enterprise8021x:
        return QStringLiteral("802.1X");
    case SecurityKind::Wpa2:
        return QStringLiteral("WPA2");
    case SecurityKind::Wpa:
        return QStringLiteral("WPA");
    case SecurityKind::Wep:
        return QStringLiteral("WEP");
    case SecurityKind::Open:
        return {};
    }
    return {};
}

const ManagerState& NetworkStore::manager() const noexcept
{
    return m_manager;
}

ManagerChangeMask NetworkStore::setAvailable(bool value) noexcept
{
    if (m_manager.available == value) {
        return {};
    }
    m_manager.available = value;
    return {ManagerChangeMask::Available};
}

ManagerChangeMask NetworkStore::applyManagerProperties(const QVariantMap& props)
{
    ManagerChangeMask changed;
    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const QString& key = it.key();
        const QVariant& v = it.value();
        if (key == QLatin1String("WwanEnabled")) {
            const bool enabled = v.toBool();
            if (!m_manager.wwanSupported || m_manager.wwanEnabled != enabled) {
                m_manager.wwanSupported = true;
                m_manager.wwanEnabled = enabled;
                changed.bits |= ManagerChangeMask::Wwan;
            }
        } else if (key == QLatin1String("WwanHardwareEnabled")) {
            const bool hw = v.toBool();
            if (m_manager.wwanHardwareEnabled != hw) {
                m_manager.wwanHardwareEnabled = hw;
                changed.bits |= ManagerChangeMask::Wwan;
            }
        } else if (key == QLatin1String("WirelessHardwareEnabled")) {
            const bool hw = v.toBool();
            if (m_manager.wirelessHardwareEnabled != hw) {
                m_manager.wirelessHardwareEnabled = hw;
                changed.bits |= ManagerChangeMask::WirelessHardwareEnabled;
            }
        } else if (key == QLatin1String("ConnectivityCheckUri")) {
            const QString uri = v.toString();
            if (m_manager.connectivityCheckUri != uri) {
                m_manager.connectivityCheckUri = uri;
                changed.bits |= ManagerChangeMask::ConnectivityCheckUri;
            }
        } else if (key == QLatin1String("NetworkingEnabled")) {
            const bool enabled = v.toBool();
            if (m_manager.networkingEnabled != enabled) {
                m_manager.networkingEnabled = enabled;
                changed.bits |= ManagerChangeMask::NetworkingEnabled;
            }
        } else if (key == QLatin1String("WirelessEnabled")) {
            const bool enabled = v.toBool();
            if (m_manager.wirelessEnabled != enabled) {
                m_manager.wirelessEnabled = enabled;
                changed.bits |= ManagerChangeMask::WirelessEnabled;
            }
        } else if (key == QLatin1String("Connectivity")) {
            const NetworkHost::Connectivity c = connectivityFromRaw(v.toUInt());
            if (m_manager.connectivity != c) {
                m_manager.connectivity = c;
                changed.bits |= ManagerChangeMask::Connectivity;
            }
        } else if (key == QLatin1String("PrimaryConnectionType")) {
            const QString type = v.toString();
            if (m_manager.primaryConnectionType != type) {
                m_manager.primaryConnectionType = type;
                changed.bits |= ManagerChangeMask::PrimaryConnectionType;
            }
        }
    }
    return changed;
}

ManagerChangeMask NetworkStore::resetManagerState()
{
    ManagerChangeMask changed;
    if (m_manager.available) {
        m_manager.available = false;
        changed.bits |= ManagerChangeMask::Available;
    }
    if (m_manager.networkingEnabled) {
        m_manager.networkingEnabled = false;
        changed.bits |= ManagerChangeMask::NetworkingEnabled;
    }
    if (m_manager.wirelessEnabled) {
        m_manager.wirelessEnabled = false;
        changed.bits |= ManagerChangeMask::WirelessEnabled;
    }
    if (m_manager.wirelessHardwareEnabled) {
        m_manager.wirelessHardwareEnabled = false;
        changed.bits |= ManagerChangeMask::WirelessHardwareEnabled;
    }
    if (m_manager.wwanSupported || m_manager.wwanEnabled || m_manager.wwanHardwareEnabled) {
        m_manager.wwanSupported = false;
        m_manager.wwanEnabled = false;
        m_manager.wwanHardwareEnabled = false;
        changed.bits |= ManagerChangeMask::Wwan;
    }
    if (m_manager.connectivity != NetworkHost::UnknownConnectivity) {
        m_manager.connectivity = NetworkHost::UnknownConnectivity;
        changed.bits |= ManagerChangeMask::Connectivity;
    }
    if (!m_manager.primaryConnectionType.isEmpty()) {
        m_manager.primaryConnectionType.clear();
        changed.bits |= ManagerChangeMask::PrimaryConnectionType;
    }
    if (!m_manager.connectivityCheckUri.isEmpty()) {
        m_manager.connectivityCheckUri.clear();
        changed.bits |= ManagerChangeMask::ConnectivityCheckUri;
    }
    return changed;
}

// ---------------------------------------------------------------------------
// Devices
// ---------------------------------------------------------------------------

void NetworkStore::reserveDevices(std::size_t capacity)
{
    m_deviceSlots.reserve(capacity);
    m_deviceHandles.reserve(capacity);
    m_deviceHot.reserve(capacity);
    m_deviceCold.reserve(capacity);
    m_devicePathToSlot.reserve(static_cast<qsizetype>(capacity));
}

NetworkDeviceHandle NetworkStore::ensureDevice(const QString& path, bool* createdOut)
{
    if (const auto it = m_devicePathToSlot.constFind(path); it != m_devicePathToSlot.constEnd()) {
        if (createdOut) {
            *createdOut = false;
        }
        const uint32_t slotIdx = it.value();
        return {slotIdx, m_deviceSlots[slotIdx].generation};
    }

    const std::size_t nextSize = m_deviceHandles.size() + 1;
    growGeometric(m_deviceHandles, nextSize);
    growGeometric(m_deviceHot, nextSize);
    growGeometric(m_deviceCold, nextSize);

    uint32_t slotIdx = 0;
    if (!m_freeDeviceSlots.empty()) {
        slotIdx = m_freeDeviceSlots.back();
        m_freeDeviceSlots.pop_back();
    } else {
        slotIdx = static_cast<uint32_t>(m_deviceSlots.size());
        m_deviceSlots.push_back(Slot{});
    }

    const uint32_t denseIdx = static_cast<uint32_t>(m_deviceHandles.size());
    Slot& slot = m_deviceSlots[slotIdx];
    slot.denseIndex = denseIdx;
    slot.alive = true;

    const NetworkDeviceHandle handle{slotIdx, slot.generation};
    m_deviceHandles.push_back(handle);
    m_deviceHot.push_back(DeviceHot{});
    DeviceCold cold;
    cold.dbusPath = path;
    m_deviceCold.push_back(std::move(cold));
    m_devicePathToSlot.insert(path, slotIdx);

    if (createdOut) {
        *createdOut = true;
    }
    return handle;
}

bool NetworkStore::removeDevice(NetworkDeviceHandle handle)
{
    if (!isValidDevice(handle)) {
        return false;
    }
    Slot& slot = m_deviceSlots[handle.index];
    const uint32_t denseIdx = slot.denseIndex;
    m_devicePathToSlot.remove(m_deviceCold[denseIdx].dbusPath);

    m_deviceHandles.erase(m_deviceHandles.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_deviceHot.erase(m_deviceHot.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_deviceCold.erase(m_deviceCold.begin() + static_cast<std::ptrdiff_t>(denseIdx));

    for (std::size_t i = denseIdx; i < m_deviceHandles.size(); ++i) {
        m_deviceSlots[m_deviceHandles[i].index].denseIndex = static_cast<uint32_t>(i);
    }

    slot.alive = false;
    slot.denseIndex = NetworkDeviceHandle::kInvalidIndex;
    ++slot.generation;
    if (slot.generation == 0) {
        slot.generation = 1;
    }
    m_freeDeviceSlots.push_back(handle.index);
    return true;
}

void NetworkStore::clearDevices()
{
    for (const NetworkDeviceHandle& h : m_deviceHandles) {
        Slot& slot = m_deviceSlots[h.index];
        slot.alive = false;
        slot.denseIndex = NetworkDeviceHandle::kInvalidIndex;
        ++slot.generation;
        if (slot.generation == 0) {
            slot.generation = 1;
        }
        m_freeDeviceSlots.push_back(h.index);
    }
    m_deviceHandles.clear();
    m_deviceHot.clear();
    m_deviceCold.clear();
    m_devicePathToSlot.clear();
}

bool NetworkStore::isValidDevice(NetworkDeviceHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= m_deviceSlots.size()) {
        return false;
    }
    const Slot& slot = m_deviceSlots[handle.index];
    return slot.alive && slot.generation == handle.generation;
}

NetworkDeviceHandle NetworkStore::findDeviceByPath(const QString& path) const noexcept
{
    const auto it = m_devicePathToSlot.constFind(path);
    if (it == m_devicePathToSlot.constEnd()) {
        return {};
    }
    const uint32_t slotIdx = it.value();
    if (slotIdx >= m_deviceSlots.size() || !m_deviceSlots[slotIdx].alive) {
        return {};
    }
    return {slotIdx, m_deviceSlots[slotIdx].generation};
}

std::optional<std::size_t> NetworkStore::deviceDenseIndex(NetworkDeviceHandle handle) const noexcept
{
    if (!isValidDevice(handle)) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(m_deviceSlots[handle.index].denseIndex);
}

const DeviceHot* NetworkStore::deviceHot(NetworkDeviceHandle handle) const noexcept
{
    if (!isValidDevice(handle)) {
        return nullptr;
    }
    return &m_deviceHot[m_deviceSlots[handle.index].denseIndex];
}

const DeviceCold* NetworkStore::deviceCold(NetworkDeviceHandle handle) const noexcept
{
    if (!isValidDevice(handle)) {
        return nullptr;
    }
    return &m_deviceCold[m_deviceSlots[handle.index].denseIndex];
}

std::size_t NetworkStore::deviceCount() const noexcept
{
    return m_deviceHandles.size();
}

std::span<const NetworkDeviceHandle> NetworkStore::deviceHandles() const noexcept
{
    return m_deviceHandles;
}

DeviceChangeMask NetworkStore::applyDeviceProperties(NetworkDeviceHandle handle, const QVariantMap& props)
{
    if (!isValidDevice(handle)) {
        return {};
    }
    const uint32_t denseIdx = m_deviceSlots[handle.index].denseIndex;
    DeviceHot& hot = m_deviceHot[denseIdx];
    DeviceCold& cold = m_deviceCold[denseIdx];
    DeviceChangeMask changed;

    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const QString& key = it.key();
        const QVariant& v = it.value();
        if (key == QLatin1String("Interface")) {
            const QString ifaceName = v.toString();
            if (cold.interfaceName != ifaceName) {
                cold.interfaceName = ifaceName;
                changed.bits |= DeviceChangeMask::InterfaceName;
            }
        } else if (key == QLatin1String("DeviceType")) {
            const NetworkDevice::DeviceType dt = deviceTypeFromRaw(v.toUInt());
            if (hot.deviceType != dt) {
                hot.deviceType = dt;
                changed.bits |= DeviceChangeMask::DeviceType;
            }
            if (hot.deviceType == NetworkDevice::Wifi && !hot.wirelessWatched) {
                changed.bits |= DeviceChangeMask::BecameWifi;
            }
        } else if (key == QLatin1String("StateReason")) {
            if (v.canConvert<QDBusArgument>()) {
                const auto arg = v.value<QDBusArgument>();
                if (arg.currentType() == QDBusArgument::StructureType) {
                    uint rawState = 0;
                    uint reason = 0;
                    arg.beginStructure();
                    arg >> rawState >> reason;
                    arg.endStructure();
                    if (hot.stateReason != reason) {
                        hot.stateReason = reason;
                        changed.bits |= DeviceChangeMask::Details;
                    }
                }
            }
        } else if (key == QLatin1String("Ip4Config")) {
            const QString nextPath = qvariant_cast<QDBusObjectPath>(v).path();
            changed.bits |= DeviceChangeMask::IpConfigPathPresent;
            if (cold.ipConfigPath != nextPath) {
                cold.ipConfigPath = nextPath;
                changed.bits |= DeviceChangeMask::IpConfigPathChanged;
            }
        } else if (key == QLatin1String("State")) {
            const NetworkDevice::DeviceState st = deviceStateFromRaw(v.toUInt());
            if (hot.state != st) {
                hot.state = st;
                changed.bits |= DeviceChangeMask::State;
            }
        } else if (key == QLatin1String("Managed")) {
            const bool m = v.toBool();
            if (hot.managed != m) {
                hot.managed = m;
                changed.bits |= DeviceChangeMask::Managed;
            }
        }
    }
    return changed;
}

DeviceChangeMask NetworkStore::applyWirelessProperties(NetworkDeviceHandle handle, const QVariantMap& props)
{
    if (!isValidDevice(handle)) {
        return {};
    }
    const uint32_t denseIdx = m_deviceSlots[handle.index].denseIndex;
    DeviceHot& hot = m_deviceHot[denseIdx];
    DeviceCold& cold = m_deviceCold[denseIdx];
    DeviceChangeMask changed;

    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const QString& key = it.key();
        const QVariant& v = it.value();
        if (key == QLatin1String("ActiveAccessPoint")) {
            QString apPath = qvariant_cast<QDBusObjectPath>(v).path();
            if (apPath == QLatin1String("/")) {
                apPath.clear();
            }
            if (cold.activeAccessPointPath != apPath) {
                cold.activeAccessPointPath = std::move(apPath);
                changed.bits |= DeviceChangeMask::ActiveAccessPointPath;
            }
        } else if (key == QLatin1String("Bitrate")) {
            const uint32_t rate = v.toUInt();
            if (hot.bitrate != rate) {
                hot.bitrate = rate;
                changed.bits |= DeviceChangeMask::Details;
            }
        } else if (key == QLatin1String("LastScan")) {
            const int64_t scan = v.toLongLong();
            if (hot.lastScan != scan) {
                hot.lastScan = scan;
                changed.bits |= DeviceChangeMask::Details;
            }
        }
    }
    return changed;
}

bool NetworkStore::setDeviceIpAddress(NetworkDeviceHandle handle, const QString& address)
{
    if (!isValidDevice(handle)) {
        return false;
    }
    DeviceCold& cold = m_deviceCold[m_deviceSlots[handle.index].denseIndex];
    if (cold.ipAddress == address) {
        return false;
    }
    cold.ipAddress = address;
    return true;
}

bool NetworkStore::markDeviceWirelessWatched(NetworkDeviceHandle handle) noexcept
{
    if (!isValidDevice(handle)) {
        return false;
    }
    DeviceHot& hot = m_deviceHot[m_deviceSlots[handle.index].denseIndex];
    if (hot.wirelessWatched) {
        return false;
    }
    hot.wirelessWatched = true;
    return true;
}

// ---------------------------------------------------------------------------
// Access points
// ---------------------------------------------------------------------------

void NetworkStore::reserveAccessPoints(std::size_t capacity)
{
    m_apSlots.reserve(capacity);
    m_apHandles.reserve(capacity);
    m_apHot.reserve(capacity);
    m_apCold.reserve(capacity);
    m_apPathToSlot.reserve(static_cast<qsizetype>(capacity));
}

AccessPointHandle NetworkStore::ensureAccessPoint(const QString& path, bool* createdOut)
{
    if (const auto it = m_apPathToSlot.constFind(path); it != m_apPathToSlot.constEnd()) {
        if (createdOut) {
            *createdOut = false;
        }
        const uint32_t slotIdx = it.value();
        return {slotIdx, m_apSlots[slotIdx].generation};
    }

    const std::size_t nextSize = m_apHandles.size() + 1;
    growGeometric(m_apHandles, nextSize);
    growGeometric(m_apHot, nextSize);
    growGeometric(m_apCold, nextSize);

    uint32_t slotIdx = 0;
    if (!m_freeApSlots.empty()) {
        slotIdx = m_freeApSlots.back();
        m_freeApSlots.pop_back();
    } else {
        slotIdx = static_cast<uint32_t>(m_apSlots.size());
        m_apSlots.push_back(Slot{});
    }

    const uint32_t denseIdx = static_cast<uint32_t>(m_apHandles.size());
    Slot& slot = m_apSlots[slotIdx];
    slot.denseIndex = denseIdx;
    slot.alive = true;

    const AccessPointHandle handle{slotIdx, slot.generation};
    m_apHandles.push_back(handle);
    m_apHot.push_back(AccessPointHot{});
    AccessPointCold cold;
    cold.dbusPath = path;
    m_apCold.push_back(std::move(cold));
    m_apPathToSlot.insert(path, slotIdx);

    if (createdOut) {
        *createdOut = true;
    }
    return handle;
}

bool NetworkStore::removeAccessPoint(AccessPointHandle handle)
{
    if (!isValidAccessPoint(handle)) {
        return false;
    }
    Slot& slot = m_apSlots[handle.index];
    const uint32_t denseIdx = slot.denseIndex;
    m_apPathToSlot.remove(m_apCold[denseIdx].dbusPath);

    m_apHandles.erase(m_apHandles.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_apHot.erase(m_apHot.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_apCold.erase(m_apCold.begin() + static_cast<std::ptrdiff_t>(denseIdx));

    for (std::size_t i = denseIdx; i < m_apHandles.size(); ++i) {
        m_apSlots[m_apHandles[i].index].denseIndex = static_cast<uint32_t>(i);
    }

    slot.alive = false;
    slot.denseIndex = AccessPointHandle::kInvalidIndex;
    ++slot.generation;
    if (slot.generation == 0) {
        slot.generation = 1;
    }
    m_freeApSlots.push_back(handle.index);
    return true;
}

void NetworkStore::clearAccessPoints()
{
    for (const AccessPointHandle& h : m_apHandles) {
        Slot& slot = m_apSlots[h.index];
        slot.alive = false;
        slot.denseIndex = AccessPointHandle::kInvalidIndex;
        ++slot.generation;
        if (slot.generation == 0) {
            slot.generation = 1;
        }
        m_freeApSlots.push_back(h.index);
    }
    m_apHandles.clear();
    m_apHot.clear();
    m_apCold.clear();
    m_apPathToSlot.clear();
}

bool NetworkStore::isValidAccessPoint(AccessPointHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= m_apSlots.size()) {
        return false;
    }
    const Slot& slot = m_apSlots[handle.index];
    return slot.alive && slot.generation == handle.generation;
}

AccessPointHandle NetworkStore::findAccessPointByPath(const QString& path) const noexcept
{
    const auto it = m_apPathToSlot.constFind(path);
    if (it == m_apPathToSlot.constEnd()) {
        return {};
    }
    const uint32_t slotIdx = it.value();
    if (slotIdx >= m_apSlots.size() || !m_apSlots[slotIdx].alive) {
        return {};
    }
    return {slotIdx, m_apSlots[slotIdx].generation};
}

std::optional<std::size_t> NetworkStore::accessPointDenseIndex(AccessPointHandle handle) const noexcept
{
    if (!isValidAccessPoint(handle)) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(m_apSlots[handle.index].denseIndex);
}

const AccessPointHot* NetworkStore::accessPointHot(AccessPointHandle handle) const noexcept
{
    if (!isValidAccessPoint(handle)) {
        return nullptr;
    }
    return &m_apHot[m_apSlots[handle.index].denseIndex];
}

const AccessPointCold* NetworkStore::accessPointCold(AccessPointHandle handle) const noexcept
{
    if (!isValidAccessPoint(handle)) {
        return nullptr;
    }
    return &m_apCold[m_apSlots[handle.index].denseIndex];
}

std::size_t NetworkStore::accessPointCount() const noexcept
{
    return m_apHandles.size();
}

std::span<const AccessPointHandle> NetworkStore::accessPointHandles() const noexcept
{
    return m_apHandles;
}

AccessPointChangeMask NetworkStore::applyAccessPointProperties(AccessPointHandle handle, const QVariantMap& props)
{
    if (!isValidAccessPoint(handle)) {
        return {};
    }
    const uint32_t denseIdx = m_apSlots[handle.index].denseIndex;
    AccessPointHot& hot = m_apHot[denseIdx];
    AccessPointCold& cold = m_apCold[denseIdx];
    const SecurityKind oldSecurity = hot.securityKind;
    bool flagsTouched = false;
    AccessPointChangeMask changed;

    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        const QString& key = it.key();
        const QVariant& v = it.value();
        if (key == QLatin1String("Ssid")) {
            const QString ssid = QString::fromUtf8(v.toByteArray());
            if (cold.ssid != ssid) {
                cold.ssid = ssid;
                changed.bits |= AccessPointChangeMask::Ssid;
            }
        } else if (key == QLatin1String("Strength")) {
            const int32_t strength = static_cast<int32_t>(v.toUInt());
            if (hot.strength != strength) {
                hot.strength = strength;
                changed.bits |= AccessPointChangeMask::Strength;
            }
        } else if (key == QLatin1String("Frequency")) {
            const int32_t freq = static_cast<int32_t>(v.toUInt());
            if (hot.frequency != freq) {
                hot.frequency = freq;
                changed.bits |= AccessPointChangeMask::Frequency;
            }
        } else if (key == QLatin1String("HwAddress")) {
            const QString bssid = v.toString();
            if (cold.bssid != bssid) {
                cold.bssid = bssid;
                changed.bits |= AccessPointChangeMask::Bssid;
            }
        } else if (key == QLatin1String("Flags")) {
            hot.flags = v.toUInt();
            flagsTouched = true;
        } else if (key == QLatin1String("WpaFlags")) {
            hot.wpaFlags = v.toUInt();
            flagsTouched = true;
        } else if (key == QLatin1String("RsnFlags")) {
            hot.rsnFlags = v.toUInt();
            flagsTouched = true;
        }
    }

    if (flagsTouched) {
        hot.securityKind = securityKindFromFlags(hot.flags, hot.wpaFlags, hot.rsnFlags);
        if (hot.securityKind != oldSecurity) {
            changed.bits |= AccessPointChangeMask::Security;
        }
    }
    return changed;
}

// ---------------------------------------------------------------------------
// Saved connections
// ---------------------------------------------------------------------------

void NetworkStore::reserveConnections(std::size_t capacity)
{
    m_connSlots.reserve(capacity);
    m_connHandles.reserve(capacity);
    m_connHot.reserve(capacity);
    m_connCold.reserve(capacity);
    m_connPathToSlot.reserve(static_cast<qsizetype>(capacity));
}

NetworkConnectionHandle NetworkStore::ensureConnection(const QString& path, bool* createdOut)
{
    if (const auto it = m_connPathToSlot.constFind(path); it != m_connPathToSlot.constEnd()) {
        if (createdOut) {
            *createdOut = false;
        }
        const uint32_t slotIdx = it.value();
        return {slotIdx, m_connSlots[slotIdx].generation};
    }

    const std::size_t nextSize = m_connHandles.size() + 1;
    growGeometric(m_connHandles, nextSize);
    growGeometric(m_connHot, nextSize);
    growGeometric(m_connCold, nextSize);

    uint32_t slotIdx = 0;
    if (!m_freeConnSlots.empty()) {
        slotIdx = m_freeConnSlots.back();
        m_freeConnSlots.pop_back();
    } else {
        slotIdx = static_cast<uint32_t>(m_connSlots.size());
        m_connSlots.push_back(Slot{});
    }

    const uint32_t denseIdx = static_cast<uint32_t>(m_connHandles.size());
    Slot& slot = m_connSlots[slotIdx];
    slot.denseIndex = denseIdx;
    slot.alive = true;

    const NetworkConnectionHandle handle{slotIdx, slot.generation};
    m_connHandles.push_back(handle);
    m_connHot.push_back(ConnectionHot{});
    ConnectionCold cold;
    cold.dbusPath = path;
    m_connCold.push_back(std::move(cold));
    m_connPathToSlot.insert(path, slotIdx);

    if (createdOut) {
        *createdOut = true;
    }
    return handle;
}

bool NetworkStore::removeConnection(NetworkConnectionHandle handle)
{
    if (!isValidConnection(handle)) {
        return false;
    }
    Slot& slot = m_connSlots[handle.index];
    const uint32_t denseIdx = slot.denseIndex;
    m_connPathToSlot.remove(m_connCold[denseIdx].dbusPath);

    m_connHandles.erase(m_connHandles.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_connHot.erase(m_connHot.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_connCold.erase(m_connCold.begin() + static_cast<std::ptrdiff_t>(denseIdx));

    for (std::size_t i = denseIdx; i < m_connHandles.size(); ++i) {
        m_connSlots[m_connHandles[i].index].denseIndex = static_cast<uint32_t>(i);
    }

    slot.alive = false;
    slot.denseIndex = NetworkConnectionHandle::kInvalidIndex;
    ++slot.generation;
    if (slot.generation == 0) {
        slot.generation = 1;
    }
    m_freeConnSlots.push_back(handle.index);
    return true;
}

void NetworkStore::clearConnections()
{
    for (const NetworkConnectionHandle& h : m_connHandles) {
        Slot& slot = m_connSlots[h.index];
        slot.alive = false;
        slot.denseIndex = NetworkConnectionHandle::kInvalidIndex;
        ++slot.generation;
        if (slot.generation == 0) {
            slot.generation = 1;
        }
        m_freeConnSlots.push_back(h.index);
    }
    m_connHandles.clear();
    m_connHot.clear();
    m_connCold.clear();
    m_connPathToSlot.clear();
}

bool NetworkStore::isValidConnection(NetworkConnectionHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= m_connSlots.size()) {
        return false;
    }
    const Slot& slot = m_connSlots[handle.index];
    return slot.alive && slot.generation == handle.generation;
}

NetworkConnectionHandle NetworkStore::findConnectionByPath(const QString& path) const noexcept
{
    const auto it = m_connPathToSlot.constFind(path);
    if (it == m_connPathToSlot.constEnd()) {
        return {};
    }
    const uint32_t slotIdx = it.value();
    if (slotIdx >= m_connSlots.size() || !m_connSlots[slotIdx].alive) {
        return {};
    }
    return {slotIdx, m_connSlots[slotIdx].generation};
}

std::optional<std::size_t> NetworkStore::connectionDenseIndex(NetworkConnectionHandle handle) const noexcept
{
    if (!isValidConnection(handle)) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(m_connSlots[handle.index].denseIndex);
}

const ConnectionHot* NetworkStore::connectionHot(NetworkConnectionHandle handle) const noexcept
{
    if (!isValidConnection(handle)) {
        return nullptr;
    }
    return &m_connHot[m_connSlots[handle.index].denseIndex];
}

const ConnectionCold* NetworkStore::connectionCold(NetworkConnectionHandle handle) const noexcept
{
    if (!isValidConnection(handle)) {
        return nullptr;
    }
    return &m_connCold[m_connSlots[handle.index].denseIndex];
}

std::size_t NetworkStore::connectionCount() const noexcept
{
    return m_connHandles.size();
}

std::span<const NetworkConnectionHandle> NetworkStore::connectionHandles() const noexcept
{
    return m_connHandles;
}

ConnectionChangeMask NetworkStore::applyConnectionSettings(NetworkConnectionHandle handle, const QString& id,
                                                           const QString& uuid, const QString& connectionType,
                                                           const QString& ssid, const QString& security,
                                                           bool autoConnect)
{
    if (!isValidConnection(handle)) {
        return {};
    }
    const uint32_t denseIdx = m_connSlots[handle.index].denseIndex;
    ConnectionHot& hot = m_connHot[denseIdx];
    ConnectionCold& cold = m_connCold[denseIdx];
    ConnectionChangeMask changed;

    if (cold.id != id) {
        cold.id = id;
        changed.bits |= ConnectionChangeMask::Id;
    }
    if (cold.uuid != uuid) {
        cold.uuid = uuid;
        changed.bits |= ConnectionChangeMask::Uuid;
    }
    if (cold.connectionType != connectionType) {
        cold.connectionType = connectionType;
        changed.bits |= ConnectionChangeMask::ConnectionType;
    }
    if (cold.ssid != ssid) {
        cold.ssid = ssid;
        changed.bits |= ConnectionChangeMask::Settings;
    }
    if (cold.security != security) {
        cold.security = security;
        changed.bits |= ConnectionChangeMask::Settings;
    }
    if (hot.autoConnect != autoConnect) {
        hot.autoConnect = autoConnect;
        changed.bits |= ConnectionChangeMask::Settings;
    }
    return changed;
}

} // namespace PhosphorServiceNetwork
