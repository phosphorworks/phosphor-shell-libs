// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/AccessPoint.h>
#include <PhosphorServiceNetwork/AccessPointModel.h>
#include <PhosphorServiceNetwork/NetworkConnection.h>
#include <PhosphorServiceNetwork/NetworkConnectionModel.h>
#include <PhosphorServiceNetwork/NetworkDevice.h>
#include <PhosphorServiceNetwork/NetworkDeviceModel.h>
#include <PhosphorServiceNetwork/NetworkHost.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVirtualObject>
#include <QDeadlineTimer>
#include <QtTest/QtTest>

#include <algorithm>
#include <cstdlib>
#include <new>

using namespace PhosphorServiceNetwork;
using Settings = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(Settings)

namespace {

thread_local bool g_countAllocs = false;
thread_local quint64 g_allocCount = 0;
thread_local quint64 g_allocBytes = 0;

struct AllocScope
{
    AllocScope()
    {
        g_allocCount = 0;
        g_allocBytes = 0;
        g_countAllocs = true;
    }
    ~AllocScope()
    {
        g_countAllocs = false;
    }
    quint64 count() const
    {
        return g_allocCount;
    }
    quint64 bytes() const
    {
        return g_allocBytes;
    }
};

#if defined(__SANITIZE_ADDRESS__)
#define NETWORK_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NETWORK_UNDER_ASAN 1
#endif
#endif

#if defined(__GNUC__) && !defined(__clang__)
#define BENCH_NOINLINE __attribute__((noinline))
#else
#define BENCH_NOINLINE
#endif

void logAllocs(const char* name, quint64 count, quint64 bytes)
{
#if defined(NETWORK_UNDER_ASAN)
    Q_UNUSED(count);
    Q_UNUSED(bytes);
    qInfo() << name << "allocs: n/a (ASan)";
#else
    qInfo() << name << "allocs:" << count << "bytes:" << bytes;
#endif
}

} // namespace

#if !defined(NETWORK_UNDER_ASAN)
BENCH_NOINLINE void* operator new(std::size_t size)
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    void* ptr = std::malloc(size == 0 ? 1 : size);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

