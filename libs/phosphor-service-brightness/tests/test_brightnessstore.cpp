// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceBrightness/BrightnessDevice.h>
#include <PhosphorServiceBrightness/BrightnessDeviceModel.h>
#include <PhosphorServiceBrightness/BrightnessHost.h>
#include <PhosphorServiceBrightness/BrightnessStore.h>

#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <utility>
#include <vector>

using namespace PhosphorServiceBrightness;

#if defined(__SANITIZE_ADDRESS__)
#define BRIGHT_STORE_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define BRIGHT_STORE_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(BRIGHT_STORE_UNDER_ASAN)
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

void writeTextFile(const QString& path, const QByteArray& content)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly | QIODevice::Truncate), qPrintable(path));
    file.write(content);
}

} // namespace

#if !defined(BRIGHT_STORE_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define BRIGHT_STORE_NOINLINE __attribute__((noinline))
#else
#define BRIGHT_STORE_NOINLINE
#endif

BRIGHT_STORE_NOINLINE void* operator new(std::size_t size)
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

BRIGHT_STORE_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

BRIGHT_STORE_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    return std::malloc(size == 0 ? 1 : size);
}

BRIGHT_STORE_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

BRIGHT_STORE_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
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

BRIGHT_STORE_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

BRIGHT_STORE_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

BRIGHT_STORE_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

BRIGHT_STORE_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

BRIGHT_STORE_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

BRIGHT_STORE_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

BRIGHT_STORE_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

BRIGHT_STORE_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

BRIGHT_STORE_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

BRIGHT_STORE_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

