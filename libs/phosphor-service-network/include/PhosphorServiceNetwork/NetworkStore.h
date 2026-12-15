// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNetwork/NetworkDevice.h>
#include <PhosphorServiceNetwork/NetworkHost.h>
#include <PhosphorServiceNetwork/phosphorservicenetwork_export.h>

#include <QHash>
#include <QString>
#include <QVariantMap>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace PhosphorServiceNetwork {

// Generational handle for a device stored in NetworkStore.
struct PHOSPHORSERVICENETWORK_EXPORT NetworkDeviceHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const NetworkDeviceHandle&) const noexcept = default;
};

// Generational handle for an access point stored in NetworkStore.
struct PHOSPHORSERVICENETWORK_EXPORT AccessPointHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const AccessPointHandle&) const noexcept = default;
};

// Generational handle for a saved connection profile stored in NetworkStore.
struct PHOSPHORSERVICENETWORK_EXPORT NetworkConnectionHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const NetworkConnectionHandle&) const noexcept = default;
};

// Tagged security classification derived from NM80211ApFlags and
// NM80211ApSecurityFlags.
enum class SecurityKind : uint8_t {
    Open = 0,
    Wep,
    Wpa,
    Wpa2,
    Wpa3,
    Enterprise8021x,
};

struct PHOSPHORSERVICENETWORK_EXPORT ManagerState
{
    bool available = false;
    bool networkingEnabled = false;
    bool wirelessEnabled = false;
    bool wirelessHardwareEnabled = false;
    bool wwanSupported = false;
    bool wwanEnabled = false;
    bool wwanHardwareEnabled = false;
    NetworkHost::Connectivity connectivity = NetworkHost::UnknownConnectivity;
    QString primaryConnectionType;
    QString connectivityCheckUri;
};

struct PHOSPHORSERVICENETWORK_EXPORT DeviceHot
{
    NetworkDevice::DeviceType deviceType = NetworkDevice::Unknown;
    NetworkDevice::DeviceState state = NetworkDevice::UnknownState;
    uint32_t stateReason = 0;
    uint32_t bitrate = 0;
    int64_t lastScan = -1;
    bool managed = false;
    bool wirelessWatched = false;
};

struct PHOSPHORSERVICENETWORK_EXPORT DeviceCold
{
    QString dbusPath;
    QString interfaceName;
    QString activeAccessPointPath;
    QString ipAddress;
    QString ipConfigPath;
};

struct PHOSPHORSERVICENETWORK_EXPORT AccessPointHot
{
    int32_t strength = 0;
    int32_t frequency = 0;
    uint32_t flags = 0;
    uint32_t wpaFlags = 0;
    uint32_t rsnFlags = 0;
    SecurityKind securityKind = SecurityKind::Open;
};

struct PHOSPHORSERVICENETWORK_EXPORT AccessPointCold
{
    QString dbusPath;
    QString ssid;
    QString bssid;
};

struct PHOSPHORSERVICENETWORK_EXPORT ConnectionHot
{
    bool autoConnect = true;
};

struct PHOSPHORSERVICENETWORK_EXPORT ConnectionCold
{
    QString dbusPath;
    QString id;
    QString uuid;
    QString connectionType;
    QString ssid;
    QString security;
};

// Bitmask returned by single-pass manager property updates.
struct PHOSPHORSERVICENETWORK_EXPORT ManagerChangeMask
{
    static constexpr uint32_t None = 0;
    static constexpr uint32_t Available = 1u << 0;
    static constexpr uint32_t NetworkingEnabled = 1u << 1;
    static constexpr uint32_t WirelessEnabled = 1u << 2;
    static constexpr uint32_t WirelessHardwareEnabled = 1u << 3;
    static constexpr uint32_t Wwan = 1u << 4;
    static constexpr uint32_t Connectivity = 1u << 5;
    static constexpr uint32_t PrimaryConnectionType = 1u << 6;
    static constexpr uint32_t ConnectivityCheckUri = 1u << 7;

    uint32_t bits = None;

    [[nodiscard]] constexpr bool any() const noexcept
    {
        return bits != None;
    }
    [[nodiscard]] constexpr bool has(uint32_t flag) const noexcept
    {
        return (bits & flag) != 0;
    }
};