namespace NetworkBench {

constexpr int kDeviceCount = 24;
constexpr int kApCount = 80;
constexpr int kConnectionCount = 40;

const QString kManagerPath = QStringLiteral("/org/freedesktop/NetworkManager");

template<typename Pred>
bool waitUntil(Pred&& pred, int timeoutMs = 5000)
{
    QDeadlineTimer deadline(timeoutMs);
    while (!pred()) {
        if (deadline.hasExpired()) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return true;
}

class BenchNmFixture : public QDBusVirtualObject
{
public:
    QList<QDBusObjectPath> devicePaths;
    QList<QDBusObjectPath> apPaths;
    QList<QDBusObjectPath> connPaths;

    BenchNmFixture()
    {
        devicePaths.reserve(kDeviceCount);
        for (int i = 0; i < kDeviceCount; ++i) {
            devicePaths.append(QDBusObjectPath(QStringLiteral("/org/freedesktop/NetworkManager/Devices/%1").arg(i)));
        }
        apPaths.reserve(kApCount);
        for (int i = 0; i < kApCount; ++i) {
            apPaths.append(QDBusObjectPath(QStringLiteral("/org/freedesktop/NetworkManager/AccessPoints/%1").arg(i)));
        }
        connPaths.reserve(kConnectionCount);
        for (int i = 0; i < kConnectionCount; ++i) {
            connPaths.append(QDBusObjectPath(QStringLiteral("/org/freedesktop/NetworkManager/Settings/%1").arg(i)));
        }
    }

    QString introspect(const QString&) const override
    {
        return {};
    }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& bus) override
    {
        QVariantList result;
        const QString member = message.member();
        const QString path = message.path();
        if (member == QLatin1String("GetAll")) {
            const QString iface = message.arguments().value(0).toString();
            QVariantMap props;
            if (iface == QLatin1String("org.freedesktop.NetworkManager")) {
                props = {{QStringLiteral("NetworkingEnabled"), true},
                         {QStringLiteral("WirelessEnabled"), true},
                         {QStringLiteral("WirelessHardwareEnabled"), true},
                         {QStringLiteral("Connectivity"), 4u},
                         {QStringLiteral("PrimaryConnectionType"), QStringLiteral("802-11-wireless")}};
            } else if (iface == QLatin1String("org.freedesktop.NetworkManager.Device")) {
                const int idx = path.mid(path.lastIndexOf(u'/') + 1).toInt();
                props = {{QStringLiteral("Interface"), QStringLiteral("wlan%1").arg(idx)},
                         {QStringLiteral("DeviceType"), idx == 0 ? 2u : 1u},
                         {QStringLiteral("State"), 100u},
                         {QStringLiteral("Managed"), true}};
            } else if (iface == QLatin1String("org.freedesktop.NetworkManager.Device.Wireless")) {
                props = {{QStringLiteral("ActiveAccessPoint"), QVariant::fromValue(apPaths.first())},
                         {QStringLiteral("Bitrate"), 866700u},
                         {QStringLiteral("LastScan"), qint64(42000)}};
            } else if (iface == QLatin1String("org.freedesktop.NetworkManager.AccessPoint")) {
                const int idx = path.mid(path.lastIndexOf(u'/') + 1).toInt();
                props = {{QStringLiteral("Ssid"), QStringLiteral("OfficeNet-%1").arg(idx).toUtf8()},
                         {QStringLiteral("Strength"), static_cast<uchar>(20 + (idx % 80))},
                         {QStringLiteral("Frequency"), (idx % 2 == 0) ? 5180u : 2437u},
                         {QStringLiteral("HwAddress"),
                          QStringLiteral("AA:BB:CC:DD:EE:%1").arg(idx % 256, 2, 16, QLatin1Char('0')).toUpper()},
                         {QStringLiteral("Flags"), 1u},
                         {QStringLiteral("WpaFlags"), 0u},
                         {QStringLiteral("RsnFlags"), (idx % 3 == 0) ? 0x400u : 0x100u}};
            }
            result << props;
        } else if (member == QLatin1String("GetDevices")) {
            result << QVariant::fromValue(devicePaths);
        } else if (member == QLatin1String("GetAllAccessPoints")) {
            result << QVariant::fromValue(apPaths);
        } else if (member == QLatin1String("ListConnections")) {
            result << QVariant::fromValue(connPaths);
        } else if (member == QLatin1String("GetSettings")) {
            const int idx = path.mid(path.lastIndexOf(u'/') + 1).toInt();
            result << QVariant::fromValue(
                Settings{{QStringLiteral("connection"),
                          {{QStringLiteral("id"), QStringLiteral("Profile %1").arg(idx)},
                           {QStringLiteral("uuid"),
                            QStringLiteral("00000000-0000-0000-0000-%1").arg(idx, 12, 10, QLatin1Char('0'))},
                           {QStringLiteral("type"), QStringLiteral("802-11-wireless")},
                           {QStringLiteral("autoconnect"), true}}},
                         {QStringLiteral("802-11-wireless"),
                          {{QStringLiteral("ssid"), QStringLiteral("OfficeNet-%1").arg(idx).toUtf8()}}},
                         {QStringLiteral("802-11-wireless-security"),
                          {{QStringLiteral("key-mgmt"), QStringLiteral("wpa-psk")}}}});
        }
        bus.send(message.createReply(result));
        return true;
    }
};

} // namespace NetworkBench

using namespace NetworkBench;

class TestNetworkBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void accessPointScanAndStrengthStorm();
    void deviceEnumAndModelRoleReads();
    void connectionModelLoadAndRoleReads();

private:
    BenchNmFixture m_fixture;
    QDBusConnection m_serverBus = QDBusConnection(QStringLiteral("bench-uninit"));
};

