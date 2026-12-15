// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/NetworkStore.h>

#include <QDBusObjectPath>
#include <QtTest/QtTest>

#include <algorithm>
#include <cstdlib>
#include <new>

using namespace PhosphorServiceNetwork;

namespace {

thread_local bool g_trackAllocs = false;
thread_local quint64 g_allocCount = 0;

#if defined(__SANITIZE_ADDRESS__)
#define NETWORK_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NETWORK_UNDER_ASAN 1
#endif
#endif

#if defined(__GNUC__) && !defined(__clang__)
#define TEST_NOINLINE __attribute__((noinline))
#else
#define TEST_NOINLINE
#endif

} // namespace

#if !defined(NETWORK_UNDER_ASAN)
TEST_NOINLINE void* operator new(std::size_t size)
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    void* ptr = std::malloc(size == 0 ? 1 : size);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

TEST_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    return std::malloc(size == 0 ? 1 : size);
}

TEST_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

TEST_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

TEST_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

TEST_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

TEST_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

TEST_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestNetworkStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void protocolValidationAndEnumHelpers();
    void deviceSlotMapLifecycleAndSinglePassProps();
    void accessPointSlotMapAndSecurityClassification();
    void connectionSlotMapAndSettingsUpdate();
    void moveSemanticsResetSourceManagerState();
    void steadyStateUpdatesAllocateZeroHeapMemory();
};

void TestNetworkStore::protocolValidationAndEnumHelpers()
{
    QVERIFY(NetworkStore::isValidDevicePath(QStringLiteral("/org/freedesktop/NetworkManager/Devices/0")));
    QVERIFY(!NetworkStore::isValidDevicePath(QStringLiteral("/org/freedesktop/NetworkManager/Devices/")));
    QVERIFY(!NetworkStore::isValidDevicePath(QStringLiteral("/org/freedesktop/NetworkManager")));
    QVERIFY(!NetworkStore::isValidDevicePath(QString()));

    QVERIFY(NetworkStore::isValidWpaPassphrase(QStringLiteral("hunter22")));
    QVERIFY(!NetworkStore::isValidWpaPassphrase(QStringLiteral("short")));
    QVERIFY(!NetworkStore::isValidWpaPassphrase(QStringLiteral("a").repeated(64) + u'a'));
    QVERIFY(NetworkStore::isValidWpaPassphrase(QStringLiteral("0123456789abcdef").repeated(4)));
    QVERIFY(!NetworkStore::isValidWpaPassphrase(QStringLiteral("zzzzzzzzzzzzzzzz").repeated(4)));
    QVERIFY(!NetworkStore::isValidWpaPassphrase(QStringLiteral("bad\npassphrase")));

    QCOMPARE(NetworkStore::deviceTypeFromRaw(2u), NetworkDevice::Wifi);
    QCOMPARE(NetworkStore::deviceTypeFromRaw(29u), NetworkDevice::Wireguard);
    QCOMPARE(NetworkStore::deviceTypeFromRaw(999u), NetworkDevice::Unknown);

    QCOMPARE(NetworkStore::deviceStateFromRaw(100u), NetworkDevice::Activated);
    QCOMPARE(NetworkStore::deviceStateFromRaw(77u), NetworkDevice::UnknownState);

    QCOMPARE(NetworkStore::connectivityFromRaw(4u), NetworkHost::Full);
    QCOMPARE(NetworkStore::connectivityFromRaw(99u), NetworkHost::UnknownConnectivity);

    QCOMPARE(NetworkStore::securityKindFromFlags(0, 0, 0), SecurityKind::Open);
    QCOMPARE(NetworkStore::securityKindFromFlags(1, 0, 0), SecurityKind::Wep);
    QCOMPARE(NetworkStore::securityKindFromFlags(1, 0x100, 0), SecurityKind::Wpa);
    QCOMPARE(NetworkStore::securityKindFromFlags(1, 0, 0x100), SecurityKind::Wpa2);
    QCOMPARE(NetworkStore::securityKindFromFlags(1, 0x200, 0), SecurityKind::Enterprise8021x);
    QCOMPARE(NetworkStore::securityKindFromFlags(1, 0, 0x200), SecurityKind::Enterprise8021x);
    QCOMPARE(NetworkStore::securityKindFromFlags(1, 0, 0x400), SecurityKind::Wpa3);
    QCOMPARE(NetworkStore::securityLabel(SecurityKind::Wpa3), QStringLiteral("WPA3"));
    QCOMPARE(NetworkStore::securityLabel(SecurityKind::Enterprise8021x), QStringLiteral("802.1X"));
    QCOMPARE(NetworkStore::securityLabel(SecurityKind::Open), QString());
}

