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
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>
#include <utility>
#include <vector>

using namespace PhosphorServiceBrightness;

#if defined(__SANITIZE_ADDRESS__)
#define BRIGHT_BENCH_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define BRIGHT_BENCH_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(BRIGHT_BENCH_UNDER_ASAN)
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

constexpr auto kDummySession = "/fake/session";

void writeSysfsFile(const QString& path, const QByteArray& content)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly | QIODevice::Truncate), qPrintable(path));
    file.write(content);
}

void populateSysfsTree(const QString& root)
{
    for (int i = 0; i < 4; ++i) {
        const QString dir = root + QStringLiteral("/class/backlight/panel_%1").arg(i);
        writeSysfsFile(dir + QStringLiteral("/brightness"), QByteArray::number(100 + i * 25) + '\n');
        writeSysfsFile(dir + QStringLiteral("/max_brightness"), QByteArrayLiteral("1000\n"));
    }
    for (int i = 0; i < 2; ++i) {
        const QString dir = root + QStringLiteral("/class/leds/kbd%1::kbd_backlight").arg(i);
        writeSysfsFile(dir + QStringLiteral("/brightness"), QByteArrayLiteral("2\n"));
        writeSysfsFile(dir + QStringLiteral("/max_brightness"), QByteArrayLiteral("3\n"));
    }
    // 14 non-brightness indicator LEDs to exercise filtering.
    for (int i = 0; i < 14; ++i) {
        const QString dir = root + QStringLiteral("/class/leds/input%1::capslock").arg(i);
        writeSysfsFile(dir + QStringLiteral("/brightness"), QByteArrayLiteral("0\n"));
        writeSysfsFile(dir + QStringLiteral("/max_brightness"), QByteArrayLiteral("1\n"));
    }
}

} // namespace

#if !defined(BRIGHT_BENCH_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define BRIGHT_BENCH_NOINLINE __attribute__((noinline))
#else
#define BRIGHT_BENCH_NOINLINE
#endif

BRIGHT_BENCH_NOINLINE void* operator new(std::size_t size)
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

BRIGHT_BENCH_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

BRIGHT_BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

BRIGHT_BENCH_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

BRIGHT_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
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

BRIGHT_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

BRIGHT_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

BRIGHT_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

BRIGHT_BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

BRIGHT_BENCH_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

BRIGHT_BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

BRIGHT_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

BRIGHT_BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

BRIGHT_BENCH_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

BRIGHT_BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

BRIGHT_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestBrightnessBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void sysfsEnumerationChurn()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        populateSysfsTree(root.path());

        quint64 totalDevices = 0;
        QBENCHMARK {
            BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                                QLatin1String(kDummySession));
            totalDevices += static_cast<quint64>(host.deviceCount());
        }
        QVERIFY(totalDevices > 0);
    }

    void sysfsRefreshBurst()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        populateSysfsTree(root.path());

        BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                            QLatin1String(kDummySession));
        const auto devices = host.devices();
        QCOMPARE(devices.size(), 6);

        quint64 sum = 0;
        QBENCHMARK {
            for (int iter = 0; iter < 50; ++iter) {
                for (auto* dev : devices) {
                    dev->refresh();
                    sum += static_cast<quint64>(dev->brightness());
                }
            }
        }
        QVERIFY(sum > 0);
    }

    void sysfsRefreshBurstAllocs()
    {
#if defined(BRIGHT_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        QTemporaryDir root;
        QVERIFY(root.isValid());
        populateSysfsTree(root.path());

        BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                            QLatin1String(kDummySession));
        const auto devices = host.devices();
        QCOMPARE(devices.size(), 6);

        // Verify cross-DSO operator new interposition observes library heap allocations.
        {
            BrightnessStore probeStore;
            AllocScope baseline;
            const BrightnessDeviceHandle h =
                probeStore.addExternalDevice(QStringLiteral("i2c-1"), QStringLiteral("M"), 50, 100);
            baseline.finish();
            QVERIFY(h.isValid());
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }

        // Warm caches.
        for (auto* dev : devices) {
            dev->refresh();
        }

        quint64 sum = 0;
        AllocScope scope;
        for (int iter = 0; iter < 50; ++iter) {
            for (auto* dev : devices) {
                dev->refresh();
                sum += static_cast<quint64>(dev->brightness());
            }
        }
        scope.finish();
        QVERIFY(sum > 0);
        qInfo("BENCH sysfsRefreshBurst: allocs=%llu bytes=%llu", static_cast<unsigned long long>(scope.count),
              static_cast<unsigned long long>(scope.bytes));