BRIGHT_STORE_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestBrightnessStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalHandlesAndOrderPreservation()
    {
        BrightnessStore store;
        QVERIFY(store.isEmpty());
        QCOMPARE(store.count(), 0u);
        QVERIFY(!store.hasSysfsDevices());

        const BrightnessDeviceHandle h1 = store.addSysfsDevice(BrightnessKind::Display, QStringLiteral("panel0"),
                                                               QStringLiteral("/sys/class/backlight/panel0"), 120, 240);
        const BrightnessDeviceHandle h2 =
            store.addExternalDevice(QStringLiteral("i2c-7"), QStringLiteral("Monitor"), 150, 100);
        const BrightnessDeviceHandle h3 =
            store.addSysfsDevice(BrightnessKind::Keyboard, QStringLiteral("kbd::kbd_backlight"),
                                 QStringLiteral("/sys/class/leds/kbd::kbd_backlight"), 1, 3);
        QVERIFY(h1.isValid());
        QVERIFY(h2.isValid());
        QVERIFY(h3.isValid());
        QCOMPARE(store.count(), 3u);
        QVERIFY(store.hasSysfsDevices());

        // Duplicate id, empty id, empty sysfsDir, and mismatched kind rejected.
        QVERIFY(!store.addSysfsDevice(BrightnessKind::Display, QStringLiteral("panel0"), QStringLiteral("/x"), 0, 10)
                     .isValid());
        QVERIFY(!store.addSysfsDevice(BrightnessKind::Display, QStringLiteral("nodir"), QString(), 0, 10).isValid());
        QVERIFY(!store.addExternalDevice(QStringLiteral("i2c-7"), QStringLiteral("Dup"), 50, 100).isValid());
        QVERIFY(!store.addExternalDevice(QString(), QStringLiteral("Empty"), 50, 100).isValid());
        QVERIFY(
            !store.addSysfsDevice(BrightnessKind::ExternalDisplay, QStringLiteral("bad"), QStringLiteral("/x"), 0, 10)
                 .isValid());

        // Kind validation prevents external updates on sysfs slots and sysfs writes on external slots.
        QVERIFY(!store.applyExternalBrightness(h1, 50));
        QCOMPARE(store.hot(h1)->brightness, 120);
        QVERIFY(!store.setSysfsBrightness(h2, 20));
        QCOMPARE(store.hot(h2)->brightness, 100);

        // Initial external value is clamped to maxBrightness.
        QCOMPARE(store.hot(h2)->brightness, 100);
        QCOMPARE(store.hot(h1)->percentage(), 0.5);

        // Remove middle device and verify order preserved + ABA protection on slot reuse.
        QVERIFY(store.removeDevice(h2));
        QVERIFY(!store.isValid(h2));
        QVERIFY(!store.removeDevice(h2));
        QCOMPARE(store.hot(h2), nullptr);
        QCOMPARE(store.cold(h2), nullptr);
        QCOMPARE(store.count(), 2u);
        QCOMPARE(store.handleAt(0), h1);
        QCOMPARE(store.handleAt(1), h3);
        QCOMPARE(store.denseIndex(h3), 1u);

        const BrightnessDeviceHandle h4 =
            store.addExternalDevice(QStringLiteral("i2c-8"), QStringLiteral("Next"), 40, 100);
        QVERIFY(h4.isValid());
        QCOMPARE(h4.index, h2.index);
        QVERIFY(h4.generation != h2.generation);
        QVERIFY(!store.isValid(h2));
        QVERIFY(store.isValid(h4));
        QCOMPARE(store.findById(QStringLiteral("i2c-8")), h4);
        QVERIFY(!store.findById(QStringLiteral("i2c-7")).isValid());

        store.clear();
        QVERIFY(store.isEmpty());
        QVERIFY(!store.hasSysfsDevices());
        QVERIFY(!store.isValid(h1));
        QVERIFY(!store.isValid(h3));
        QVERIFY(!store.isValid(h4));
    }

    void kbdBacklightFilterAndSysfsIntParser()
    {
        QVERIFY(BrightnessStore::isKbdBacklightName("tpacpi::kbd_backlight"));
        QVERIFY(BrightnessStore::isKbdBacklightName("dell::kbd_backlight"));
        QVERIFY(BrightnessStore::isKbdBacklightName(":kbd_backlight"));
        QVERIFY(!BrightnessStore::isKbdBacklightName("kbd_backlight"));
        QVERIFY(!BrightnessStore::isKbdBacklightName("dell::kbd_backlight_rgb"));
        QVERIFY(!BrightnessStore::isKbdBacklightName("input3::capslock"));
        QVERIFY(!BrightnessStore::isKbdBacklightName(""));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        auto parseFile = [&dir](const QString& name, const QByteArray& contents, int32_t& out) {
            const QString path = dir.path() + QLatin1Char('/') + name;
            writeTextFile(path, contents);
            const QByteArray utf8 = path.toUtf8();
            return BrightnessStore::readSysfsIntFile(utf8.constData(), out);
        };

        int32_t val = -1;
        QVERIFY(parseFile(QStringLiteral("plain"), QByteArrayLiteral("255\n"), val));
        QCOMPARE(val, 255);
        QVERIFY(parseFile(QStringLiteral("spaces"), QByteArrayLiteral("  \t 42 \r\n"), val));
        QCOMPARE(val, 42);
        QVERIFY(parseFile(QStringLiteral("zero"), QByteArrayLiteral("0"), val));
        QCOMPARE(val, 0);
        QVERIFY(parseFile(QStringLiteral("neg"), QByteArrayLiteral("-5\n"), val));
        QCOMPARE(val, -5);
        QVERIFY(!parseFile(QStringLiteral("alpha"), QByteArrayLiteral("not-a-number\n"), val));
        QVERIFY(!parseFile(QStringLiteral("trailing"), QByteArrayLiteral("123abc\n"), val));
        QVERIFY(!parseFile(QStringLiteral("empty"), QByteArrayLiteral("   \n"), val));
        QVERIFY(!parseFile(QStringLiteral("overflow"), QByteArrayLiteral("99999999999999\n"), val));
        // Lines exceeding the 64-byte stack buffer must be rejected instead of silently truncated.
        QVERIFY(!parseFile(QStringLiteral("long_prefix"), QByteArray(60, ' ') + QByteArrayLiteral("123456\n"), val));
        QVERIFY(!parseFile(QStringLiteral("long_suffix"),
                           QByteArrayLiteral("123") + QByteArray(61, ' ') + QByteArrayLiteral("abc\n"), val));
        // A line that ends cleanly at byte 64 with '\n' on byte 65 is accepted.
        QVERIFY(parseFile(QStringLiteral("exact64"), QByteArray(61, ' ') + QByteArrayLiteral("123\n"), val));
        QCOMPARE(val, 123);
        QVERIFY(!BrightnessStore::readSysfsIntFile(nullptr, val));
        QVERIFY(!BrightnessStore::readSysfsIntFile("", val));
        QVERIFY(!BrightnessStore::readSysfsIntFile("/nonexistent/phosphor-brightness-test-path", val));

        // Percentage math guards.
        int32_t raw = -1;
        QVERIFY(BrightnessStore::percentageToBrightness(0.5, 255, raw));
        QCOMPARE(raw, 128);
        QVERIFY(BrightnessStore::percentageToBrightness(1.5, 100, raw));
        QCOMPARE(raw, 100);
        QVERIFY(BrightnessStore::percentageToBrightness(-0.5, 100, raw));
        QCOMPARE(raw, 0);
        QVERIFY(!BrightnessStore::percentageToBrightness(std::numeric_limits<double>::quiet_NaN(), 100, raw));
        QVERIFY(!BrightnessStore::percentageToBrightness(std::numeric_limits<double>::infinity(), 100, raw));
        QVERIFY(!BrightnessStore::percentageToBrightness(0.5, 0, raw));
        QCOMPARE(BrightnessStore::computePercentage(300, 200), 1.0);
        QCOMPARE(BrightnessStore::computePercentage(-10, 200), 0.0);
        QCOMPARE(BrightnessStore::computePercentage(10, 0), 0.0);
    }

    void enumerateSysfsFollowsSymlinksAndSortsDeterministically()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        // Real Linux /sys/class/backlight/* entries are symlinks to ../../devices/*.
        const QString realTarget = root.path() + QStringLiteral("/devices/pci0/panel_b");
        writeTextFile(realTarget + QStringLiteral("/brightness"), QByteArrayLiteral("80\n"));
        writeTextFile(realTarget + QStringLiteral("/max_brightness"), QByteArrayLiteral("160\n"));

        const QString backlightDir = root.path() + QStringLiteral("/class/backlight");
        QVERIFY(QDir().mkpath(backlightDir));
        QVERIFY(QFile::link(realTarget, backlightDir + QStringLiteral("/panel_b")));

        const QString panelA = backlightDir + QStringLiteral("/panel_a");
        writeTextFile(panelA + QStringLiteral("/brightness"), QByteArrayLiteral("40\n"));
        writeTextFile(panelA + QStringLiteral("/max_brightness"), QByteArrayLiteral("100\n"));

        // Non-directory file inside class/backlight must be ignored.
        writeTextFile(backlightDir + QStringLiteral("/stray_file"), QByteArrayLiteral("1\n"));

        const QString kbdDir = root.path() + QStringLiteral("/class/leds/asus::kbd_backlight");
        writeTextFile(kbdDir + QStringLiteral("/brightness"), QByteArrayLiteral("2\n"));
        writeTextFile(kbdDir + QStringLiteral("/max_brightness"), QByteArrayLiteral("3\n"));
        const QString capslockDir = root.path() + QStringLiteral("/class/leds/input0::capslock");
        writeTextFile(capslockDir + QStringLiteral("/brightness"), QByteArrayLiteral("0\n"));
        writeTextFile(capslockDir + QStringLiteral("/max_brightness"), QByteArrayLiteral("1\n"));

        BrightnessStore store;
        std::vector<BrightnessDeviceHandle> added;
        QCOMPARE(store.enumerateSysfs(root.path(), &added), 3u);
        QCOMPARE(added.size(), std::size_t(3));
        QCOMPARE(store.cold(added[0])->name, QStringLiteral("panel_a"));
        QCOMPARE(store.hot(added[0])->brightness, 40);
        QCOMPARE(store.cold(added[1])->name, QStringLiteral("panel_b"));
        QCOMPARE(store.hot(added[1])->brightness, 80);
        QCOMPARE(store.hot(added[1])->maxBrightness, 160);
        QCOMPARE(store.cold(added[2])->name, QStringLiteral("asus::kbd_backlight"));
        QCOMPARE(store.hot(added[2])->kind, BrightnessKind::Keyboard);
    }

    void zeroAllocSteadyStateRefreshAndModelScan()
    {
#if defined(BRIGHT_STORE_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString panelDir = root.path() + QStringLiteral("/class/backlight/intel_backlight");
        writeTextFile(panelDir + QStringLiteral("/brightness"), QByteArrayLiteral("120\n"));
        writeTextFile(panelDir + QStringLiteral("/max_brightness"), QByteArrayLiteral("255\n"));

        // Cross-DSO positive baseline: inserting into BrightnessStore allocates inside
        // libPhosphorServiceBrightness.
        {
            BrightnessStore probeStore;
            AllocCounterScope baseline;
            const BrightnessDeviceHandle h =
                probeStore.addExternalDevice(QStringLiteral("i2c-1"), QStringLiteral("M"), 50, 100);
            baseline.finish();
            QVERIFY(h.isValid());
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }

        BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                            QStringLiteral("/fake/session"));
        QCOMPARE(host.deviceCount(), 1);

        BrightnessDeviceModel model;
        model.setHost(&host);
        QCOMPARE(model.rowCount(), 1);

        // Warm roleNames cache and materialize one facade.
        (void)model.roleNames();
        BrightnessDevice* dev = host.deviceAt(0);
        QVERIFY(dev != nullptr);
        QVERIFY(dev->handle().isValid());
        QCOMPARE(model.data(model.index(0), BrightnessDeviceModel::DeviceRole).value<QObject*>(), dev);

        // Steady-state refresh and model hot-role scans must allocate zero heap memory.
        AllocCounterScope steady;
        quint64 acc = 0;
        for (int i = 0; i < 100; ++i) {
            dev->refresh();
            acc += static_cast<quint64>(dev->brightness());
            acc += static_cast<quint64>(model.roleNames().size());
            const QModelIndex idx = model.index(0);
            acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::BrightnessRole).toInt());
            acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::MaxBrightnessRole).toInt());
            acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::KindRole).toInt());
        }
        steady.finish();
        QVERIFY(acc > 0);
        QCOMPARE(steady.count, uint64_t(0));
