// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for the QObject-free data-oriented BluetoothStore. Covers adapter
// and device generational handles, dense swap-and-pop, path lookups, cascade
// prefix queries, single-pass property updates, and zero steady-state heap
// allocations.

#include <PhosphorServiceBluetooth/BluetoothStore.h>

#include <QDBusObjectPath>
#include <QTest>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <memory_resource>
#include <new>
#include <vector>

using namespace PhosphorServiceBluetooth;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_BT_STORE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_BT_STORE_ASAN 1
#else
#define PHOSPHOR_BT_STORE_ASAN 0
#endif
#else
#define PHOSPHOR_BT_STORE_ASAN 0
#endif

namespace {

#if !PHOSPHOR_BT_STORE_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_BT_STORE_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_BT_STORE_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_BT_STORE_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
};

} // namespace

#if !PHOSPHOR_BT_STORE_ASAN
#if defined(__GNUC__) && !defined(__clang__)
#define PHOSPHOR_BT_STORE_NOINLINE __attribute__((noinline))
#else
#define PHOSPHOR_BT_STORE_NOINLINE
#endif

PHOSPHOR_BT_STORE_NOINLINE void* operator new(std::size_t size)
{
    if (t_countAllocs)
        ++t_allocCount;
    if (size == 0)
        size = 1;
    void* ptr = std::malloc(size);
    if (!ptr)
        std::abort();
    return ptr;
}

PHOSPHOR_BT_STORE_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (t_countAllocs)
        ++t_allocCount;
    const std::size_t align = static_cast<std::size_t>(alignment);
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr)
        std::abort();
    return ptr;
}

PHOSPHOR_BT_STORE_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

PHOSPHOR_BT_STORE_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

PHOSPHOR_BT_STORE_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

PHOSPHOR_BT_STORE_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class BluetoothStoreTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalHandlesAndSwapAndPop();
    void adapterAndDevicePropertyUpdates();
    void cascadePrefixAndAdapterFilterQueries();
    void steadyStateZeroHeapAllocations();
};

void BluetoothStoreTest::generationalHandlesAndSwapAndPop()
{
    BluetoothStore store;
    const BluetoothAdapterHandle a0 = store.addAdapter(QStringLiteral("/org/bluez/hci0"));
    const BluetoothAdapterHandle a1 = store.addAdapter(QStringLiteral("/org/bluez/hci1"));
    QVERIFY(a0.isValid());
    QVERIFY(a1.isValid());
    QVERIFY(!store.addAdapter(QStringLiteral("/org/bluez/hci0")).isValid());
    QVERIFY(!store.addAdapter(QString()).isValid());

    QVERIFY(store.removeAdapter(a0));
    QVERIFY(!store.isAlive(a0));
    QCOMPARE(store.adapterCold(a0), nullptr);
    QCOMPARE(store.adapterFlags(a0), std::nullopt);
    QCOMPARE(store.adapterCount(), 1u);
    QCOMPARE(store.adapterAtRow(0), a1);

    const BluetoothAdapterHandle a2 = store.addAdapter(QStringLiteral("/org/bluez/hci2"));
    QCOMPARE(a2.index, a0.index);
    QVERIFY(a2.generation != a0.generation);
    QVERIFY(!store.isAlive(a0));
    QVERIFY(store.isAlive(a2));

    const BluetoothDeviceHandle d0 = store.addDevice(QStringLiteral("/org/bluez/hci1/dev_00"));
    const BluetoothDeviceHandle d1 = store.addDevice(QStringLiteral("/org/bluez/hci1/dev_01"));
    QVERIFY(d0.isValid());
    QVERIFY(d1.isValid());
    QVERIFY(!store.addDevice(QStringLiteral("/org/bluez/hci1/dev_00")).isValid());

    QVERIFY(store.removeDevice(d0));
    QVERIFY(!store.isAlive(d0));
    QCOMPARE(store.deviceCold(d0), nullptr);
    QCOMPARE(store.deviceFlags(d0), std::nullopt);
    QCOMPARE(store.deviceRssi(d0), std::nullopt);
    QCOMPARE(store.deviceBatteryPercentage(d0), std::nullopt);
    QCOMPARE(store.deviceCount(), 1u);
    QCOMPARE(store.deviceAtRow(0), d1);

    const BluetoothDeviceHandle d2 = store.addDevice(QStringLiteral("/org/bluez/hci1/dev_02"));
    QCOMPARE(d2.index, d0.index);
    QVERIFY(d2.generation != d0.generation);
    QVERIFY(!store.isAlive(d0));
    QVERIFY(store.isAlive(d2));
}

