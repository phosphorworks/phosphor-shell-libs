// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceIconTheme/IconImageProvider.h>
#include <PhosphorServiceIconTheme/IconThemeResolver.h>
#include <PhosphorServiceIconTheme/IconThemeStore.h>

#include <QDir>
#include <QFile>
#include <QImage>
#include <QScopeGuard>
#include <QSize>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <string>

using PhosphorServiceIconTheme::IconImageProvider;
using PhosphorServiceIconTheme::IconThemeHandle;
using PhosphorServiceIconTheme::IconThemeResolver;
using PhosphorServiceIconTheme::IconThemeStore;

#if defined(__SANITIZE_ADDRESS__)
#define ICONTHEME_BENCH_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define ICONTHEME_BENCH_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(ICONTHEME_BENCH_UNDER_ASAN)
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

bool writeRealisticThemeFixture(const QString& iconsRoot)
{
    const QStringList sizes = {
        QStringLiteral("16x16"), QStringLiteral("22x22"), QStringLiteral("24x24"),   QStringLiteral("32x32"),
        QStringLiteral("48x48"), QStringLiteral("64x64"), QStringLiteral("128x128"),
    };
    const QStringList contexts = {
        QStringLiteral("apps"),
        QStringLiteral("status"),
        QStringLiteral("actions"),
        QStringLiteral("devices"),
    };

    auto writeTheme = [&](const QString& themeName, const QString& inherits, bool addScalable) -> bool {
        QStringList dirs;
        QString body;
        for (const QString& sz : sizes) {
            const int px = sz.left(sz.indexOf(QLatin1Char('x'))).toInt();
            for (const QString& ctx : contexts) {
                const QString rel = sz + QLatin1Char('/') + ctx;
                dirs.append(rel);
                if (!QDir().mkpath(iconsRoot + QLatin1Char('/') + themeName + QLatin1Char('/') + rel)) {
                    return false;
                }
                body += QStringLiteral("[%1]\nSize=%2\nScale=1\nType=Threshold\nThreshold=2\nContext=%3\n\n")
                            .arg(rel)
                            .arg(px)
                            .arg(ctx);
            }
        }
        if (addScalable) {
            const QString rel = QStringLiteral("scalable/apps");
            dirs.append(rel);
            if (!QDir().mkpath(iconsRoot + QLatin1Char('/') + themeName + QLatin1Char('/') + rel)) {
                return false;
            }
            body += QStringLiteral(
                "[scalable/apps]\nSize=48\nMinSize=8\nMaxSize=512\nScale=1\nType=Scalable\nContext=Applications\n\n");
        }

        QFile index(iconsRoot + QLatin1Char('/') + themeName + QStringLiteral("/index.theme"));
        if (!index.open(QIODevice::WriteOnly)) {
            return false;
        }
        QString header = QStringLiteral("[Icon Theme]\nName=%1\n").arg(themeName);
        if (!inherits.isEmpty()) {
            header += QStringLiteral("Inherits=%1\n").arg(inherits);
        }
        header += QStringLiteral("Directories=%1\n\n").arg(dirs.join(QLatin1Char(',')));
        const QByteArray encoded = (header + body).toUtf8();
        if (index.write(encoded) != encoded.size()) {
            return false;
        }
        index.close();
        return true;
    };

    if (!writeTheme(QStringLiteral("benchchild"), QStringLiteral("benchparent"), true)
        || !writeTheme(QStringLiteral("benchparent"), QStringLiteral("hicolor"), true)
        || !writeTheme(QStringLiteral("hicolor"), QString(), false)) {
        return false;
    }

    QImage icon(16, 16, QImage::Format_ARGB32);
    icon.fill(Qt::blue);
    for (int i = 0; i < 8; ++i) {
        if (!icon.save(iconsRoot + QStringLiteral("/benchchild/24x24/apps/child-app-%1.png").arg(i))) {
            return false;
        }
    }
    if (!icon.save(iconsRoot + QStringLiteral("/benchparent/32x32/status/parent-status.png"))) {
        return false;
    }
    if (!icon.save(iconsRoot + QStringLiteral("/hicolor/48x48/apps/hicolor-only.png"))) {
        return false;
    }
    return true;
}

} // namespace

#if !defined(ICONTHEME_BENCH_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define ICONTHEME_BENCH_NOINLINE __attribute__((noinline))
#else
#define ICONTHEME_BENCH_NOINLINE
#endif

ICONTHEME_BENCH_NOINLINE void* operator new(std::size_t size)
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

ICONTHEME_BENCH_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

ICONTHEME_BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

ICONTHEME_BENCH_NOINLINE void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return ::operator new(size, std::nothrow);
}

ICONTHEME_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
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

ICONTHEME_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

ICONTHEME_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment,
                                            const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

ICONTHEME_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment,
                                              const std::nothrow_t&) noexcept
{
    return ::operator new(size, alignment, std::nothrow);
}