void TestNetworkStore::deviceSlotMapLifecycleAndSinglePassProps()
{
    NetworkStore store;
    QCOMPARE(store.deviceCount(), std::size_t{0});
    QVERIFY(!store.isValidDevice(NetworkDeviceHandle{}));

    bool created = false;
    const QString path0 = QStringLiteral("/org/freedesktop/NetworkManager/Devices/0");
    const QString path1 = QStringLiteral("/org/freedesktop/NetworkManager/Devices/1");
    const NetworkDeviceHandle h0 = store.ensureDevice(path0, &created);
    QVERIFY(created);
    QVERIFY(store.isValidDevice(h0));
    QCOMPARE(store.ensureDevice(path0, &created), h0);
    QVERIFY(!created);

    const NetworkDeviceHandle h1 = store.ensureDevice(path1, &created);
    QVERIFY(created);
    QCOMPARE(store.deviceCount(), std::size_t{2});
    QCOMPARE(store.deviceDenseIndex(h0), std::optional<std::size_t>{0});
    QCOMPARE(store.deviceDenseIndex(h1), std::optional<std::size_t>{1});

    const DeviceChangeMask mask =
        store.applyDeviceProperties(h0,
                                    QVariantMap{{QStringLiteral("Interface"), QStringLiteral("wlan0")},
                                                {QStringLiteral("DeviceType"), 2u},
                                                {QStringLiteral("State"), 100u},
                                                {QStringLiteral("Managed"), true}});
    QVERIFY(mask.has(DeviceChangeMask::InterfaceName));
    QVERIFY(mask.has(DeviceChangeMask::DeviceType));
    QVERIFY(mask.has(DeviceChangeMask::State));
    QVERIFY(mask.has(DeviceChangeMask::Managed));
    QVERIFY(mask.has(DeviceChangeMask::BecameWifi));

    const DeviceHot* hot = store.deviceHot(h0);
    const DeviceCold* cold = store.deviceCold(h0);
    QVERIFY(hot != nullptr);
    QVERIFY(cold != nullptr);
    QCOMPARE(cold->interfaceName, QStringLiteral("wlan0"));
    QCOMPARE(hot->deviceType, NetworkDevice::Wifi);
    QCOMPARE(hot->state, NetworkDevice::Activated);
    QVERIFY(hot->managed);

    const DeviceChangeMask wMask = store.applyWirelessProperties(
        h0,
        QVariantMap{{QStringLiteral("ActiveAccessPoint"),
                     QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/freedesktop/NetworkManager/AP/1")))},
                    {QStringLiteral("Bitrate"), 433000u},
                    {QStringLiteral("LastScan"), qint64(999)}});
    QVERIFY(wMask.has(DeviceChangeMask::ActiveAccessPointPath));
    QVERIFY(wMask.has(DeviceChangeMask::Details));
    QCOMPARE(cold->activeAccessPointPath, QStringLiteral("/org/freedesktop/NetworkManager/AP/1"));
    QCOMPARE(hot->bitrate, 433000u);
    QCOMPARE(hot->lastScan, qint64(999));

    QVERIFY(store.removeDevice(h0));
    QVERIFY(!store.isValidDevice(h0));
    QCOMPARE(store.deviceHot(h0), nullptr);
    QCOMPARE(store.deviceDenseIndex(h1), std::optional<std::size_t>{0});

    // Reusing freed slot bumps generation so old handle h0 never aliases it.
    const NetworkDeviceHandle h2 = store.ensureDevice(path0, &created);
    QVERIFY(created);
    QCOMPARE(h2.index, h0.index);
    QVERIFY(h2.generation != h0.generation);
    QVERIFY(!store.isValidDevice(h0));
    QVERIFY(store.isValidDevice(h2));
}

void TestNetworkStore::accessPointSlotMapAndSecurityClassification()
{
    NetworkStore store;
    const QString path = QStringLiteral("/org/freedesktop/NetworkManager/AccessPoints/7");
    bool created = false;
    const AccessPointHandle h = store.ensureAccessPoint(path, &created);
    QVERIFY(created);
    QVERIFY(store.isValidAccessPoint(h));

    const AccessPointChangeMask mask =
        store.applyAccessPointProperties(h,
                                         QVariantMap{{QStringLiteral("Ssid"), QByteArray("HomeNet")},
                                                     {QStringLiteral("Strength"), uchar(78)},
                                                     {QStringLiteral("Frequency"), 5200u},
                                                     {QStringLiteral("HwAddress"), QStringLiteral("11:22:33:44:55:66")},
                                                     {QStringLiteral("RsnFlags"), 0x400u}});
    QVERIFY(mask.has(AccessPointChangeMask::Ssid));
    QVERIFY(mask.has(AccessPointChangeMask::Strength));
    QVERIFY(mask.has(AccessPointChangeMask::Frequency));
    QVERIFY(mask.has(AccessPointChangeMask::Bssid));
    QVERIFY(mask.has(AccessPointChangeMask::Security));

    const AccessPointHot* hot = store.accessPointHot(h);
    const AccessPointCold* cold = store.accessPointCold(h);
    QVERIFY(hot != nullptr);
    QVERIFY(cold != nullptr);
    QCOMPARE(cold->ssid, QStringLiteral("HomeNet"));
    QCOMPARE(hot->strength, 78);
    QCOMPARE(hot->frequency, 5200);
    QCOMPARE(hot->securityKind, SecurityKind::Wpa3);

    // Repeating the same values reports no change.
    const AccessPointChangeMask repeat = store.applyAccessPointProperties(
        h, QVariantMap{{QStringLiteral("Strength"), uchar(78)}, {QStringLiteral("RsnFlags"), 0x400u}});
    QVERIFY(!repeat.any());

    QVERIFY(store.removeAccessPoint(h));
    QVERIFY(!store.isValidAccessPoint(h));
}

void TestNetworkStore::connectionSlotMapAndSettingsUpdate()
{
    NetworkStore store;
    const QString path = QStringLiteral("/org/freedesktop/NetworkManager/Settings/3");
    bool created = false;
    const NetworkConnectionHandle h = store.ensureConnection(path, &created);
    QVERIFY(created);

    const ConnectionChangeMask mask = store.applyConnectionSettings(
        h, QStringLiteral("Work"), QStringLiteral("uuid-1"), QStringLiteral("802-11-wireless"),
        QStringLiteral("WorkWifi"), QStringLiteral("wpa-psk"), false);
    QVERIFY(mask.has(ConnectionChangeMask::Id));
    QVERIFY(mask.has(ConnectionChangeMask::Uuid));
    QVERIFY(mask.has(ConnectionChangeMask::ConnectionType));
    QVERIFY(mask.has(ConnectionChangeMask::Settings));

    const ConnectionHot* hot = store.connectionHot(h);
    const ConnectionCold* cold = store.connectionCold(h);
    QVERIFY(hot != nullptr);
    QVERIFY(cold != nullptr);
    QCOMPARE(cold->id, QStringLiteral("Work"));
    QCOMPARE(cold->ssid, QStringLiteral("WorkWifi"));
    QVERIFY(!hot->autoConnect);

    store.clearConnections();
    QCOMPARE(store.connectionCount(), std::size_t{0});
    QVERIFY(!store.isValidConnection(h));
}

void TestNetworkStore::moveSemanticsResetSourceManagerState()
{
    NetworkStore source;
    QVERIFY(source.setAvailable(true).has(ManagerChangeMask::Available));
    QVERIFY(source
                .applyManagerProperties(
                    QVariantMap{{QStringLiteral("NetworkingEnabled"), true}, {QStringLiteral("Connectivity"), 4u}})
                .has(ManagerChangeMask::Connectivity));
    const NetworkDeviceHandle h = source.ensureDevice(QStringLiteral("/org/freedesktop/NetworkManager/Devices/0"));
    QVERIFY(source.isValidDevice(h));

    NetworkStore dest(std::move(source));
    QVERIFY(dest.manager().available);
    QCOMPARE(dest.manager().connectivity, NetworkHost::Full);
    QVERIFY(dest.isValidDevice(h));

    // Moved-from store has reset scalar manager state.
    QVERIFY(!source.manager().available);
    QVERIFY(!source.manager().networkingEnabled);
    QCOMPARE(source.manager().connectivity, NetworkHost::UnknownConnectivity);

    // resetManagerState clears connectivityCheckUri as well.
    QVERIFY(dest.applyManagerProperties(
                    QVariantMap{{QStringLiteral("ConnectivityCheckUri"), QStringLiteral("https://example.test/check")}})
                .has(ManagerChangeMask::ConnectivityCheckUri));
    const ManagerChangeMask resetMask = dest.resetManagerState();
    QVERIFY(resetMask.has(ManagerChangeMask::Available));
    QVERIFY(resetMask.has(ManagerChangeMask::Connectivity));
    QVERIFY(resetMask.has(ManagerChangeMask::ConnectivityCheckUri));
    QVERIFY(dest.manager().connectivityCheckUri.isEmpty());

    // Repeated Ip4Config without change does not report anyObservable().
    const QVariantMap ipMap{{QStringLiteral("Ip4Config"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/")))}};
    const DeviceChangeMask firstIp = dest.applyDeviceProperties(h, ipMap);
    QVERIFY(firstIp.has(DeviceChangeMask::IpConfigPathPresent));
    QVERIFY(!firstIp.anyObservable());
    const DeviceChangeMask repeatIp = dest.applyDeviceProperties(h, ipMap);
    QVERIFY(repeatIp.has(DeviceChangeMask::IpConfigPathPresent));
    QVERIFY(!repeatIp.has(DeviceChangeMask::IpConfigPathChanged));
    QVERIFY(!repeatIp.anyObservable());
}

void TestNetworkStore::steadyStateUpdatesAllocateZeroHeapMemory()
{
    NetworkStore store;
    const QString devPath = QStringLiteral("/org/freedesktop/NetworkManager/Devices/0");
    const QString apPath = QStringLiteral("/org/freedesktop/NetworkManager/AccessPoints/0");

#if !defined(NETWORK_UNDER_ASAN)
    // Cross-DSO positive baseline: verify global operator new intercepts
    // allocations inside libPhosphorServiceNetwork.so.
    g_allocCount = 0;
    g_trackAllocs = true;
    const NetworkDeviceHandle dev = store.ensureDevice(devPath);
    const AccessPointHandle ap = store.ensureAccessPoint(apPath);
    g_trackAllocs = false;
    QVERIFY2(g_allocCount >= 1, "global operator new hook must observe shared-library allocations");
#else
    const NetworkDeviceHandle dev = store.ensureDevice(devPath);
    const AccessPointHandle ap = store.ensureAccessPoint(apPath);
#endif

    const QVariantMap devUpdate{{QStringLiteral("State"), 100u}, {QStringLiteral("Managed"), true}};
    const QVariantMap apUpdate{{QStringLiteral("Strength"), uchar(82)}, {QStringLiteral("Frequency"), 5180u}};
    const QVariantMap mgrUpdate{{QStringLiteral("Connectivity"), 4u}, {QStringLiteral("WirelessEnabled"), true}};

    g_allocCount = 0;
    g_trackAllocs = true;

    const DeviceChangeMask dm = store.applyDeviceProperties(dev, devUpdate);
    const AccessPointChangeMask am = store.applyAccessPointProperties(ap, apUpdate);
    const ManagerChangeMask mm = store.applyManagerProperties(mgrUpdate);
    const DeviceHot* dh = store.deviceHot(dev);
    const AccessPointHot* ah = store.accessPointHot(ap);

    g_trackAllocs = false;
    const quint64 allocs = g_allocCount;

    QVERIFY(dm.has(DeviceChangeMask::State));
    QVERIFY(am.has(AccessPointChangeMask::Strength));
    QVERIFY(mm.has(ManagerChangeMask::Connectivity));
    QVERIFY(dh != nullptr);
    QVERIFY(ah != nullptr);
    QCOMPARE(dh->state, NetworkDevice::Activated);
    QCOMPARE(ah->strength, 82);
#if !defined(NETWORK_UNDER_ASAN)
    QCOMPARE(allocs, quint64{0});
#else
    Q_UNUSED(allocs);
#endif
}

QTEST_GUILESS_MAIN(TestNetworkStore)

#include "test_networkstore.moc"