// Bitmask returned by single-pass device and wireless property updates.
// IpConfigPathPresent, IpConfigPathChanged, and BecameWifi are host and facade
// control flags rather than observable property changes. Use anyObservable()
// before notifying models or facades.
struct PHOSPHORSERVICENETWORK_EXPORT DeviceChangeMask
{
    static constexpr uint32_t None = 0;
    static constexpr uint32_t InterfaceName = 1u << 0;
    static constexpr uint32_t DeviceType = 1u << 1;
    static constexpr uint32_t State = 1u << 2;
    static constexpr uint32_t Managed = 1u << 3;
    static constexpr uint32_t ActiveAccessPointPath = 1u << 4;
    static constexpr uint32_t Details = 1u << 5;
    static constexpr uint32_t IpConfigPathPresent = 1u << 6;
    static constexpr uint32_t IpConfigPathChanged = 1u << 7;
    static constexpr uint32_t BecameWifi = 1u << 8;
    static constexpr uint32_t ObservableBits =
        InterfaceName | DeviceType | State | Managed | ActiveAccessPointPath | Details;

    uint32_t bits = None;

    [[nodiscard]] constexpr bool any() const noexcept
    {
        return bits != None;
    }
    [[nodiscard]] constexpr bool anyObservable() const noexcept
    {
        return (bits & ObservableBits) != None;
    }
    [[nodiscard]] constexpr bool has(uint32_t flag) const noexcept
    {
        return (bits & flag) != 0;
    }
};

// Bitmask returned by single-pass access-point property updates.
struct PHOSPHORSERVICENETWORK_EXPORT AccessPointChangeMask
{
    static constexpr uint32_t None = 0;
    static constexpr uint32_t Ssid = 1u << 0;
    static constexpr uint32_t Strength = 1u << 1;
    static constexpr uint32_t Frequency = 1u << 2;
    static constexpr uint32_t Bssid = 1u << 3;
    static constexpr uint32_t Security = 1u << 4;

    uint32_t bits = None;

    [[nodiscard]] constexpr bool any() const noexcept
    {
        return bits != None;
    }
    [[nodiscard]] constexpr bool has(uint32_t flag) const noexcept
    {
        return (bits & flag) != 0;
    }
};

// Bitmask returned by connection profile updates.
struct PHOSPHORSERVICENETWORK_EXPORT ConnectionChangeMask
{
    static constexpr uint32_t None = 0;
    static constexpr uint32_t Id = 1u << 0;
    static constexpr uint32_t Uuid = 1u << 1;
    static constexpr uint32_t ConnectionType = 1u << 2;
    static constexpr uint32_t Settings = 1u << 3;

    uint32_t bits = None;

    [[nodiscard]] constexpr bool any() const noexcept
    {
        return bits != None;
    }
    [[nodiscard]] constexpr bool has(uint32_t flag) const noexcept
    {
        return (bits & flag) != 0;
    }
};

// QObject-free data-oriented NetworkManager state store.
//
// Holds manager scalar state alongside three generational slot maps (devices,
// access points, and saved connections) with dense hot and cold arrays.
// Single-pass property application avoids repeated map lookups and allocates
// zero heap memory on steady-state updates.
class PHOSPHORSERVICENETWORK_EXPORT NetworkStore
{
public:
    NetworkStore();
    ~NetworkStore();

    NetworkStore(const NetworkStore&) = delete;
    NetworkStore& operator=(const NetworkStore&) = delete;
    NetworkStore(NetworkStore&& other) noexcept;
    NetworkStore& operator=(NetworkStore&& other) noexcept;

    // Pure protocol validation and enum mapping helpers.
    [[nodiscard]] static bool isValidDevicePath(const QString& path) noexcept;
    [[nodiscard]] static bool isValidWpaPassphrase(const QString& passphrase) noexcept;
    [[nodiscard]] static NetworkDevice::DeviceType deviceTypeFromRaw(uint raw) noexcept;
    [[nodiscard]] static NetworkDevice::DeviceState deviceStateFromRaw(uint raw) noexcept;
    [[nodiscard]] static NetworkHost::Connectivity connectivityFromRaw(uint raw) noexcept;
    [[nodiscard]] static SecurityKind securityKindFromFlags(uint flags, uint wpaFlags, uint rsnFlags) noexcept;
    [[nodiscard]] static QString securityLabel(SecurityKind kind);

    // Manager state.
    [[nodiscard]] const ManagerState& manager() const noexcept;
    [[nodiscard]] ManagerChangeMask setAvailable(bool value) noexcept;
    [[nodiscard]] ManagerChangeMask applyManagerProperties(const QVariantMap& props);
    [[nodiscard]] ManagerChangeMask resetManagerState();