ICONTHEME_BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

ICONTHEME_BENCH_NOINLINE void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

ICONTHEME_BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

ICONTHEME_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

ICONTHEME_BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

ICONTHEME_BENCH_NOINLINE void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

ICONTHEME_BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

ICONTHEME_BENCH_NOINLINE void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestIconThemeBenchmark : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_fixtureRoot;
    QString m_iconsRoot;
    bool m_hadDataHome = false;
    QByteArray m_savedDataHome;
    bool m_hadDataDirs = false;
    QByteArray m_savedDataDirs;

#if !defined(ICONTHEME_BENCH_UNDER_ASAN)
    void verifyCrossDsoAllocBaseline()
    {
        IconThemeStore probe;
        probe.setSearchPaths({m_iconsRoot});
        AllocScope baseline;
        const IconThemeHandle h = probe.ensureThemeLoaded(QStringLiteral("benchchild"));
        baseline.finish();
        QVERIFY(h.isValid());
        QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
    }
#endif

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_fixtureRoot.isValid());
        m_iconsRoot = m_fixtureRoot.path() + QStringLiteral("/icons");
        QVERIFY(writeRealisticThemeFixture(m_iconsRoot));
        m_hadDataHome = qEnvironmentVariableIsSet("XDG_DATA_HOME");
        m_savedDataHome = qgetenv("XDG_DATA_HOME");
        m_hadDataDirs = qEnvironmentVariableIsSet("XDG_DATA_DIRS");
        m_savedDataDirs = qgetenv("XDG_DATA_DIRS");
        qputenv("XDG_DATA_HOME", m_fixtureRoot.path().toUtf8());
        qputenv("XDG_DATA_DIRS", m_fixtureRoot.path().toUtf8());
    }

    void cleanupTestCase()
    {
        if (m_hadDataHome) {
            qputenv("XDG_DATA_HOME", m_savedDataHome);
        } else {
            qunsetenv("XDG_DATA_HOME");
        }
        if (m_hadDataDirs) {
            qputenv("XDG_DATA_DIRS", m_savedDataDirs);
        } else {
            qunsetenv("XDG_DATA_DIRS");
        }
        IconThemeResolver::instance()->setThemeName(QString());
    }

    void coldThemeParseAndInheritedLookup()
    {
        auto* r = IconThemeResolver::instance();
        const QString hicolorOnly = QStringLiteral("hicolor-only");
        const QString childTheme = QStringLiteral("benchchild");
        const QString altTheme = QStringLiteral("benchparent");

        quint64 hits = 0;
        QBENCHMARK {
            // Switch theme to clear themeCache and resolvedCache so index.theme parsing is measured.
            r->setThemeName(altTheme);
            r->setThemeName(childTheme);
            const QImage img = r->iconForName(hicolorOnly, 48, 1);
            if (!img.isNull()) {
                ++hits;
            }
        }
        QVERIFY(hits > 0);
    }

    void iconForNameCacheHitBurst()
    {
        auto* r = IconThemeResolver::instance();
        r->setThemeName(QStringLiteral("benchchild"));

        QStringList names;
        names.reserve(8);
        for (int i = 0; i < 8; ++i) {
            names.append(QStringLiteral("child-app-%1").arg(i));
            QVERIFY(!r->iconForName(names.last(), 24, 1).isNull());
        }

        quint64 pixels = 0;
        QBENCHMARK {
            for (int iter = 0; iter < 125; ++iter) {
                for (const QString& n : names) {
                    const QImage img = r->iconForName(n, 24, 1);
                    pixels += static_cast<quint64>(img.width());
                }
            }
        }
        QVERIFY(pixels > 0);
    }

    void iconForNameCacheHitAllocs()
    {
#if defined(ICONTHEME_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        verifyCrossDsoAllocBaseline();

        auto* r = IconThemeResolver::instance();
        r->setThemeName(QStringLiteral("benchchild"));

        QStringList names;
        names.reserve(8);
        for (int i = 0; i < 8; ++i) {
            names.append(QStringLiteral("child-app-%1").arg(i));
            QVERIFY(!r->iconForName(names.last(), 24, 1).isNull());
        }

        quint64 pixels = 0;
        AllocScope scope;
        for (int iter = 0; iter < 125; ++iter) {
            for (const QString& n : names) {
                const QImage img = r->iconForName(n, 24, 1);
                pixels += static_cast<quint64>(img.width());
            }
        }
        scope.finish();
        QCOMPARE(pixels, uint64_t(125 * 8 * 16));
        qInfo("BENCH iconForNameCacheHitBurst (1000 hits): allocs=%llu bytes=%llu",
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }

    void uncachedMissWalkBurst()
    {
        auto* r = IconThemeResolver::instance();
        r->setThemeName(QStringLiteral("benchchild"));
        // Prime theme index caches so only the walk and filesystem probing are measured.
        QVERIFY(!r->iconForName(QStringLiteral("hicolor-only"), 48, 1).isNull());

        const QString missing = QStringLiteral("definitely-missing-icon-name");
        quint64 misses = 0;
        QBENCHMARK {
            for (int iter = 0; iter < 10; ++iter) {
                if (r->iconForName(missing, 24, 1).isNull()) {
                    ++misses;
                }
            }
        }
        QVERIFY(misses > 0);
    }

    void uncachedMissWalkAllocs()
    {
#if defined(ICONTHEME_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        verifyCrossDsoAllocBaseline();

        auto* r = IconThemeResolver::instance();
        r->setThemeName(QStringLiteral("benchchild"));
        QVERIFY(!r->iconForName(QStringLiteral("hicolor-only"), 48, 1).isNull());

        const QString missing = QStringLiteral("definitely-missing-icon-name");
        quint64 misses = 0;
        AllocScope scope;
        for (int iter = 0; iter < 10; ++iter) {
            if (r->iconForName(missing, 24, 1).isNull()) {
                ++misses;
            }
        }
        scope.finish();
        QCOMPARE(misses, uint64_t(10));
        qInfo("BENCH uncachedMissWalk (10 misses x 3 themes x ~28 dirs): allocs=%llu bytes=%llu",
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }

    void imageProviderRequestHitBurst()
    {
        IconImageProvider provider;
        QImage src(24, 24, QImage::Format_ARGB32);
        src.fill(Qt::green);

        QStringList queryKeys;
        QStringList plainIds;
        for (int i = 0; i < 8; ++i) {
            const QString id = QStringLiteral("tray-item-%1").arg(i);
            plainIds.append(id);
            queryKeys.append(id + QStringLiteral("?v=987654321"));
            IconImageProvider::setImage(id, src);
        }
        const auto cleanup = qScopeGuard([&]() {
            for (const QString& id : plainIds) {
                IconImageProvider::clearImage(id);
            }
        });

        quint64 acc = 0;
        QSize outSz;
        QBENCHMARK {
            for (int iter = 0; iter < 250; ++iter) {
                for (const QString& qk : queryKeys) {
                    const QImage img = provider.requestImage(qk, &outSz, QSize());
                    acc += static_cast<quint64>(img.width());
                }
            }
        }
        QVERIFY(acc > 0);
    }

    void imageProviderRequestHitAllocs()
    {
#if defined(ICONTHEME_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        verifyCrossDsoAllocBaseline();

        IconImageProvider provider;
        QImage src(24, 24, QImage::Format_ARGB32);
        src.fill(Qt::green);

        QStringList queryKeys;
        QStringList plainIds;
        for (int i = 0; i < 8; ++i) {
            const QString id = QStringLiteral("tray-alloc-item-%1").arg(i);
            plainIds.append(id);
            queryKeys.append(id + QStringLiteral("?v=987654321"));
            IconImageProvider::setImage(id, src);
        }
        const auto cleanup = qScopeGuard([&]() {
            for (const QString& id : plainIds) {
                IconImageProvider::clearImage(id);
            }
        });

        quint64 acc = 0;
        QSize outSz;
        AllocScope scope;
        for (int iter = 0; iter < 250; ++iter) {
            for (const QString& qk : queryKeys) {
                const QImage img = provider.requestImage(qk, &outSz, QSize());
                acc += static_cast<quint64>(img.width());
            }
        }
        scope.finish();
        QCOMPARE(acc, uint64_t(250 * 8 * 24));
        qInfo("BENCH imageProviderRequestHit (2000 hits): allocs=%llu bytes=%llu",
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
        QCOMPARE(scope.count, uint64_t(0));
#endif
    }

    void decodePixmapsBurst()
    {
        QByteArray blob(64 * 64 * 4, '\0');
        for (int i = 0; i < 64 * 64; ++i) {
            blob[i * 4 + 0] = static_cast<char>(0xFF);
            blob[i * 4 + 1] = static_cast<char>(i & 0xFF);
            blob[i * 4 + 2] = static_cast<char>((i >> 3) & 0xFF);
            blob[i * 4 + 3] = static_cast<char>((i >> 6) & 0xFF);
        }
        QList<QPair<QSize, QByteArray>> pixmaps;
        pixmaps.append({QSize(16, 16), QByteArray(16 * 16 * 4, '\0')});
        pixmaps.append({QSize(64, 64), blob});
        pixmaps.append({QSize(128, 128), QByteArray(128 * 128 * 4, '\0')});

        quint64 acc = 0;
        QBENCHMARK {
            for (int iter = 0; iter < 200; ++iter) {
                const QImage img = IconThemeResolver::decodePixmaps(pixmaps, 48);
                acc += static_cast<quint64>(img.width());
            }
        }
        QVERIFY(acc > 0);
    }
};

QTEST_MAIN(TestIconThemeBenchmark)
#include "test_icontheme_benchmark.moc"