void BluetoothStoreTest::adapterAndDevicePropertyUpdates()
{
    BluetoothStore store;
    const QVariantMap initAdapter = {
        {QStringLiteral("Address"), QStringLiteral("00:11:22:33:44:55")},
        {QStringLiteral("Name"), QStringLiteral("hci0")},
        {QStringLiteral("Alias"), QStringLiteral("Main Adapter")},
        {QStringLiteral("Powered"), true},
        {QStringLiteral("Discoverable"), false},
        {QStringLiteral("Pairable"), true},
        {QStringLiteral("Discovering"), false},
    };
    const BluetoothAdapterHandle a = store.addAdapter(QStringLiteral("/org/bluez/hci0"), initAdapter);
    QVERIFY(a.isValid());
    const BluetoothAdapterCold* adapterCold = store.adapterCold(a);
    QVERIFY(adapterCold != nullptr);
    QCOMPARE(adapterCold->name, QStringLiteral("hci0"));
    QCOMPARE(store.adapterFlags(a),
             std::optional<uint8_t>{static_cast<uint8_t>(AdapterFlagPowered | AdapterFlagPairable)});
    // Replaying identical properties produces no change flags.
    QCOMPARE(store.applyAdapterProperties(a, initAdapter), AdapterChangeNone);
    QCOMPARE(store.applyAdapterProperties(a, {{QStringLiteral("Discovering"), true}}), AdapterChangeDiscovering);

    const QVariantMap initDevice = {
        {QStringLiteral("Address"), QStringLiteral("AA:BB:CC:DD:EE:FF")},
        {QStringLiteral("Name"), QStringLiteral("Headphones")},
        {QStringLiteral("Alias"), QStringLiteral("Studio Phones")},
        {QStringLiteral("Icon"), QStringLiteral("audio-headphones")},
        {QStringLiteral("Paired"), true},
        {QStringLiteral("Trusted"), true},
        {QStringLiteral("Blocked"), false},
        {QStringLiteral("Connected"), false},
        {QStringLiteral("RSSI"), -55},
        {QStringLiteral("Adapter"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/bluez/hci0")))},
        {QStringLiteral("UUIDs"), QStringList{QStringLiteral("0000110b")}},
    };
    const BluetoothDeviceHandle d = store.addDevice(QStringLiteral("/org/bluez/hci0/dev_AA"), initDevice);
    QVERIFY(d.isValid());
    QCOMPARE(store.deviceRssi(d), std::optional<int>{-55});
    QCOMPARE(store.deviceBatteryPercentage(d), std::optional<int>{-1});
    QCOMPARE(store.applyDeviceProperties(d, initDevice), DeviceChangeNone);

    // Battery updates accept [0..100] values and reset out-of-range or empty maps to -1.
    QVERIFY(store.applyDeviceBattery(d, {{QStringLiteral("Percentage"), uchar(84)}}));
    QCOMPARE(store.deviceBatteryPercentage(d), std::optional<int>{84});
    QVERIFY(!store.applyDeviceBattery(d, {{QStringLiteral("Percentage"), uchar(84)}}));
    QVERIFY(store.applyDeviceBattery(d, {{QStringLiteral("Percentage"), 150}}));
    QCOMPARE(store.deviceBatteryPercentage(d), std::optional<int>{-1});
    QVERIFY(store.applyDeviceBattery(d, {{QStringLiteral("Percentage"), uchar(50)}}));
    QCOMPARE(store.deviceBatteryPercentage(d), std::optional<int>{50});
    QVERIFY(store.applyDeviceBattery(d, {}));
    QCOMPARE(store.deviceBatteryPercentage(d), std::optional<int>{-1});

    // Invalidated RSSI resets to 0 and reports DeviceChangeRssi.
    QCOMPARE(store.clearInvalidatedDeviceProperties(d, {QStringLiteral("RSSI")}), DeviceChangeRssi);
    QCOMPARE(store.deviceRssi(d), std::optional<int>{0});
    QCOMPARE(store.clearInvalidatedDeviceProperties(d, {QStringLiteral("RSSI")}), DeviceChangeNone);
}

void BluetoothStoreTest::cascadePrefixAndAdapterFilterQueries()
{
    BluetoothStore store;
    const auto d0 = store.addDevice(
        QStringLiteral("/org/bluez/hci0/dev_1"),
        {{QStringLiteral("Adapter"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/bluez/hci0")))}});
    const auto d1 = store.addDevice(
        QStringLiteral("/org/bluez/hci0/dev_2"),
        {{QStringLiteral("Adapter"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/bluez/hci0")))}});
    // Sibling path `/org/bluez/hci01/dev_3` must not match prefix `/org/bluez/hci0`.
    const auto d2 = store.addDevice(
        QStringLiteral("/org/bluez/hci01/dev_3"),
        {{QStringLiteral("Adapter"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/bluez/hci01")))}});

    alignas(BluetoothDeviceHandle) std::array<std::byte, 8 * sizeof(BluetoothDeviceHandle)> buf{};
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<BluetoothDeviceHandle> matches(&arena);

    store.collectDevicesUnderAdapterPath(QStringLiteral("/org/bluez/hci0"), matches);
    QCOMPARE(matches.size(), std::size_t{2});
    QCOMPARE(matches[0], d0);
    QCOMPARE(matches[1], d1);

    store.collectDevicesForAdapter(QStringLiteral("/org/bluez/hci01"), matches);
    QCOMPARE(matches.size(), std::size_t{1});
    QCOMPARE(matches[0], d2);

    store.collectDevicesForAdapter(QString(), matches);
    QCOMPARE(matches.size(), std::size_t{3});
}

void BluetoothStoreTest::steadyStateZeroHeapAllocations()
{
    constexpr uint32_t kDevices = 64;
    BluetoothStore store;

    // Positive baseline verifying operator new interposition observes allocations
    // inside libPhosphorServiceBluetooth.so.
    {
        AllocCounter reserveAllocs;
        store.reserveAdapters(4);
        store.reserveDevices(kDevices);
#if !PHOSPHOR_BT_STORE_ASAN
        QVERIFY(reserveAllocs.count() > std::size_t{0});
#endif
    }

    const QString adapter0 = QStringLiteral("/org/bluez/hci0");
    const QString adapter1 = QStringLiteral("/org/bluez/hci1");
    std::vector<QString> paths;
    std::vector<QVariantMap> initMaps;
    paths.reserve(kDevices);
    initMaps.reserve(kDevices);
    for (uint32_t i = 0; i < kDevices; ++i) {
        const QString& ap = (i % 2 == 0) ? adapter0 : adapter1;
        paths.push_back(QStringLiteral("%1/dev_%2").arg(ap).arg(i));
        initMaps.push_back(
            {{QStringLiteral("Adapter"), QVariant::fromValue(QDBusObjectPath(ap))}, {QStringLiteral("RSSI"), -60}});
    }
    const QVariantMap rssiA = {{QStringLiteral("RSSI"), -42}};
    const QVariantMap rssiB = {{QStringLiteral("RSSI"), -77}};
    const QVariantMap batA = {{QStringLiteral("Percentage"), uchar(75)}};
    const QStringList rssiInv = {QStringLiteral("RSSI")};

    std::vector<BluetoothDeviceHandle> handles;
    handles.reserve(kDevices);
    for (uint32_t i = 0; i < kDevices; ++i)
        handles.push_back(store.addDevice(paths[i], initMaps[i]));

    alignas(BluetoothDeviceHandle) std::array<std::byte, 128 * sizeof(BluetoothDeviceHandle)> buf{};
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<BluetoothDeviceHandle> scratch(&arena);
    scratch.reserve(kDevices);

    // Steady-state cycle: lookups, RSSI updates, battery updates, filter queries, remove + re-add.
    AllocCounter allocs;
    for (uint32_t i = 0; i < kDevices; ++i) {
        QCOMPARE(store.findDeviceByPath(paths[i]), handles[i]);
        QCOMPARE(store.applyDeviceProperties(handles[i], rssiA), DeviceChangeRssi);
        QCOMPARE(store.applyDeviceProperties(handles[i], rssiB), DeviceChangeRssi);
        QVERIFY(store.applyDeviceBattery(handles[i], batA));
        QCOMPARE(store.clearInvalidatedDeviceProperties(handles[i], rssiInv), DeviceChangeRssi);
    }
    store.collectDevicesForAdapter(adapter0, scratch);
    QCOMPARE(scratch.size(), std::size_t{kDevices / 2});
    store.collectDevicesUnderAdapterPath(adapter1, scratch);
    QCOMPARE(scratch.size(), std::size_t{kDevices / 2});

    for (uint32_t i = 0; i < kDevices; ++i)
        QVERIFY(store.removeDevice(handles[i]));
    for (uint32_t i = 0; i < kDevices; ++i)
        QVERIFY(store.addDevice(paths[i]).isValid());
    store.clear();
    QCOMPARE(store.deviceCount(), 0u);

#if !PHOSPHOR_BT_STORE_ASAN
    QCOMPARE(allocs.count(), std::size_t{0});
#endif
}

QTEST_GUILESS_MAIN(BluetoothStoreTest)
#include "test_bluetoothstore.moc"