void TestNetworkBenchmark::initTestCase()
{
    const QByteArray sessionAddr = qgetenv("DBUS_SESSION_BUS_ADDRESS");
    if (sessionAddr.isEmpty()) {
        QSKIP("no session bus available");
    }
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", sessionAddr);
    qDBusRegisterMetaType<Settings>();
    m_serverBus = QDBusConnection::connectToBus(QString::fromUtf8(sessionAddr), QStringLiteral("network-bench-server"));
    QVERIFY(m_serverBus.isConnected());
    QVERIFY(m_serverBus.registerService(QStringLiteral("org.freedesktop.NetworkManager")));
    QVERIFY(m_serverBus.registerVirtualObject(kManagerPath, &m_fixture, QDBusConnection::SubPath));
}

void TestNetworkBenchmark::cleanupTestCase()
{
    m_serverBus.unregisterObject(kManagerPath);
    m_serverBus.unregisterService(QStringLiteral("org.freedesktop.NetworkManager"));
    QDBusConnection::disconnectFromBus(QStringLiteral("network-bench-server"));
}

void TestNetworkBenchmark::accessPointScanAndStrengthStorm()
{
    NetworkDevice wifiDevice(m_fixture.devicePaths.first().path());
    QVERIFY(waitUntil([&] {
        return wifiDevice.deviceType() == NetworkDevice::Wifi;
    }));

    const auto runOnce = [&](bool measureReadsOnly) {
        AccessPointModel model;
        model.setDevice(&wifiDevice);
        if (!waitUntil([&] {
                return model.rowCount() == kApCount
                    && !model.data(model.index(kApCount - 1), AccessPointModel::SsidRole).toString().isEmpty();
            })) {
            return -1;
        }

        // Simulate a Wi-Fi strength update storm across all 80 APs.
        for (int round = 0; round < 2; ++round) {
            for (int i = 0; i < kApCount; ++i) {
                QDBusMessage sig = QDBusMessage::createSignal(m_fixture.apPaths.at(i).path(),
                                                              QStringLiteral("org.freedesktop.DBus.Properties"),
                                                              QStringLiteral("PropertiesChanged"));
                QVariantMap changed{{QStringLiteral("Strength"), static_cast<uchar>(30 + ((i + round * 7) % 70))}};
                sig << QStringLiteral("org.freedesktop.NetworkManager.AccessPoint") << changed << QStringList{};
                m_serverBus.send(sig);
            }
            const int expectedLast = 30 + (((kApCount - 1) + round * 7) % 70);
            if (!waitUntil([&] {
                    return model.data(model.index(kApCount - 1), AccessPointModel::StrengthRole).toInt()
                        == expectedLast;
                })) {
                return -1;
            }
        }

        static constexpr int kRoles[] = {
            AccessPointModel::SsidRole,  AccessPointModel::StrengthRole, AccessPointModel::FrequencyRole,
            AccessPointModel::BssidRole, AccessPointModel::SecurityRole, AccessPointModel::SecuredRole,
        };

        auto readAll = [&]() {
            int sum = 0;
            for (int rep = 0; rep < 5; ++rep) {
                const auto roles = model.roleNames();
                sum += static_cast<int>(roles.size());
                for (int r = 0; r < kApCount; ++r) {
                    const QModelIndex idx = model.index(r);
                    for (int role : kRoles) {
                        if (model.data(idx, role).isValid()) {
                            ++sum;
                        }
                    }
                }
            }
            return sum;
        };

        if (measureReadsOnly) {
            AllocScope scope;
            const int sum = readAll();
            logAllocs("accessPointModelRoleReads", scope.count(), scope.bytes());
            return sum;
        }
        return readAll();
    };

    // Warm once, then capture allocation counts outside QBENCHMARK.
    QVERIFY(runOnce(false) > 0);
    {
        AllocScope scope;
        QVERIFY(runOnce(false) > 0);
        logAllocs("accessPointScanAndStrengthStorm", scope.count(), scope.bytes());
    }
    QVERIFY(runOnce(true) > 0);

    int sink = 0;
    QBENCHMARK_ONCE {
        sink = runOnce(false);
    }
    QVERIFY(sink > 0);
    QCoreApplication::processEvents();
}

