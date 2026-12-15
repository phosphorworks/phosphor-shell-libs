// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceUPower/UPowerDevice.h>
#include <PhosphorServiceUPower/UPowerDeviceModel.h>
#include <PhosphorServiceUPower/UPowerHost.h>
#include <PhosphorServiceUPower/UPowerStore.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <utility>
#include <vector>

using namespace PhosphorServiceUPower;

#if defined(__SANITIZE_ADDRESS__)
#define UPOWER_STORE_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define UPOWER_STORE_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(UPOWER_STORE_UNDER_ASAN)
thread_local bool g_trackAllocs = false;
thread_local uint64_t g_allocCount = 0;

struct AllocCounterScope
{
    uint64_t count = 0;

    AllocCounterScope()
    {
        g_allocCount = 0;
        g_trackAllocs = true;
    }

    ~AllocCounterScope()
    {
        g_trackAllocs = false;
        count = g_allocCount;
    }

    void finish()
    {
        g_trackAllocs = false;
        count = g_allocCount;
    }
};
#endif

const QString kHostPath = QStringLiteral("/org/freedesktop/UPower");
const QString kBat0 = QStringLiteral("/org/freedesktop/UPower/devices/battery_BAT0");
const QString kBat1 = QStringLiteral("/org/freedesktop/UPower/devices/battery_BAT1");
const QString kDisplay = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");

} // namespace

#if !defined(UPOWER_STORE_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define UPOWER_STORE_NOINLINE __attribute__((noinline))
#else
#define UPOWER_STORE_NOINLINE
#endif

UPOWER_STORE_NOINLINE void* operator new(std::size_t size)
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

UPOWER_STORE_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

UPOWER_STORE_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    return std::malloc(size == 0 ? 1 : size);
}

UPOWER_STORE_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

UPOWER_STORE_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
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

UPOWER_STORE_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

UPOWER_STORE_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

UPOWER_STORE_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

UPOWER_STORE_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

UPOWER_STORE_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

UPOWER_STORE_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

UPOWER_STORE_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

UPOWER_STORE_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

UPOWER_STORE_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

UPOWER_STORE_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

UPOWER_STORE_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class LiveFakeBattery : public QObject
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
    double percentage = 70.0;
    uint state = uint(UPowerDevice::Discharging);
    uint type = uint(UPowerDevice::Battery);
    bool present = true;
    bool supply = true;
    QString iconName = QStringLiteral("battery-good-symbolic");
};

class LiveFakeUPower : public QObject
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

class TestUPowerStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalHandlesAndDisplayDeviceSharing()
    {
        UPowerStore store;
        QVERIFY(store.isEmpty());
        QCOMPARE(store.slotCount(), 0u);
        QCOMPARE(store.listCount(), 0u);

        // Path validation rejects sentinel and prefix-only paths.
        QVERIFY(!UPowerStore::isValidDevicePath(u"/"));
        QVERIFY(!UPowerStore::isValidDevicePath(u"/org/freedesktop/UPower/devices/"));
        QVERIFY(!UPowerStore::isValidDevicePath(u"/other/devices/bat0"));
        QVERIFY(UPowerStore::isValidDevicePath(kBat0));

        // Add list device, then share same slot with displayDevice.
        bool created = false;
        const UPowerDeviceHandle h0 = store.addListDevice(kBat0, &created);
        QVERIFY(h0.isValid());
        QVERIFY(created);
        QCOMPARE(store.slotCount(), 1u);
        QCOMPARE(store.listCount(), 1u);

        // Duplicate list add rejected.
        QVERIFY(!store.addListDevice(kBat0, &created).isValid());
        QVERIFY(!created);

        UPowerDeviceHandle oldH{};
        bool oldDestroyed = false;
        bool newCreated = false;
        QVERIFY(store.setDisplayDevice(kBat0, &oldH, &oldDestroyed, &newCreated));
        QVERIFY(!oldH.isValid());
        QVERIFY(!oldDestroyed);
        QVERIFY(!newCreated);
        QCOMPARE(store.displayDeviceHandle(), h0);
        QCOMPARE(store.slotCount(), 1u);

        // Removing from list while still displayDevice keeps the slot alive.
        UPowerDeviceHandle removedH{};
        bool destroyedSlot = false;
        QVERIFY(store.removeListDevice(kBat0, &removedH, &destroyedSlot));
        QCOMPARE(removedH, h0);
        QVERIFY(!destroyedSlot);
        QVERIFY(store.isValid(h0));
        QCOMPARE(store.listCount(), 0u);
        QCOMPARE(store.displayDeviceHandle(), h0);

        // Swapping displayDevice to a separate DisplayDevice path frees old slot and prevents ABA.
        QVERIFY(store.setDisplayDevice(kDisplay, &oldH, &oldDestroyed, &newCreated));
        QCOMPARE(oldH, h0);
        QVERIFY(oldDestroyed);
        QVERIFY(newCreated);
        QVERIFY(!store.isValid(h0));
        const UPowerDeviceHandle hDisp = store.displayDeviceHandle();
        QVERIFY(hDisp.isValid());
        QCOMPARE(hDisp.index, h0.index);
        QVERIFY(hDisp.generation != h0.generation);

        // Invalid non-empty displayDevice path against empty clears cleanly or no-ops when already empty.
        QVERIFY(store.setDisplayDevice(QStringLiteral("/"), &oldH, &oldDestroyed, &newCreated));
        QCOMPARE(oldH, hDisp);
        QVERIFY(oldDestroyed);
        QVERIFY(!store.displayDeviceHandle().isValid());
        QVERIFY(!store.setDisplayDevice(QStringLiteral("/"), &oldH, &oldDestroyed, &newCreated));

        // OnBattery toggles only on real change.
        QVERIFY(store.setOnBattery(true));
        QVERIFY(!store.setOnBattery(true));
        QVERIFY(store.onBattery());
        store.clear();
        QVERIFY(!store.onBattery());
        QVERIFY(store.isEmpty());
    }

    void singlePassPropertyApplicationAndDerivedMasks()
    {
        UPowerStore store;
        const UPowerDeviceHandle h = store.addListDevice(kBat0);
        QVERIFY(h.isValid());

        QVariantMap full;
        full.insert(QStringLiteral("Percentage"), 80.0);
        full.insert(QStringLiteral("State"), uint(UPowerDevice::Discharging));
        full.insert(QStringLiteral("Type"), uint(UPowerDevice::Battery));
        full.insert(QStringLiteral("TimeToEmpty"), qlonglong(14400));
        full.insert(QStringLiteral("TimeToFull"), qlonglong(0));
        full.insert(QStringLiteral("Energy"), 40.0);
        full.insert(QStringLiteral("EnergyFull"), 50.0);
        full.insert(QStringLiteral("EnergyFullDesign"), 55.0);
        full.insert(QStringLiteral("EnergyRate"), 10.0);
        full.insert(QStringLiteral("NativePath"), QStringLiteral("BAT0"));
        full.insert(QStringLiteral("Model"), QStringLiteral("CellPack"));
        full.insert(QStringLiteral("IconName"), QStringLiteral("battery-good-symbolic"));
        full.insert(QStringLiteral("PowerSupply"), true);
        full.insert(QStringLiteral("IsPresent"), true);

        const UPowerDeviceChangeMask m1 = store.applyDeviceProperties(h, full);
        QVERIFY((m1 & UPowerDeviceChangePercentage) != 0u);
        QVERIFY((m1 & UPowerDeviceChangeState) != 0u);
        QVERIFY((m1 & UPowerDeviceChangeType) != 0u);
        QVERIFY((m1 & UPowerDeviceChangeIsLaptopBattery) != 0u);
        QVERIFY((m1 & UPowerDeviceChangeHealthPercentage) != 0u);
        QVERIFY(store.hot(h)->isLaptopBattery());
        QVERIFY(store.hot(h)->healthPercentage() > 90.0);

        // Applying the identical map produces zero changes.
        QCOMPARE(store.applyDeviceProperties(h, full), UPowerDeviceChangeMask(UPowerDeviceChangeNone));

        // Non-numeric payloads do not overwrite live telemetry.
        QVariantMap malformed;
        malformed.insert(QStringLiteral("Percentage"), QStringLiteral("not-a-number"));
        malformed.insert(QStringLiteral("TimeToEmpty"), QStringLiteral("bad"));
        malformed.insert(QStringLiteral("State"), QStringLiteral("bad"));
        malformed.insert(QStringLiteral("Type"), QStringLiteral("bad"));
        QCOMPARE(store.applyDeviceProperties(h, malformed), UPowerDeviceChangeMask(UPowerDeviceChangeNone));
        QCOMPARE(store.hot(h)->percentage, 80.0);
        QCOMPARE(store.hot(h)->timeToEmpty, int64_t(14400));

        // Subnormal EnergyFullDesign overflow clamps healthPercentage to 0 without spurious change bits.
        QVariantMap overflowHealth;
        overflowHealth.insert(QStringLiteral("EnergyFull"), 50.0);
        overflowHealth.insert(QStringLiteral("EnergyFullDesign"), 1e-320);
        const UPowerDeviceChangeMask mOverflow = store.applyDeviceProperties(h, overflowHealth);
        QVERIFY((mOverflow & UPowerDeviceChangeHealthPercentage) != 0u);
        QCOMPARE(store.hot(h)->healthPercentage(), 0.0);

        QVariantMap nextPct;
        nextPct.insert(QStringLiteral("Percentage"), 79.0);
        const UPowerDeviceChangeMask mNext = store.applyDeviceProperties(h, nextPct);
        QCOMPARE(mNext, UPowerDeviceChangeMask(UPowerDeviceChangePercentage));

        // Out-of-range State and Type values clamp to Unknown. The store ignores NaN doubles.
        QVariantMap edge;
        edge.insert(QStringLiteral("State"), uint(999));
        edge.insert(QStringLiteral("Type"), uint(999));
        edge.insert(QStringLiteral("Percentage"), std::numeric_limits<double>::quiet_NaN());
        const UPowerDeviceChangeMask m2 = store.applyDeviceProperties(h, edge);
        QVERIFY((m2 & UPowerDeviceChangeState) != 0u);
        QVERIFY((m2 & UPowerDeviceChangeType) != 0u);
        QVERIFY((m2 & UPowerDeviceChangeIsLaptopBattery) != 0u);
        QCOMPARE((m2 & UPowerDeviceChangePercentage), 0u);
        QCOMPARE(store.hot(h)->state, UPowerDeviceState::Unknown);
        QCOMPARE(store.hot(h)->type, UPowerDeviceType::Unknown);
        QCOMPARE(store.hot(h)->percentage, 79.0);
        QVERIFY(!store.hot(h)->isLaptopBattery());
    }

    void zeroAllocSteadyStateStoreUpdatesAndModelScan()
    {
#if defined(UPOWER_STORE_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        // Cross-DSO positive baseline: inserting a device allocates inside libPhosphorServiceUPower.
        {
            UPowerStore probe;
            AllocCounterScope baseline;
            const UPowerDeviceHandle h = probe.addListDevice(kBat0);
            baseline.finish();
            QVERIFY(h.isValid());
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }

        UPowerStore store;
        const UPowerDeviceHandle h = store.addListDevice(kBat0);
        QVERIFY(h.isValid());
        QVariantMap pctA;
        pctA.insert(QStringLiteral("Percentage"), 75.0);
        QVariantMap pctB;
        pctB.insert(QStringLiteral("Percentage"), 74.0);
        (void)store.applyDeviceProperties(h, pctA);

        AllocCounterScope steadyStore;
        for (int i = 0; i < 100; ++i) {
            const UPowerDeviceChangeMask mask = store.applyDeviceProperties(h, (i & 1) ? pctA : pctB);
            if ((mask & UPowerDeviceChangePercentage) == 0u) {
                steadyStore.finish();
                QFAIL("Expected percentage change bit");
            }
        }
        steadyStore.finish();
        QCOMPARE(steadyStore.count, uint64_t(0));

        // Store-backed UPowerDeviceModel scan (roleNames + all 5 non-QObject roles) must allocate zero heap memory.
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            return;
        }
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();
        const QString service = QStringLiteral("org.phosphor_works.Test.UPowerZeroAlloc");
        if (!bus.registerService(service)) {
            return;
        }
        auto busCleanup = qScopeGuard([&]() {
            bus.unregisterObject(kHostPath, QDBusConnection::UnregisterTree);
            bus.unregisterService(service);
        });

        LiveFakeUPower daemon;
        LiveFakeBattery bat0;
        bat0.percentage = 82.0;
        daemon.devicePaths = {QDBusObjectPath(kBat0)};
        daemon.displayPath = kBat0;
        QVERIFY(bus.registerObject(kHostPath, &daemon,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties));
        QVERIFY(bus.registerObject(kBat0, &bat0, QDBusConnection::ExportAllProperties));

        UPowerHost host(bus, service);
        UPowerDeviceModel model;
        model.setHost(&host);
        QTRY_VERIFY(host.available());
        QTRY_COMPARE(model.rowCount(), 1);
        QTRY_COMPARE(model.data(model.index(0), UPowerDeviceModel::PercentageRole).toDouble(), 82.0);
        (void)model.roleNames();

        quint64 dataAcc = 0;
        AllocCounterScope steadyModel;
        for (int i = 0; i < 100; ++i) {
            (void)model.roleNames();
            const QModelIndex idx = model.index(0);
            dataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::PercentageRole).toDouble());
            dataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::StateRole).toInt());
            dataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::TypeRole).toInt());
            dataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::IconNameRole).toString().size());
            dataAcc += static_cast<quint64>(model.data(idx, UPowerDeviceModel::IsLaptopBatteryRole).toBool());
        }
        steadyModel.finish();
        QVERIFY(dataAcc > 0);
        QCOMPARE(steadyModel.count, uint64_t(0));
