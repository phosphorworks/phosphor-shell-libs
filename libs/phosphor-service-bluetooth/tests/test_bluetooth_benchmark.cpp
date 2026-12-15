// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for phosphor-service-bluetooth. Measures CPU time and heap
// allocation counts on representative BluetoothHost, BluetoothDevice, and
// BluetoothDeviceModel workloads. Covers device discovery churn, RSSI scan
// update bursts, model role reads, and adapter filter switches.

#include <PhosphorServiceBluetooth/BluetoothAdapter.h>
#include <PhosphorServiceBluetooth/BluetoothAdapterModel.h>
#include <PhosphorServiceBluetooth/BluetoothDevice.h>
#include <PhosphorServiceBluetooth/BluetoothDeviceModel.h>
#include <PhosphorServiceBluetooth/BluetoothHost.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDeadlineTimer>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QScopeGuard>
#include <QTest>
#include <QVariantMap>

#include <chrono>
#include <cstdlib>
#include <new>
#include <vector>

using namespace PhosphorServiceBluetooth;

using InterfaceMap = QMap<QString, QVariantMap>;
using ManagedObjectMap = QMap<QDBusObjectPath, InterfaceMap>;
Q_DECLARE_METATYPE(InterfaceMap)
Q_DECLARE_METATYPE(ManagedObjectMap)

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_BT_BENCH_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_BT_BENCH_ASAN 1
#else
#define PHOSPHOR_BT_BENCH_ASAN 0
#endif
#else
#define PHOSPHOR_BT_BENCH_ASAN 0
#endif

namespace {

#if !PHOSPHOR_BT_BENCH_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
thread_local std::size_t t_allocBytes = 0;
#endif

struct AllocScope
{
    AllocScope()
    {
#if !PHOSPHOR_BT_BENCH_ASAN
        t_allocCount = 0;
        t_allocBytes = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocScope()
    {
#if !PHOSPHOR_BT_BENCH_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_BT_BENCH_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
    [[nodiscard]] std::size_t bytes() const
    {
#if !PHOSPHOR_BT_BENCH_ASAN
        return t_allocBytes;
#else
        return 0;
#endif
    }
};

void logBench(const char* name, int items, long long us, const AllocScope& allocs)
{
#if !PHOSPHOR_BT_BENCH_ASAN
    qInfo("[bench] %s (%d items): %lld us, %zu allocs, %zu bytes", name, items, us, allocs.count(), allocs.bytes());
#else
    Q_UNUSED(allocs)
    qInfo("[bench] %s (%d items): %lld us, allocs n/a (ASan)", name, items, us);
#endif
}

constexpr auto kBenchService = "org.phosphor_works.Test.BluetoothBench";
constexpr auto kAdapter0Path = "/org/bluez/hci0";
constexpr auto kAdapter1Path = "/org/bluez/hci1";
constexpr auto kAdapterIface = "org.bluez.Adapter1";
constexpr auto kDeviceIface = "org.bluez.Device1";
constexpr int kDeviceCount = 64;
constexpr int kRssiRounds = 50;

QVariantMap makeAdapterProps(int idx)
{
    return {{QStringLiteral("Address"), QStringLiteral("00:11:22:33:44:0%1").arg(idx)},
            {QStringLiteral("Name"), QStringLiteral("hci%1").arg(idx)},
            {QStringLiteral("Alias"), QStringLiteral("Adapter %1").arg(idx)},
            {QStringLiteral("Powered"), true},
            {QStringLiteral("Discoverable"), false},
            {QStringLiteral("Pairable"), true},
            {QStringLiteral("Discovering"), true}};
}

QVariantMap makeDeviceProps(int idx)
{
    const QString adapterPath = (idx % 2 == 0) ? QLatin1String(kAdapter0Path) : QLatin1String(kAdapter1Path);
    return {{QStringLiteral("Address"), QStringLiteral("AA:BB:CC:DD:EE:%1").arg(idx, 2, 16, QLatin1Char('0'))},
            {QStringLiteral("Name"), QStringLiteral("BLE Device %1").arg(idx)},
            {QStringLiteral("Alias"), QStringLiteral("BLE Alias %1").arg(idx)},
            {QStringLiteral("Icon"), QStringLiteral("audio-headphones")},
            {QStringLiteral("Paired"), (idx % 4) == 0},
            {QStringLiteral("Trusted"), (idx % 4) == 0},
            {QStringLiteral("Blocked"), false},
            {QStringLiteral("Connected"), (idx % 8) == 0},
            {QStringLiteral("RSSI"), -60 - (idx % 30)},
            {QStringLiteral("Adapter"), QVariant::fromValue(QDBusObjectPath(adapterPath))},
            {QStringLiteral("UUIDs"), QStringList{QStringLiteral("0000110b-0000-1000-8000-00805f9b34fb")}}};
}

QString makeDevicePath(int idx)
{
    const char* adapterPath = (idx % 2 == 0) ? kAdapter0Path : kAdapter1Path;
    return QStringLiteral("%1/dev_AA_BB_CC_DD_EE_%2").arg(QLatin1String(adapterPath)).arg(idx, 2, 16, QLatin1Char('0'));
}

class BenchFakeBluez : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.DBus.ObjectManager")

public:
    explicit BenchFakeBluez(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    ManagedObjectMap objects;

    void emitRemoved(const QString& path, const QStringList& ifaces)
    {
        Q_EMIT InterfacesRemoved(QDBusObjectPath(path), ifaces);
    }

public Q_SLOTS:
    ManagedObjectMap GetManagedObjects() const
    {
        return objects;
    }

Q_SIGNALS:
    void InterfacesAdded(const QDBusObjectPath& path, InterfaceMap interfaces);
    void InterfacesRemoved(const QDBusObjectPath& path, QStringList interfaces);
};

} // namespace

#if !PHOSPHOR_BT_BENCH_ASAN
#if defined(__GNUC__) && !defined(__clang__)
#define PHOSPHOR_BT_BENCH_NOINLINE __attribute__((noinline))
#else
#define PHOSPHOR_BT_BENCH_NOINLINE
#endif

PHOSPHOR_BT_BENCH_NOINLINE void* operator new(std::size_t size)
{
    if (t_countAllocs) {
        ++t_allocCount;
        t_allocBytes += size;
    }
    if (size == 0)
        size = 1;
    void* ptr = std::malloc(size);
    if (!ptr)
        std::abort();
    return ptr;
}

PHOSPHOR_BT_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (t_countAllocs) {
        ++t_allocCount;
        t_allocBytes += size;
    }
    const std::size_t align = static_cast<std::size_t>(alignment);
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr)
        std::abort();
    return ptr;
}