#endif
    }

    void modelDataAndRoleNamesScan()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        populateSysfsTree(root.path());

        BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                            QLatin1String(kDummySession));
        BrightnessDeviceModel model;
        model.setHost(&host);
        QCOMPARE(model.rowCount(), 6);

        quint64 acc = 0;
        QBENCHMARK {
            for (int iter = 0; iter < 200; ++iter) {
                acc += static_cast<quint64>(model.roleNames().size());
                for (int row = 0; row < 6; ++row) {
                    const QModelIndex idx = model.index(row);
                    acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::IdRole).toString().size());
                    acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::NameRole).toString().size());
                    acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::KindRole).toInt());
                    acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::BrightnessRole).toInt());
                    acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::MaxBrightnessRole).toInt());
                    acc +=
                        static_cast<quint64>(model.data(idx, BrightnessDeviceModel::PercentageRole).toDouble() * 100.0);
                }
            }
        }
        QVERIFY(acc > 0);
    }

    void modelDataAndRoleNamesScanAllocs()
    {
#if defined(BRIGHT_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        QTemporaryDir root;
        QVERIFY(root.isValid());
        populateSysfsTree(root.path());

        BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                            QLatin1String(kDummySession));
        BrightnessDeviceModel model;
        model.setHost(&host);
        QCOMPARE(model.rowCount(), 6);

        // Verify cross-DSO operator new interposition observes library heap allocations.
        {
            BrightnessStore probeStore;
            AllocScope baseline;
            const BrightnessDeviceHandle h =
                probeStore.addExternalDevice(QStringLiteral("i2c-1"), QStringLiteral("M"), 50, 100);
            baseline.finish();
            QVERIFY(h.isValid());
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }

        // Warm roleNames cache if present.
        (void)model.roleNames();

        quint64 acc = 0;
        AllocScope scope;
        for (int iter = 0; iter < 200; ++iter) {
            acc += static_cast<quint64>(model.roleNames().size());
            for (int row = 0; row < 6; ++row) {
                const QModelIndex idx = model.index(row);
                acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::IdRole).toString().size());
                acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::NameRole).toString().size());
                acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::KindRole).toInt());
                acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::BrightnessRole).toInt());
                acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::MaxBrightnessRole).toInt());
                acc += static_cast<quint64>(model.data(idx, BrightnessDeviceModel::PercentageRole).toDouble() * 100.0);
            }
        }
        scope.finish();
        QVERIFY(acc > 0);
        qInfo("BENCH modelDataAndRoleNamesScan: allocs=%llu bytes=%llu", static_cast<unsigned long long>(scope.count),
              static_cast<unsigned long long>(scope.bytes));
#endif
    }

    void externalReadBackAndModelUpdateBurst()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        BrightnessHost host(root.path(), QDBusConnection(QString()), QStringLiteral("org.example.Logind"),
                            QLatin1String(kDummySession));
        BrightnessDeviceModel model;
        model.setHost(&host);

        std::vector<std::unique_ptr<BrightnessDevice>> externals;
        for (int i = 0; i < 4; ++i) {
            auto dev = std::make_unique<BrightnessDevice>(QStringLiteral("i2c-%1").arg(i),
                                                          QStringLiteral("Monitor %1").arg(i), 50, 100, [](int) { });
            Q_EMIT host.deviceAdded(dev.get());
            externals.push_back(std::move(dev));
        }
        QCOMPARE(model.rowCount(), 4);

        int updates = 0;
        QObject::connect(&model, &QAbstractItemModel::dataChanged, this, [&updates]() {
            ++updates;
        });

        QBENCHMARK {
            for (int i = 0; i < 250; ++i) {
                const int val = (i % 100) + 1;
                for (auto& dev : externals) {
                    dev->applyExternalValue(val);
                }
            }
        }
        QVERIFY(updates > 0);
    }
};

QTEST_GUILESS_MAIN(TestBrightnessBenchmark)
#include "test_brightness_benchmark.moc"