#endif
    }

    void aChangeOfTheFirmwareIsRead()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString dir = root.path() + QStringLiteral("/class/leds/kbd::kbd_backlight");
        QVERIFY(QDir().mkpath(dir));
        const QString path = dir + QStringLiteral("/brightness");
        writeTextFile(dir + QStringLiteral("/max_brightness"), QByteArrayLiteral("3\n"));
        writeTextFile(dir + QStringLiteral("/old"), QByteArrayLiteral("1\n"));
        writeTextFile(dir + QStringLiteral("/new"), QByteArrayLiteral("2\n"));
        writeTextFile(path + QStringLiteral("_hw_changed"), QByteArrayLiteral("1\n"));
        QVERIFY(QFile::link(dir + QStringLiteral("/old"), path));

        BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                            QStringLiteral("/fake/session"));
        QCOMPARE(host.deviceCount(), 1);
        BrightnessDevice* dev = host.deviceAt(0);
        QCOMPARE(dev->brightness(), 1);
        // The kernel changes the value with no event on its file.
        QVERIFY(QFile::remove(path));
        QVERIFY(QFile::link(dir + QStringLiteral("/new"), path));
        QTest::qWait(50);
        QCOMPARE(dev->brightness(), 1);
        writeTextFile(path + QStringLiteral("_hw_changed"), QByteArrayLiteral("2\n"));
        QTRY_COMPARE(dev->brightness(), 2);
    }

    void reentrantDestructionAndSyntheticLifetimeAreSafe()
    {
        // Destroy BrightnessHost inside BrightnessDevice::brightnessChanged.
        {
            QTemporaryDir root;
            QVERIFY(root.isValid());
            const QString panelDir = root.path() + QStringLiteral("/class/backlight/panel0");
            writeTextFile(panelDir + QStringLiteral("/brightness"), QByteArrayLiteral("100\n"));
            writeTextFile(panelDir + QStringLiteral("/max_brightness"), QByteArrayLiteral("255\n"));

            auto host =
                std::make_unique<BrightnessHost>(root.path(), QDBusConnection(QString()),
                                                 QStringLiteral("org.example.Logind"), QStringLiteral("/fake/session"));
            BrightnessDeviceModel model;
            model.setHost(host.get());
            BrightnessDevice* dev = host->deviceAt(0);
            QVERIFY(dev != nullptr);

            bool destroyed = false;
            QObject::connect(dev, &BrightnessDevice::brightnessChanged, this, [&]() {
                destroyed = true;
                host.reset();
            });
            writeTextFile(panelDir + QStringLiteral("/brightness"), QByteArrayLiteral("180\n"));
            dev->refresh();
            QVERIFY(destroyed);
            QVERIFY(!host);
            QCOMPARE(model.host(), nullptr);
            QCOMPARE(model.rowCount(), 0);
        }

        // Destroying a synthetic BrightnessDevice removes its row safely without dangling,
        // even when a rowsAboutToBeRemoved slot reads NameRole.
        {
            QTemporaryDir root;
            QVERIFY(root.isValid());
            BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                QStringLiteral("/fake/session"));
            BrightnessDeviceModel model;
            model.setHost(&host);

            auto external = std::make_unique<BrightnessDevice>(QStringLiteral("i2c-5"), QStringLiteral("Temp"), 50, 100,
                                                               [](int) { });
            Q_EMIT host.deviceAdded(external.get());
            QCOMPARE(model.rowCount(), 1);
            QVariant observedName(QStringLiteral("sentinel"));
            QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved, this,
                             [&](const QModelIndex&, int first, int) {
                                 observedName = model.data(model.index(first), BrightnessDeviceModel::NameRole);
                             });
            QSignalSpy countSpy(&model, &BrightnessDeviceModel::countChanged);
            external.reset();
            QVERIFY(!observedName.isValid());
            QCOMPARE(model.rowCount(), 0);
            QCOMPARE(countSpy.count(), 1);
        }

        // Deleting a host-backed facade child early must not dangle in slotFacades.
        {
            QTemporaryDir root;
            QVERIFY(root.isValid());
            const QString panelDir = root.path() + QStringLiteral("/class/backlight/panel0");
            writeTextFile(panelDir + QStringLiteral("/brightness"), QByteArrayLiteral("100\n"));
            writeTextFile(panelDir + QStringLiteral("/max_brightness"), QByteArrayLiteral("200\n"));

            BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                QStringLiteral("/fake/session"));
            BrightnessDevice* firstFacade = host.deviceAt(0);
            QVERIFY(firstFacade != nullptr);
            delete firstFacade;

            BrightnessDevice* rematerialized = host.deviceAt(0);
            QVERIFY(rematerialized != nullptr);
            QCOMPARE(rematerialized->brightness(), 100);
            QCOMPARE(rematerialized->maxBrightness(), 200);
        }
    }

    void multiModelTeardownAndReentrantSetHostAreSafe()
    {
        QTemporaryDir root1;
        QTemporaryDir root2;
        QVERIFY(root1.isValid());
        QVERIFY(root2.isValid());
        writeTextFile(root1.path() + QStringLiteral("/class/backlight/p1/brightness"), QByteArrayLiteral("50\n"));
        writeTextFile(root1.path() + QStringLiteral("/class/backlight/p1/max_brightness"), QByteArrayLiteral("100\n"));
        writeTextFile(root2.path() + QStringLiteral("/class/backlight/p2/brightness"), QByteArrayLiteral("20\n"));
        writeTextFile(root2.path() + QStringLiteral("/class/backlight/p2/max_brightness"), QByteArrayLiteral("100\n"));
        writeTextFile(root2.path() + QStringLiteral("/class/backlight/p3/brightness"), QByteArrayLiteral("30\n"));
        writeTextFile(root2.path() + QStringLiteral("/class/backlight/p3/max_brightness"), QByteArrayLiteral("100\n"));

        // Model1's hostChanged deletes sibling Model2 during host teardown (must not UAF).
        {
            auto host =
                std::make_unique<BrightnessHost>(root1.path(), QDBusConnection(QString()),
                                                 QStringLiteral("org.example.Logind"), QStringLiteral("/fake/session"));
            BrightnessDeviceModel model1;
            auto model2 = std::make_unique<BrightnessDeviceModel>();
            model1.setHost(host.get());
            model2->setHost(host.get());

            QObject::connect(&model1, &BrightnessDeviceModel::hostChanged, this, [&]() {
                model2.reset();
            });
            host.reset();
            QVERIFY(!model2);
            QCOMPARE(model1.host(), nullptr);
            QCOMPARE(model1.rowCount(), 0);
        }

        // Model1's hostChanged rebinds Model2 to host2 during host1 teardown.
        {
            auto host1 =
                std::make_unique<BrightnessHost>(root1.path(), QDBusConnection(QString()),
                                                 QStringLiteral("org.example.Logind"), QStringLiteral("/fake/session"));
            BrightnessHost host2(root2.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                 QStringLiteral("/fake/session"));
            BrightnessDeviceModel model1;
            BrightnessDeviceModel model2;
            model1.setHost(host1.get());
            model2.setHost(host1.get());

            QObject::connect(&model1, &BrightnessDeviceModel::hostChanged, this, [&]() {
                model2.setHost(&host2);
            });
            host1.reset();
            QCOMPARE(model2.host(), &host2);
            QCOMPARE(model2.rowCount(), host2.deviceCount());
        }

        // Reentrant setHost(&host2) inside modelReset and hostChanged produces exact signals.
        {
            BrightnessHost host1(root1.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                 QStringLiteral("/fake/session"));
            BrightnessHost host2(root2.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                 QStringLiteral("/fake/session"));
            BrightnessDeviceModel model;
            QSignalSpy hostSpy(&model, &BrightnessDeviceModel::hostChanged);
            QSignalSpy countSpy(&model, &BrightnessDeviceModel::countChanged);

            bool switched = false;
            QObject::connect(&model, &QAbstractItemModel::modelReset, this, [&]() {
                if (!switched && model.host() == &host1) {
                    switched = true;
                    model.setHost(&host2);
                }
            });
            model.setHost(&host1);
            QVERIFY(switched);
            QCOMPARE(model.host(), &host2);
            QCOMPARE(model.rowCount(), 2);
            QCOMPARE(hostSpy.count(), 1);
            QCOMPARE(countSpy.count(), 1);
        }

        // Reentrant setHost(&host2) inside modelAboutToBeReset avoids nested reset and binds cleanly.
        {
            BrightnessHost host1(root1.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                 QStringLiteral("/fake/session"));
            BrightnessHost host2(root2.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                 QStringLiteral("/fake/session"));
            BrightnessDeviceModel model;
            QSignalSpy hostSpy(&model, &BrightnessDeviceModel::hostChanged);
            QSignalSpy countSpy(&model, &BrightnessDeviceModel::countChanged);

            bool redirected = false;
            QObject::connect(&model, &QAbstractItemModel::modelAboutToBeReset, this, [&]() {
                if (!redirected) {
                    redirected = true;
                    model.setHost(&host2);
                }
            });
            model.setHost(&host1);
            QVERIFY(redirected);
            QCOMPARE(model.host(), &host2);
            QCOMPARE(model.rowCount(), 2);
            QCOMPARE(hostSpy.count(), 1);
            QCOMPARE(countSpy.count(), 1);
        }

        // Reentrant setHost() inside modelReset to a second host with the same deviceCount (1 -> 1)
        // must still emit countChanged() for the overall 0 -> 1 transition.
        {
            QTemporaryDir rootSame;
            QVERIFY(rootSame.isValid());
            writeTextFile(rootSame.path() + QStringLiteral("/class/backlight/s1/brightness"),
                          QByteArrayLiteral("50\n"));
            writeTextFile(rootSame.path() + QStringLiteral("/class/backlight/s1/max_brightness"),
                          QByteArrayLiteral("100\n"));
            BrightnessHost host1(root1.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                 QStringLiteral("/fake/session"));
            BrightnessHost hostSame(rootSame.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                    QStringLiteral("/fake/session"));
            QCOMPARE(host1.deviceCount(), 1);
            QCOMPARE(hostSame.deviceCount(), 1);

            BrightnessDeviceModel model;
            QSignalSpy hostSpy(&model, &BrightnessDeviceModel::hostChanged);
            QSignalSpy countSpy(&model, &BrightnessDeviceModel::countChanged);

            bool switched = false;
            QObject::connect(&model, &QAbstractItemModel::modelReset, this, [&]() {
                if (!switched && model.host() == &host1) {
                    switched = true;
                    model.setHost(&hostSame);
                }
            });
            model.setHost(&host1);
            QVERIFY(switched);
            QCOMPARE(model.host(), &hostSame);
            QCOMPARE(model.rowCount(), 1);
            QCOMPARE(hostSpy.count(), 1);
            QCOMPARE(countSpy.count(), 1);
        }
    }
};

QTEST_GUILESS_MAIN(TestBrightnessStore)
#include "test_brightnessstore.moc"