PHOSPHOR_BT_BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

PHOSPHOR_BT_BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

PHOSPHOR_BT_BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

PHOSPHOR_BT_BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class BluetoothBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QLoggingCategory::setFilterRules(QStringLiteral("phosphor.service.bluetooth.*.debug=false"));
        qDBusRegisterMetaType<InterfaceMap>();
        qDBusRegisterMetaType<ManagedObjectMap>();
    }

    void benchmarkDeviceEnumerationAndCascadeRemove();
    void benchmarkRssiScanStorm();
    void benchmarkDeviceModelRoleReads();
    void benchmarkAdapterFilterSwitch();
};

void BluetoothBenchmark::benchmarkDeviceEnumerationAndCascadeRemove()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        QSKIP("no session bus available");
    QVERIFY(bus.registerService(QLatin1String(kBenchService)));
    const auto unregService = qScopeGuard([&bus]() {
        bus.unregisterService(QLatin1String(kBenchService));
    });

    BenchFakeBluez fake;
    fake.objects.insert(QDBusObjectPath(QLatin1String(kAdapter0Path)),
                        InterfaceMap{{QLatin1String(kAdapterIface), makeAdapterProps(0)}});
    fake.objects.insert(QDBusObjectPath(QLatin1String(kAdapter1Path)),
                        InterfaceMap{{QLatin1String(kAdapterIface), makeAdapterProps(1)}});
    for (int i = 0; i < kDeviceCount; ++i) {
        fake.objects.insert(QDBusObjectPath(makeDevicePath(i)),
                            InterfaceMap{{QLatin1String(kDeviceIface), makeDeviceProps(i)}});
    }
    QVERIFY(bus.registerObject(QStringLiteral("/"), &fake,
                               QDBusConnection::ExportAdaptors | QDBusConnection::ExportAllContents));
    const auto unregObject = qScopeGuard([&bus]() {
        bus.unregisterObject(QStringLiteral("/"));
    });

    auto waitForPred = [](auto pred) -> bool {
        QDeadlineTimer deadline(3000);
        while (!pred() && !deadline.hasExpired())
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        return pred();
    };

    auto runCycle = [&]() -> bool {
        BluetoothHost host(bus, QLatin1String(kBenchService));
        BluetoothAdapterModel adapterModel;
        BluetoothDeviceModel deviceModel;
        adapterModel.setHost(&host);
        deviceModel.setHost(&host);

        if (!waitForPred([&]() {
                return deviceModel.rowCount() == kDeviceCount && adapterModel.rowCount() == 2;
            })) {
            return false;
        }

        fake.emitRemoved(QLatin1String(kAdapter0Path), {QLatin1String(kAdapterIface)});
        fake.emitRemoved(QLatin1String(kAdapter1Path), {QLatin1String(kAdapterIface)});
        return waitForPred([&]() {
            return deviceModel.rowCount() == 0 && adapterModel.rowCount() == 0;
        });
    };

    // Warm up.
    QVERIFY(runCycle());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = runCycle();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        QVERIFY(ok);
        logBench("deviceEnumAndCascadeRemove", kDeviceCount, static_cast<long long>(us), allocs);
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    bool benchOk = false;
    QBENCHMARK_ONCE {
        benchOk = runCycle();
    }
    QVERIFY(benchOk);
}