    // Devices.
    void reserveDevices(std::size_t capacity);
    NetworkDeviceHandle ensureDevice(const QString& path, bool* createdOut = nullptr);
    bool removeDevice(NetworkDeviceHandle handle);
    void clearDevices();
    [[nodiscard]] bool isValidDevice(NetworkDeviceHandle handle) const noexcept;
    [[nodiscard]] NetworkDeviceHandle findDeviceByPath(const QString& path) const noexcept;
    [[nodiscard]] std::optional<std::size_t> deviceDenseIndex(NetworkDeviceHandle handle) const noexcept;
    [[nodiscard]] const DeviceHot* deviceHot(NetworkDeviceHandle handle) const noexcept;
    [[nodiscard]] const DeviceCold* deviceCold(NetworkDeviceHandle handle) const noexcept;
    [[nodiscard]] std::size_t deviceCount() const noexcept;
    [[nodiscard]] std::span<const NetworkDeviceHandle> deviceHandles() const noexcept;
    [[nodiscard]] DeviceChangeMask applyDeviceProperties(NetworkDeviceHandle handle, const QVariantMap& props);
    [[nodiscard]] DeviceChangeMask applyWirelessProperties(NetworkDeviceHandle handle, const QVariantMap& props);
    bool setDeviceIpAddress(NetworkDeviceHandle handle, const QString& address);
    bool markDeviceWirelessWatched(NetworkDeviceHandle handle) noexcept;

    // Access points.
    void reserveAccessPoints(std::size_t capacity);
    AccessPointHandle ensureAccessPoint(const QString& path, bool* createdOut = nullptr);
    bool removeAccessPoint(AccessPointHandle handle);
    void clearAccessPoints();
    [[nodiscard]] bool isValidAccessPoint(AccessPointHandle handle) const noexcept;
    [[nodiscard]] AccessPointHandle findAccessPointByPath(const QString& path) const noexcept;
    [[nodiscard]] std::optional<std::size_t> accessPointDenseIndex(AccessPointHandle handle) const noexcept;
    [[nodiscard]] const AccessPointHot* accessPointHot(AccessPointHandle handle) const noexcept;
    [[nodiscard]] const AccessPointCold* accessPointCold(AccessPointHandle handle) const noexcept;
    [[nodiscard]] std::size_t accessPointCount() const noexcept;
    [[nodiscard]] std::span<const AccessPointHandle> accessPointHandles() const noexcept;
    [[nodiscard]] AccessPointChangeMask applyAccessPointProperties(AccessPointHandle handle, const QVariantMap& props);

    // Saved connection profiles.
    void reserveConnections(std::size_t capacity);
    NetworkConnectionHandle ensureConnection(const QString& path, bool* createdOut = nullptr);
    bool removeConnection(NetworkConnectionHandle handle);
    void clearConnections();
    [[nodiscard]] bool isValidConnection(NetworkConnectionHandle handle) const noexcept;
    [[nodiscard]] NetworkConnectionHandle findConnectionByPath(const QString& path) const noexcept;
    [[nodiscard]] std::optional<std::size_t> connectionDenseIndex(NetworkConnectionHandle handle) const noexcept;
    [[nodiscard]] const ConnectionHot* connectionHot(NetworkConnectionHandle handle) const noexcept;
    [[nodiscard]] const ConnectionCold* connectionCold(NetworkConnectionHandle handle) const noexcept;
    [[nodiscard]] std::size_t connectionCount() const noexcept;
    [[nodiscard]] std::span<const NetworkConnectionHandle> connectionHandles() const noexcept;
    [[nodiscard]] ConnectionChangeMask applyConnectionSettings(NetworkConnectionHandle handle, const QString& id,
                                                               const QString& uuid, const QString& connectionType,
                                                               const QString& ssid, const QString& security,
                                                               bool autoConnect);

private:
    struct Slot
    {
        uint32_t denseIndex = std::numeric_limits<uint32_t>::max();
        uint32_t generation = 1;
        bool alive = false;
    };

    ManagerState m_manager;

    // Device slot map + dense SoA tables (preserves insertion order on removal
    // so model row indices match dense indices directly).
    std::vector<Slot> m_deviceSlots;
    std::vector<uint32_t> m_freeDeviceSlots;
    std::vector<NetworkDeviceHandle> m_deviceHandles;
    std::vector<DeviceHot> m_deviceHot;
    std::vector<DeviceCold> m_deviceCold;
    QHash<QString, uint32_t> m_devicePathToSlot;

    // AccessPoint slot map + dense SoA tables.
    std::vector<Slot> m_apSlots;
    std::vector<uint32_t> m_freeApSlots;
    std::vector<AccessPointHandle> m_apHandles;
    std::vector<AccessPointHot> m_apHot;
    std::vector<AccessPointCold> m_apCold;
    QHash<QString, uint32_t> m_apPathToSlot;

    // Connection slot map + dense SoA tables.
    std::vector<Slot> m_connSlots;
    std::vector<uint32_t> m_freeConnSlots;
    std::vector<NetworkConnectionHandle> m_connHandles;
    std::vector<ConnectionHot> m_connHot;
    std::vector<ConnectionCold> m_connCold;
    QHash<QString, uint32_t> m_connPathToSlot;
};

} // namespace PhosphorServiceNetwork
