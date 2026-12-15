// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceUPower/UPowerDevice.h>
#include <PhosphorServiceUPower/UPowerDeviceModel.h>
#include <PhosphorServiceUPower/UPowerHost.h>
#include <PhosphorServiceUPower/UPowerStore.h>

#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QMetaObject>
#include <QScopeGuard>
#include <QTest>
#include <QVariantMap>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>
#include <utility>
#include <vector>

using namespace PhosphorServiceUPower;

#if defined(__SANITIZE_ADDRESS__)
#define UPOWER_BENCH_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define UPOWER_BENCH_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(UPOWER_BENCH_UNDER_ASAN)
thread_local bool g_trackAllocs = false;
thread_local uint64_t g_allocCount = 0;
thread_local uint64_t g_allocBytes = 0;

struct AllocScope
{
    uint64_t count = 0;
    uint64_t bytes = 0;

    AllocScope()
    {
        g_allocCount = 0;
        g_allocBytes = 0;
        g_trackAllocs = true;
    }

    ~AllocScope()
    {
        g_trackAllocs = false;
        count = g_allocCount;
        bytes = g_allocBytes;
    }

    void finish()
    {
        g_trackAllocs = false;
        count = g_allocCount;
        bytes = g_allocBytes;
    }
};
#endif

const QString kHostPath = QStringLiteral("/org/freedesktop/UPower");
const QString kDeviceIface = QStringLiteral("org.freedesktop.UPower.Device");

QVariantMap makeFullDeviceProps(double pct, double energy, double rate)
{
    QVariantMap m;
    m.insert(QStringLiteral("Percentage"), pct);
    m.insert(QStringLiteral("State"), uint(UPowerDevice::Discharging));
    m.insert(QStringLiteral("Type"), uint(UPowerDevice::Battery));
    m.insert(QStringLiteral("TimeToEmpty"), qlonglong(18000));
    m.insert(QStringLiteral("TimeToFull"), qlonglong(0));
    m.insert(QStringLiteral("Energy"), energy);
    m.insert(QStringLiteral("EnergyFull"), 50.0);
    m.insert(QStringLiteral("EnergyFullDesign"), 55.0);
    m.insert(QStringLiteral("EnergyRate"), rate);
    m.insert(QStringLiteral("NativePath"), QStringLiteral("BAT0"));
    m.insert(QStringLiteral("Model"), QStringLiteral("L20M4P71"));
    m.insert(QStringLiteral("IconName"), QStringLiteral("battery-good-symbolic"));
    m.insert(QStringLiteral("PowerSupply"), true);
    m.insert(QStringLiteral("IsPresent"), true);
    return m;
}

} // namespace

#if !defined(UPOWER_BENCH_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define UPOWER_BENCH_NOINLINE __attribute__((noinline))
#else
#define UPOWER_BENCH_NOINLINE
#endif

UPOWER_BENCH_NOINLINE void* operator new(std::size_t size)
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    void* ptr = std::malloc(size == 0 ? 1 : size);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

UPOWER_BENCH_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

UPOWER_BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

UPOWER_BENCH_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

UPOWER_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_trackAllocs) {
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

UPOWER_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

UPOWER_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

UPOWER_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

UPOWER_BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

UPOWER_BENCH_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

UPOWER_BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

UPOWER_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

UPOWER_BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

UPOWER_BENCH_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

UPOWER_BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

UPOWER_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class BenchFakeBattery : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.UPower.Device")
    Q_PROPERTY(double Percentage MEMBER percentage)
    Q_PROPERTY(uint State MEMBER state)
    Q_PROPERTY(uint Type MEMBER type)
    Q_PROPERTY(bool IsPresent MEMBER present)
    Q_PROPERTY(bool PowerSupply MEMBER supply)
    Q_PROPERTY(QString IconName MEMBER iconName)

public:
    double percentage = 82.0;
    uint state = uint(UPowerDevice::Discharging);
    uint type = uint(UPowerDevice::Battery);
    bool present = true;
    bool supply = true;
    QString iconName = QStringLiteral("battery-good-symbolic");
};

class BenchFakeUPower : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.UPower")
    Q_PROPERTY(bool OnBattery MEMBER onBattery)

public:
    bool onBattery = true;
    QList<QDBusObjectPath> devicePaths;
    QString displayPath = QStringLiteral("/");

public Q_SLOTS:
    QDBusObjectPath GetDisplayDevice()
    {
        return QDBusObjectPath(displayPath);
    }

    QList<QDBusObjectPath> EnumerateDevices()
    {
        return devicePaths;
    }
};

class TestUPowerBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void deviceSinglePropUpdateBurst()
    {
        const QDBusConnection disconnected{QString()};
        UPowerHost host(disconnected, QStringLiteral("org.example.UPower"));
        UPowerDeviceModel model;
        model.setHost(&host);

        std::vector<std::unique_ptr<UPowerDevice>> devs;
        for (int i = 0; i < 6; ++i) {
            auto dev =
                std::make_unique<UPowerDevice>(QStringLiteral("/org/freedesktop/UPower/devices/battery_BAT%1").arg(i),
                                               disconnected, QStringLiteral("org.example.UPower"));
            Q_EMIT host.deviceAdded(dev.get());
            devs.push_back(std::move(dev));
        }
        QCOMPARE(model.rowCount(), 6);

        QVariantMap pctA;
        pctA.insert(QStringLiteral("Percentage"), 75.0);
        QVariantMap pctB;
        pctB.insert(QStringLiteral("Percentage"), 74.0);
        const QStringList emptyInvalidated;

        int notifications = 0;
        QObject::connect(&model, &QAbstractItemModel::dataChanged, this, [&notifications]() {
            ++notifications;
        });

        QBENCHMARK {
            for (int i = 0; i < 100; ++i) {
                const QVariantMap& map = (i & 1) ? pctA : pctB;
                for (auto& dev : devs) {
                    QMetaObject::invokeMethod(dev.get(), "_q_onPropertiesChanged", Qt::DirectConnection,
                                              Q_ARG(QString, kDeviceIface), Q_ARG(QVariantMap, map),
                                              Q_ARG(QStringList, emptyInvalidated));
                }
            }
        }
        QVERIFY(notifications > 0);
    }

    void deviceFullPropsUpdateBurst()
    {
        const QDBusConnection disconnected{QString()};
        UPowerDevice dev(QStringLiteral("/org/freedesktop/UPower/devices/battery_BAT0"), disconnected,
                         QStringLiteral("org.example.UPower"));
        const QVariantMap fullA = makeFullDeviceProps(80.0, 40.0, 10.5);
        const QVariantMap fullB = makeFullDeviceProps(79.0, 39.5, 11.2);
        const QStringList emptyInvalidated;

        double acc = 0.0;
        QBENCHMARK {
            for (int i = 0; i < 200; ++i) {
                const QVariantMap& map = (i & 1) ? fullA : fullB;
                QMetaObject::invokeMethod(&dev, "_q_onPropertiesChanged", Qt::DirectConnection,
                                          Q_ARG(QString, kDeviceIface), Q_ARG(QVariantMap, map),
                                          Q_ARG(QStringList, emptyInvalidated));
                acc += dev.percentage() + dev.healthPercentage();
            }
        }
        QVERIFY(acc > 0.0);
    }

    void storeBackedModelScan()
    {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            QSKIP("no session bus available");
        }
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();

        const QString service = QStringLiteral("org.phosphor_works.Test.UPowerBenchScan");
        if (!bus.registerService(service)) {
            QSKIP("could not own test service name");
        }
        auto busCleanup = qScopeGuard([&]() {
            bus.unregisterObject(kHostPath, QDBusConnection::UnregisterTree);
            bus.unregisterService(service);
        });

        BenchFakeUPower daemon;
        std::vector<std::unique_ptr<BenchFakeBattery>> bats;
        for (int i = 0; i < 6; ++i) {
            const QString path = QStringLiteral("/org/freedesktop/UPower/devices/battery_BAT%1").arg(i);
            auto bat = std::make_unique<BenchFakeBattery>();
            QVERIFY(bus.registerObject(path, bat.get(), QDBusConnection::ExportAllProperties));
            daemon.devicePaths.append(QDBusObjectPath(path));
            bats.push_back(std::move(bat));
        }
        daemon.displayPath = daemon.devicePaths.first().path();
        QVERIFY(bus.registerObject(kHostPath, &daemon,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties));

        UPowerHost host(bus, service);
        UPowerDeviceModel model;
        model.setHost(&host);
        QTRY_VERIFY(host.available());
        QTRY_COMPARE(model.rowCount(), 6);
        QTRY_COMPARE(model.data(model.index(0), UPowerDeviceModel::PercentageRole).toDouble(), 82.0);
        QTRY_COMPARE(model.data(model.index(5), UPowerDeviceModel::PercentageRole).toDouble(), 82.0);

        quint64 roleNamesAcc = 0;
        quint64 roleDataAcc = 0;
        QBENCHMARK {
            for (int iter = 0; iter < 200; ++iter) {
                roleNamesAcc += static_cast<quint64>(model.roleNames().size());
                for (int row = 0; row < 6; ++row) {
                    const QModelIndex idx = model.index(row);
                    roleDataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::PercentageRole).toDouble());
                    roleDataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::StateRole).toInt());
                    roleDataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::TypeRole).toInt());
                    roleDataAcc +=
                        static_cast<quint64>(model.data(idx, UPowerDeviceModel::IconNameRole).toString().size());
                    roleDataAcc +=
                        static_cast<quint64>(model.data(idx, UPowerDeviceModel::IsLaptopBatteryRole).toBool());
                }
            }
        }
        QVERIFY(roleNamesAcc > 0);
        QVERIFY(roleDataAcc > 0);
    }

    void storeBackedModelScanAllocs()
    {
#if defined(UPOWER_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            QSKIP("no session bus available");
        }
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();

        const QString service = QStringLiteral("org.phosphor_works.Test.UPowerBenchAllocs");
        if (!bus.registerService(service)) {
            QSKIP("could not own test service name");
        }
        auto busCleanup = qScopeGuard([&]() {
            bus.unregisterObject(kHostPath, QDBusConnection::UnregisterTree);
            bus.unregisterService(service);
        });

        // Verify cross-DSO operator new interposition observes library heap allocations.
        {
            UPowerStore probe;
            AllocScope baseline;
            const UPowerDeviceHandle h =
                probe.addListDevice(QStringLiteral("/org/freedesktop/UPower/devices/battery_BAT0"));
            baseline.finish();
            QVERIFY(h.isValid());
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }

        BenchFakeUPower daemon;
        std::vector<std::unique_ptr<BenchFakeBattery>> bats;
        for (int i = 0; i < 6; ++i) {
            const QString path = QStringLiteral("/org/freedesktop/UPower/devices/battery_BAT%1").arg(i);
            auto bat = std::make_unique<BenchFakeBattery>();
            QVERIFY(bus.registerObject(path, bat.get(), QDBusConnection::ExportAllProperties));
            daemon.devicePaths.append(QDBusObjectPath(path));
            bats.push_back(std::move(bat));
        }
        daemon.displayPath = daemon.devicePaths.first().path();
        QVERIFY(bus.registerObject(kHostPath, &daemon,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties));

        UPowerHost host(bus, service);
        UPowerDeviceModel model;
        model.setHost(&host);
        QTRY_VERIFY(host.available());
        QTRY_COMPARE(model.rowCount(), 6);
        QTRY_COMPARE(model.data(model.index(0), UPowerDeviceModel::PercentageRole).toDouble(), 82.0);
        QTRY_COMPARE(model.data(model.index(5), UPowerDeviceModel::PercentageRole).toDouble(), 82.0);
        (void)model.roleNames();

        quint64 roleNamesAcc = 0;
        quint64 roleDataAcc = 0;
        AllocScope scope;
        for (int iter = 0; iter < 200; ++iter) {
            roleNamesAcc += static_cast<quint64>(model.roleNames().size());
            for (int row = 0; row < 6; ++row) {
                const QModelIndex idx = model.index(row);
                roleDataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::PercentageRole).toDouble());
                roleDataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::StateRole).toInt());
                roleDataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::TypeRole).toInt());
                roleDataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::IconNameRole).toString().size());
                roleDataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::IsLaptopBatteryRole).toBool());
            }
        }
        scope.finish();
        QVERIFY(roleNamesAcc > 0);
        QVERIFY(roleDataAcc > 0);
        qInfo("BENCH storeBackedModelScan: allocs=%llu bytes=%llu", static_cast<unsigned long long>(scope.count),
              static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }

    void storeSinglePropUpdateBurst()
    {
        UPowerStore store;
        std::vector<UPowerDeviceHandle> handles;
        handles.reserve(6);
        for (int i = 0; i < 6; ++i) {
            const UPowerDeviceHandle h =
                store.addListDevice(QStringLiteral("/org/freedesktop/UPower/devices/battery_BAT%1").arg(i));
            QVERIFY(h.isValid());
            handles.push_back(h);
        }

        QVariantMap pctA;
        pctA.insert(QStringLiteral("Percentage"), 75.0);
        QVariantMap pctB;
        pctB.insert(QStringLiteral("Percentage"), 74.0);

        quint64 maskAcc = 0;
        QBENCHMARK {
            for (int i = 0; i < 100; ++i) {
                const QVariantMap& map = (i & 1) ? pctA : pctB;
                for (const UPowerDeviceHandle h : handles) {
                    maskAcc += store.applyDeviceProperties(h, map);
                }
            }
        }
        QVERIFY(maskAcc > 0);
    }
};

QTEST_GUILESS_MAIN(TestUPowerBenchmark)
#include "test_upower_benchmark.moc"