void BluetoothBenchmark::benchmarkRssiScanStorm()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        QSKIP("no session bus available");
    QVERIFY(bus.registerService(QLatin1String(kBenchService)));
    const auto unregService = qScopeGuard([&bus]() {
        bus.unregisterService(QLatin1String(kBenchService));
    });

    BenchFakeBluez fake;
    fake.objects.insert(QDBusObjectPath(QLatin1String(kAdapter0Path)),
                        InterfaceMap{{QLatin1String(kAdapterIface), makeAdapterProps(0)}});
    fake.objects.insert(QDBusObjectPath(QLatin1String(kAdapter1Path)),
                        InterfaceMap{{QLatin1String(kAdapterIface), makeAdapterProps(1)}});
    for (int i = 0; i < kDeviceCount; ++i) {
        fake.objects.insert(QDBusObjectPath(makeDevicePath(i)),
                            InterfaceMap{{QLatin1String(kDeviceIface), makeDeviceProps(i)}});
    }
    QVERIFY(bus.registerObject(QStringLiteral("/"), &fake,
                               QDBusConnection::ExportAdaptors | QDBusConnection::ExportAllContents));
    const auto unregObject = qScopeGuard([&bus]() {
        bus.unregisterObject(QStringLiteral("/"));
    });

    BluetoothHost host(bus, QLatin1String(kBenchService));
    BluetoothDeviceModel model;
    model.setHost(&host);
    QTRY_COMPARE(model.rowCount(), kDeviceCount);

    const QList<BluetoothDevice*> devices = host.devices();
    QCOMPARE(devices.size(), kDeviceCount);

    const QString iface = QLatin1String(kDeviceIface);
    const QStringList emptyInvalidated;
    std::vector<QVariantMap> updates;
    updates.reserve(kRssiRounds);
    for (int r = 0; r < kRssiRounds; ++r) {
        QVariantMap m;
        m.insert(QStringLiteral("RSSI"), -90 + (r % 50));
        updates.push_back(std::move(m));
    }

    // Verify slot dispatch on warm-up.
    for (int i = 0; i < kDeviceCount; ++i) {
        QVERIFY(QMetaObject::invokeMethod(devices.at(i), "_q_onPropertiesChanged", Qt::DirectConnection,
                                          Q_ARG(QString, iface), Q_ARG(QVariantMap, updates[0]),
                                          Q_ARG(QStringList, emptyInvalidated)));
    }
    QCOMPARE(model.data(model.index(0), BluetoothDeviceModel::RssiRole).toInt(), -90);

    auto runStorm = [&]() {
        for (int r = 0; r < kRssiRounds; ++r) {
            const QVariantMap& upd = updates[static_cast<size_t>(r)];
            for (int i = 0; i < kDeviceCount; ++i) {
                QMetaObject::invokeMethod(devices.at(i), "_q_onPropertiesChanged", Qt::DirectConnection,
                                          Q_ARG(QString, iface), Q_ARG(QVariantMap, upd),
                                          Q_ARG(QStringList, emptyInvalidated));
            }
        }
    };

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        runStorm();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("rssiScanStorm", kDeviceCount * kRssiRounds, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        runStorm();
    }
}