void TestNetworkBenchmark::deviceEnumAndModelRoleReads()
{
    const auto runOnce = [&](bool measureReadsOnly) {
        NetworkHost host;
        NetworkDeviceModel model;
        model.setHost(&host);
        if (!waitUntil([&] {
                return model.rowCount() == kDeviceCount
                    && !model.data(model.index(kDeviceCount - 1), NetworkDeviceModel::InterfaceNameRole)
                            .toString()
                            .isEmpty();
            })) {
            return -1;
        }

        static constexpr int kRoles[] = {
            NetworkDeviceModel::InterfaceNameRole,
            NetworkDeviceModel::DeviceTypeRole,
            NetworkDeviceModel::StateRole,
            NetworkDeviceModel::ManagedRole,
        };

        auto readAll = [&]() {
            int sum = 0;
            for (int rep = 0; rep < 20; ++rep) {
                const auto roles = model.roleNames();
                sum += static_cast<int>(roles.size());
                for (int r = 0; r < kDeviceCount; ++r) {
                    const QModelIndex idx = model.index(r);
                    for (int role : kRoles) {
                        if (model.data(idx, role).isValid()) {
                            ++sum;
                        }
                    }
                }
            }
            return sum;
        };

        if (measureReadsOnly) {
            AllocScope scope;
            const int sum = readAll();
            logAllocs("deviceModelRoleReads", scope.count(), scope.bytes());
            return sum;
        }
        return readAll();
    };

    QVERIFY(runOnce(false) > 0);
    {
        AllocScope scope;
        QVERIFY(runOnce(false) > 0);
        logAllocs("deviceEnumAndModelRoleReads", scope.count(), scope.bytes());
    }
    QVERIFY(runOnce(true) > 0);

    int sink = 0;
    QBENCHMARK_ONCE {
        sink = runOnce(false);
    }
    QVERIFY(sink > 0);
    QCoreApplication::processEvents();
}

void TestNetworkBenchmark::connectionModelLoadAndRoleReads()
{
    const auto runOnce = [&](bool measureReadsOnly) {
        NetworkConnectionModel model;
        if (!waitUntil([&] {
                return model.rowCount() == kConnectionCount
                    && !model.data(model.index(kConnectionCount - 1), NetworkConnectionModel::IdRole)
                            .toString()
                            .isEmpty();
            })) {
            return -1;
        }

        static constexpr int kRoles[] = {
            NetworkConnectionModel::IdRole,
            NetworkConnectionModel::UuidRole,
            NetworkConnectionModel::ConnectionTypeRole,
        };

        auto readAll = [&]() {
            int sum = 0;
            for (int rep = 0; rep < 20; ++rep) {
                const auto roles = model.roleNames();
                sum += static_cast<int>(roles.size());
                for (int r = 0; r < kConnectionCount; ++r) {
                    const QModelIndex idx = model.index(r);
                    for (int role : kRoles) {
                        if (model.data(idx, role).isValid()) {
                            ++sum;
                        }
                    }
                }
            }
            return sum;
        };

        if (measureReadsOnly) {
            AllocScope scope;
            const int sum = readAll();
            logAllocs("connectionModelRoleReads", scope.count(), scope.bytes());
            return sum;
        }
        return readAll();
    };

    QVERIFY(runOnce(false) > 0);
    {
        AllocScope scope;
        QVERIFY(runOnce(false) > 0);
        logAllocs("connectionModelLoadAndRoleReads", scope.count(), scope.bytes());
    }
    QVERIFY(runOnce(true) > 0);

    int sink = 0;
    QBENCHMARK_ONCE {
        sink = runOnce(false);
    }
    QVERIFY(sink > 0);
    QCoreApplication::processEvents();
}

QTEST_GUILESS_MAIN(TestNetworkBenchmark)

#include "test_network_benchmark.moc"