#endif
    }

    void serviceScopedPropertiesChangedAndRemovalSnapshots()
    {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            QSKIP("no session bus available");
        }
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();

        const QString service = QStringLiteral("org.phosphor_works.Test.UPowerStoreLive");
        if (!bus.registerService(service)) {
            QSKIP("could not own test service name");
        }
        auto busCleanup = qScopeGuard([&]() {
            bus.unregisterObject(kHostPath, QDBusConnection::UnregisterTree);
            bus.unregisterService(service);
        });

        LiveFakeUPower daemon;
        LiveFakeBattery bat0;
        LiveFakeBattery disp;
        bat0.percentage = 70.0;
        disp.percentage = 70.0;
        daemon.devicePaths = {QDBusObjectPath(kBat0)};
        daemon.displayPath = kDisplay;
        QVERIFY(bus.registerObject(kHostPath, &daemon,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties));
        QVERIFY(bus.registerObject(kBat0, &bat0, QDBusConnection::ExportAllProperties));
        QVERIFY(bus.registerObject(kDisplay, &disp, QDBusConnection::ExportAllProperties));

        {
            UPowerHost host(bus, service);
            UPowerDeviceModel model;
            model.setHost(&host);
            QTRY_VERIFY(host.available());
            QTRY_COMPARE(model.rowCount(), 1);
            QTRY_COMPARE(model.data(model.index(0), UPowerDeviceModel::PercentageRole).toDouble(), 70.0);
            QCOMPARE(model.data(model.index(0), UPowerDeviceModel::IsLaptopBatteryRole).toBool(), true);

            // Emit PropertiesChanged on the device path and verify the host's single
            // service-scoped subscription updates both store/model and lazy facade.
            QSignalSpy dataSpy(&model, &QAbstractItemModel::dataChanged);
            QDBusMessage sig = QDBusMessage::createSignal(kBat0, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                          QStringLiteral("PropertiesChanged"));
            QVariantMap changed;
            changed.insert(QStringLiteral("Percentage"), 64.0);
            sig << QStringLiteral("org.freedesktop.UPower.Device") << changed << QStringList{};
            QVERIFY(bus.send(sig));

            QTRY_COMPARE(dataSpy.count(), 1);
            QCOMPARE(model.data(model.index(0), UPowerDeviceModel::PercentageRole).toDouble(), 64.0);

            // Model.data() must stay valid during rowsAboutToBeRemoved, and an external
            // deviceRemoved-only listener must receive the facade with its preserved snapshot.
            QVariant preRemovePct;
            QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved, this,
                             [&](const QModelIndex&, int first, int) {
                                 preRemovePct = model.data(model.index(first), UPowerDeviceModel::PercentageRole);
                             });
            QString removedPath;
            double removedPct = -1.0;
            QObject::connect(&host, &UPowerHost::deviceRemoved, this, [&](UPowerDevice* dev) {
                if (dev) {
                    removedPath = dev->dbusPath();
                    removedPct = dev->percentage();
                }
            });

            QDBusMessage remSig = QDBusMessage::createSignal(kHostPath, QStringLiteral("org.freedesktop.UPower"),
                                                             QStringLiteral("DeviceRemoved"));
            remSig << QVariant::fromValue(QDBusObjectPath(kBat0));
            QVERIFY(bus.send(remSig));

            QTRY_COMPARE(model.rowCount(), 0);
            QCOMPARE(preRemovePct.toDouble(), 64.0);
            QCOMPARE(removedPath, kBat0);
            QCOMPARE(removedPct, 64.0);
        }

        // Verify pre-reset data availability during modelAboutToBeReset on host teardown and setHost(nullptr).
        {
            auto host = std::make_unique<UPowerHost>(bus, service);
            UPowerDeviceModel model;
            model.setHost(host.get());
            QTRY_VERIFY(host->available());
            QTRY_COMPARE(model.rowCount(), 1);
            QTRY_COMPARE(model.data(model.index(0), UPowerDeviceModel::PercentageRole).toDouble(), 70.0);

            QVariant preResetPct;
            QObject::connect(&model, &QAbstractItemModel::modelAboutToBeReset, this, [&]() {
                if (model.rowCount() > 0) {
                    preResetPct = model.data(model.index(0), UPowerDeviceModel::PercentageRole);
                }
            });
            host.reset();
            QCOMPARE(model.host(), nullptr);
            QCOMPARE(model.rowCount(), 0);
            QCOMPARE(preResetPct.toDouble(), 70.0);
        }

        // Verify safe host destruction inside rowsAboutToBeRemoved (defers reset cleanly without UAF).
        {
            auto host = std::make_unique<UPowerHost>(bus, service);
            UPowerDeviceModel model;
            model.setHost(host.get());
            QTRY_VERIFY(host->available());
            QTRY_COMPARE(model.rowCount(), 1);
            QTRY_COMPARE(model.data(model.index(0), UPowerDeviceModel::PercentageRole).toDouble(), 70.0);

            QSignalSpy hostSpy(&model, &UPowerDeviceModel::hostChanged);
            QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved, this, [&]() {
                host.reset();
            });

            QDBusMessage remSig = QDBusMessage::createSignal(kHostPath, QStringLiteral("org.freedesktop.UPower"),
                                                             QStringLiteral("DeviceRemoved"));
            remSig << QVariant::fromValue(QDBusObjectPath(kBat0));
            QVERIFY(bus.send(remSig));

            QTRY_VERIFY(!host);
            QCOMPARE(model.host(), nullptr);
            QCOMPARE(model.rowCount(), 0);
            QCOMPARE(hostSpy.count(), 1);
        }
    }

    void multiModelTeardownAndReentrantSetHostAreSafe()
    {
        const QDBusConnection disconnected{QString()};

        // Model1's hostChanged deletes sibling Model2 during host teardown.
        {
            auto host = std::make_unique<UPowerHost>(disconnected, QStringLiteral("org.example.UPower"));
            UPowerDeviceModel model1;
            auto model2 = std::make_unique<UPowerDeviceModel>();
            model1.setHost(host.get());
            model2->setHost(host.get());

            QObject::connect(&model1, &UPowerDeviceModel::hostChanged, this, [&]() {
                model2.reset();
            });
            host.reset();
            QVERIFY(!model2);
            QCOMPARE(model1.host(), nullptr);
            QCOMPARE(model1.rowCount(), 0);
        }

        // Deleting a synthetic device clears QPointer before rowsAboutToBeRemoved.
        {
            UPowerHost host(disconnected, QStringLiteral("org.example.UPower"));
            UPowerDeviceModel model;
            model.setHost(&host);

            auto dev = std::make_unique<UPowerDevice>(kBat1, disconnected, QStringLiteral("org.example.UPower"));
            Q_EMIT host.deviceAdded(dev.get());
            QCOMPARE(model.rowCount(), 1);

            QVariant observedIcon(QStringLiteral("sentinel"));
            QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved, this,
                             [&](const QModelIndex&, int first, int) {
                                 observedIcon = model.data(model.index(first), UPowerDeviceModel::IconNameRole);
                             });
            QSignalSpy countSpy(&model, &UPowerDeviceModel::countChanged);
            dev.reset();
            QVERIFY(!observedIcon.isValid());
            QCOMPARE(model.rowCount(), 0);
            QCOMPARE(countSpy.count(), 1);
        }

        // Reentrant setHost() reverting host1 -> host2 -> host1 in modelAboutToBeReset emits no hostChanged().
        {
            UPowerHost host1(disconnected, QStringLiteral("org.example.UPower1"));
            UPowerHost host2(disconnected, QStringLiteral("org.example.UPower2"));
            UPowerDeviceModel model;
            model.setHost(&host1);

            QSignalSpy hostSpy(&model, &UPowerDeviceModel::hostChanged);
            bool reverted = false;
            QObject::connect(&model, &QAbstractItemModel::modelAboutToBeReset, this, [&]() {
                if (!reverted) {
                    reverted = true;
                    model.setHost(&host1);
                }
            });
            model.setHost(&host2);
            QVERIFY(reverted);
            QCOMPARE(model.host(), &host1);
            QCOMPARE(hostSpy.count(), 0);
        }

        // Reentrant setHost() inside rowsAboutToBeInserted defers cleanly until endInsertRows().
        {
            UPowerHost host1(disconnected, QStringLiteral("org.example.UPower1"));
            UPowerHost host2(disconnected, QStringLiteral("org.example.UPower2"));
            UPowerDeviceModel model;
            model.setHost(&host1);

            bool deferred = false;
            QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeInserted, this, [&]() {
                if (!deferred) {
                    deferred = true;
                    model.setHost(&host2);
                }
            });
            auto dev = std::make_unique<UPowerDevice>(kBat0, disconnected, QStringLiteral("org.example.UPower1"));
            Q_EMIT host1.deviceAdded(dev.get());
            QVERIFY(deferred);
            QCOMPARE(model.host(), &host2);
            QCOMPARE(model.rowCount(), 0);
        }

        // Reentrant setHost() inside modelReset switching between two 1-row hosts emits countChanged once (0 -> 1 ->
        // 1).
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            return;
        }
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();
        const QString svcA = QStringLiteral("org.phosphor_works.Test.UPowerReentA");
        const QString svcB = QStringLiteral("org.phosphor_works.Test.UPowerReentB");
        if (!bus.registerService(svcA) || !bus.registerService(svcB)) {
            bus.unregisterService(svcA);
            bus.unregisterService(svcB);
            return;
        }
        auto busCleanup = qScopeGuard([&]() {
            bus.unregisterObject(kHostPath, QDBusConnection::UnregisterTree);
            bus.unregisterService(svcA);
            bus.unregisterService(svcB);
        });

        LiveFakeUPower daemon;
        LiveFakeBattery bat0;
        daemon.devicePaths = {QDBusObjectPath(kBat0)};
        daemon.displayPath = kBat0;
        QVERIFY(bus.registerObject(kHostPath, &daemon,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties));
        QVERIFY(bus.registerObject(kBat0, &bat0, QDBusConnection::ExportAllProperties));

        UPowerHost hostA(bus, svcA);
        UPowerHost hostB(bus, svcB);
        QTRY_VERIFY(hostA.available() && hostA.deviceCount() == 1);
        QTRY_VERIFY(hostB.available() && hostB.deviceCount() == 1);

        UPowerDeviceModel model;
        QSignalSpy hostSpy(&model, &UPowerDeviceModel::hostChanged);
        QSignalSpy countSpy(&model, &UPowerDeviceModel::countChanged);

        bool switched = false;
        QObject::connect(&model, &QAbstractItemModel::modelReset, this, [&]() {
            if (!switched && model.host() == &hostA) {
                switched = true;
                model.setHost(&hostB);
            }
        });
        model.setHost(&hostA);
        QVERIFY(switched);
        QCOMPARE(model.host(), &hostB);
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(hostSpy.count(), 1);
        QCOMPARE(countSpy.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TestUPowerStore)
#include "test_upowerstore.moc"