void BluetoothBenchmark::benchmarkDeviceModelRoleReads()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        QSKIP("no session bus available");
    QVERIFY(bus.registerService(QLatin1String(kBenchService)));
    const auto unregService = qScopeGuard([&bus]() {
        bus.unregisterService(QLatin1String(kBenchService));
    });

    BenchFakeBluez fake;
    fake.objects.insert(QDBusObjectPath(QLatin1String(kAdapter0Path)),
                        InterfaceMap{{QLatin1String(kAdapterIface), makeAdapterProps(0)}});
    fake.objects.insert(QDBusObjectPath(QLatin1String(kAdapter1Path)),
                        InterfaceMap{{QLatin1String(kAdapterIface), makeAdapterProps(1)}});
    for (int i = 0; i < kDeviceCount; ++i) {
        fake.objects.insert(QDBusObjectPath(makeDevicePath(i)),
                            InterfaceMap{{QLatin1String(kDeviceIface), makeDeviceProps(i)}});
    }
    QVERIFY(bus.registerObject(QStringLiteral("/"), &fake,
                               QDBusConnection::ExportAdaptors | QDBusConnection::ExportAllContents));
    const auto unregObject = qScopeGuard([&bus]() {
        bus.unregisterObject(QStringLiteral("/"));
    });

    BluetoothHost host(bus, QLatin1String(kBenchService));
    BluetoothDeviceModel model;
    model.setHost(&host);
    QTRY_COMPARE(model.rowCount(), kDeviceCount);
    QVERIFY(!model.data(model.index(0), BluetoothDeviceModel::NameRole).toString().isEmpty());

    std::size_t sink = 0;
    auto readAll = [&]() {
        sink += static_cast<std::size_t>(model.roleNames().size());
        for (int row = 0; row < kDeviceCount; ++row) {
            const QModelIndex idx = model.index(row);
            sink += static_cast<std::size_t>(model.data(idx, BluetoothDeviceModel::AddressRole).toString().size());
            sink += static_cast<std::size_t>(model.data(idx, BluetoothDeviceModel::NameRole).toString().size());
            sink += static_cast<std::size_t>(model.data(idx, BluetoothDeviceModel::AliasRole).toString().size());
            sink += static_cast<std::size_t>(model.data(idx, BluetoothDeviceModel::IconRole).toString().size());
            sink += model.data(idx, BluetoothDeviceModel::PairedRole).toBool() ? 1u : 0u;
            sink += model.data(idx, BluetoothDeviceModel::ConnectedRole).toBool() ? 1u : 0u;
            sink += static_cast<std::size_t>(model.data(idx, BluetoothDeviceModel::RssiRole).toInt() + 128);
            sink += static_cast<std::size_t>(model.data(idx, BluetoothDeviceModel::AdapterRole).toString().size());
        }
    };

    readAll();

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        for (int r = 0; r < 10; ++r)
            readAll();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("deviceModelRoleReads", kDeviceCount * 80, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        for (int r = 0; r < 10; ++r)
            readAll();
    }
    QVERIFY(sink > 0);
}

void BluetoothBenchmark::benchmarkAdapterFilterSwitch()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        QSKIP("no session bus available");
    QVERIFY(bus.registerService(QLatin1String(kBenchService)));
    const auto unregService = qScopeGuard([&bus]() {
        bus.unregisterService(QLatin1String(kBenchService));
    });

    BenchFakeBluez fake;
    fake.objects.insert(QDBusObjectPath(QLatin1String(kAdapter0Path)),
                        InterfaceMap{{QLatin1String(kAdapterIface), makeAdapterProps(0)}});
    fake.objects.insert(QDBusObjectPath(QLatin1String(kAdapter1Path)),
                        InterfaceMap{{QLatin1String(kAdapterIface), makeAdapterProps(1)}});
    for (int i = 0; i < kDeviceCount; ++i) {
        fake.objects.insert(QDBusObjectPath(makeDevicePath(i)),
                            InterfaceMap{{QLatin1String(kDeviceIface), makeDeviceProps(i)}});
    }
    QVERIFY(bus.registerObject(QStringLiteral("/"), &fake,
                               QDBusConnection::ExportAdaptors | QDBusConnection::ExportAllContents));
    const auto unregObject = qScopeGuard([&bus]() {
        bus.unregisterObject(QStringLiteral("/"));
    });

    BluetoothHost host(bus, QLatin1String(kBenchService));
    BluetoothDeviceModel model;
    model.setHost(&host);
    QTRY_COMPARE(model.rowCount(), kDeviceCount);
    QCOMPARE(host.adapterCount(), 2);

    BluetoothAdapter* a0 = host.adapterAt(0);
    BluetoothAdapter* a1 = host.adapterAt(1);
    QVERIFY(a0 && a1);

    auto runSwitches = [&]() {
        for (int r = 0; r < 20; ++r) {
            model.setAdapter(a0);
            model.setAdapter(a1);
            model.setAdapter(nullptr);
        }
    };

    runSwitches();
    QCOMPARE(model.rowCount(), kDeviceCount);

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        runSwitches();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("adapterFilterSwitch", 60, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        runSwitches();
    }
}

QTEST_GUILESS_MAIN(BluetoothBenchmark)
#include "test_bluetooth_benchmark.moc"
