// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for phosphor-service-mpris. Measures CPU time and heap allocation
// counts on representative MprisHost, MprisPlayer, and MprisPlayerModel
// workloads. Covers player discovery churn, property and metadata updates,
// seek updates, and model role reads.

#include <PhosphorServiceMpris/MprisHost.h>
#include <PhosphorServiceMpris/MprisPlayer.h>
#include <PhosphorServiceMpris/MprisPlayerModel.h>

#include <QCoreApplication>
#include <QDBusObjectPath>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QTest>
#include <QVariantMap>

#include <chrono>
#include <cstdlib>
#include <new>
#include <vector>

using namespace PhosphorServiceMpris;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_MPRIS_BENCH_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_MPRIS_BENCH_ASAN 1
#else
#define PHOSPHOR_MPRIS_BENCH_ASAN 0
#endif
#else
#define PHOSPHOR_MPRIS_BENCH_ASAN 0
#endif

namespace {

#if !PHOSPHOR_MPRIS_BENCH_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
thread_local std::size_t t_allocBytes = 0;
#endif

struct AllocScope
{
    AllocScope()
    {
#if !PHOSPHOR_MPRIS_BENCH_ASAN
        t_allocCount = 0;
        t_allocBytes = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocScope()
    {
#if !PHOSPHOR_MPRIS_BENCH_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_MPRIS_BENCH_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
    [[nodiscard]] std::size_t bytes() const
    {
#if !PHOSPHOR_MPRIS_BENCH_ASAN
        return t_allocBytes;
#else
        return 0;
#endif
    }
};

void logBench(const char* name, int items, long long us, const AllocScope& allocs)
{
#if !PHOSPHOR_MPRIS_BENCH_ASAN
    qInfo("[bench] %s (%d items): %lld us, %zu allocs, %zu bytes", name, items, us, allocs.count(), allocs.bytes());
#else
    Q_UNUSED(allocs)
    qInfo("[bench] %s (%d items): %lld us, allocs n/a (ASan)", name, items, us);
#endif
}

constexpr int kPlayerCount = 32;
constexpr int kUpdateRounds = 50;

QVariantMap makeRootProps(int i)
{
    QVariantMap m;
    m.insert(QStringLiteral("Identity"), QStringLiteral("Player %1").arg(i));
    m.insert(QStringLiteral("DesktopEntry"), QStringLiteral("org.example.player%1").arg(i));
    return m;
}

QVariantMap makePlayerProps(int playerIdx, int round)
{
    QVariantMap meta;
    meta.insert(
        QStringLiteral("mpris:trackid"),
        QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/mpris/track/%1_%2").arg(playerIdx).arg(round))));
    meta.insert(QStringLiteral("mpris:length"), QVariant::fromValue(qlonglong(180000000 + round * 1000)));
    meta.insert(QStringLiteral("xesam:title"), QStringLiteral("Track Title %1-%2").arg(playerIdx).arg(round));
    meta.insert(QStringLiteral("xesam:artist"),
                QStringList{QStringLiteral("Artist %1").arg(playerIdx), QStringLiteral("Guest %1").arg(round)});
    meta.insert(QStringLiteral("xesam:album"), QStringLiteral("Album %1").arg(round));
    meta.insert(QStringLiteral("mpris:artUrl"), QStringLiteral("https://example.invalid/art/%1.jpg").arg(round));

    QVariantMap props;
    props.insert(QStringLiteral("PlaybackStatus"),
                 (round % 2 == 0) ? QStringLiteral("Playing") : QStringLiteral("Paused"));
    props.insert(QStringLiteral("Volume"), 0.25 + 0.01 * (round % 50));
    props.insert(QStringLiteral("Rate"), 1.0);
    props.insert(QStringLiteral("Shuffle"), (round % 2) == 0);
    props.insert(QStringLiteral("LoopStatus"), QStringLiteral("Playlist"));
    props.insert(QStringLiteral("CanPlay"), true);
    props.insert(QStringLiteral("CanPause"), true);
    props.insert(QStringLiteral("CanSeek"), true);
    props.insert(QStringLiteral("CanGoNext"), true);
    props.insert(QStringLiteral("CanGoPrevious"), true);
    props.insert(QStringLiteral("CanControl"), true);
    props.insert(QStringLiteral("Metadata"), meta);
    return props;
}

} // namespace

#if !PHOSPHOR_MPRIS_BENCH_ASAN
void* operator new(std::size_t size)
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

void* operator new(std::size_t size, std::align_val_t alignment)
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

void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class MprisBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QLoggingCategory::setFilterRules(QStringLiteral("phosphor.service.mpris.*.debug=false"));
    }
    void benchmarkPlayerChurnWithModel();
    void benchmarkPropertyAndMetadataUpdates();
    void benchmarkModelRoleReads();
    void benchmarkSeekUpdates();
};

void MprisBenchmark::benchmarkPlayerChurnWithModel()
{
    MprisHost host;
    MprisPlayerModel model;
    model.setHost(&host);

    std::vector<QString> services;
    std::vector<QString> owners;
    services.reserve(kPlayerCount);
    owners.reserve(kPlayerCount);
    for (int i = 0; i < kPlayerCount; ++i) {
        services.push_back(QStringLiteral("org.mpris.MediaPlayer2.bench%1").arg(i));
        owners.push_back(QStringLiteral(":1.%1").arg(100 + i));
    }

    auto runCycle = [&]() {
        for (int i = 0; i < kPlayerCount; ++i) {
            QMetaObject::invokeMethod(&host, "_q_nameOwnerChanged", Qt::DirectConnection,
                                      Q_ARG(QString, services[static_cast<size_t>(i)]), Q_ARG(QString, QString()),
                                      Q_ARG(QString, owners[static_cast<size_t>(i)]));
        }
        for (int i = 0; i < kPlayerCount; ++i) {
            QMetaObject::invokeMethod(&host, "_q_nameOwnerChanged", Qt::DirectConnection,
                                      Q_ARG(QString, services[static_cast<size_t>(i)]),
                                      Q_ARG(QString, owners[static_cast<size_t>(i)]), Q_ARG(QString, QString()));
        }
    };

    // Warm up and verify the slot dispatch reaches both host and model.
    for (int i = 0; i < kPlayerCount; ++i) {
        QVERIFY(QMetaObject::invokeMethod(&host, "_q_nameOwnerChanged", Qt::DirectConnection,
                                          Q_ARG(QString, services[static_cast<size_t>(i)]), Q_ARG(QString, QString()),
                                          Q_ARG(QString, owners[static_cast<size_t>(i)])));
    }
    QCOMPARE(model.rowCount(), kPlayerCount);
    for (int i = 0; i < kPlayerCount; ++i) {
        QVERIFY(QMetaObject::invokeMethod(&host, "_q_nameOwnerChanged", Qt::DirectConnection,
                                          Q_ARG(QString, services[static_cast<size_t>(i)]),
                                          Q_ARG(QString, owners[static_cast<size_t>(i)]), Q_ARG(QString, QString())));
    }
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(model.rowCount(), 0);

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        runCycle();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("playerChurnWithModel", kPlayerCount, static_cast<long long>(us), allocs);
    }
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    // Use QBENCHMARK_ONCE so rapid churn iterations do not saturate dbus-daemon's
    // per-connection pending-reply limit before the event loop drains replies.
    QBENCHMARK_ONCE {
        runCycle();
    }
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(model.rowCount(), 0);
}

void MprisBenchmark::benchmarkPropertyAndMetadataUpdates()
{
    MprisHost host;
    MprisPlayerModel model;
    model.setHost(&host);

    for (int i = 0; i < kPlayerCount; ++i) {
        QMetaObject::invokeMethod(&host, "_q_nameOwnerChanged", Qt::DirectConnection,
                                  Q_ARG(QString, QStringLiteral("org.mpris.MediaPlayer2.upd%1").arg(i)),
                                  Q_ARG(QString, QString()), Q_ARG(QString, QStringLiteral(":1.%1").arg(200 + i)));
    }
    QCOMPARE(host.playerCount(), kPlayerCount);

    const QList<MprisPlayer*> players = host.players();
    const QString rootIface = QStringLiteral("org.mpris.MediaPlayer2");
    const QString playerIface = QStringLiteral("org.mpris.MediaPlayer2.Player");
    const QStringList emptyInvalidated;

    std::vector<QVariantMap> rootBatch;
    std::vector<QVariantMap> playerBatch;
    rootBatch.reserve(kPlayerCount);
    playerBatch.reserve(kPlayerCount * kUpdateRounds);
    for (int i = 0; i < kPlayerCount; ++i)
        rootBatch.push_back(makeRootProps(i));
    for (int r = 0; r < kUpdateRounds; ++r) {
        for (int i = 0; i < kPlayerCount; ++i)
            playerBatch.push_back(makePlayerProps(i, r));
    }

    auto runUpdates = [&]() {
        for (int i = 0; i < kPlayerCount; ++i) {
            QMetaObject::invokeMethod(players.at(i), "_q_onPropertiesChanged", Qt::DirectConnection,
                                      Q_ARG(QString, rootIface), Q_ARG(QVariantMap, rootBatch[static_cast<size_t>(i)]),
                                      Q_ARG(QStringList, emptyInvalidated));
        }
        for (int r = 0; r < kUpdateRounds; ++r) {
            for (int i = 0; i < kPlayerCount; ++i) {
                const size_t idx = static_cast<size_t>(r * kPlayerCount + i);
                QMetaObject::invokeMethod(players.at(i), "_q_onPropertiesChanged", Qt::DirectConnection,
                                          Q_ARG(QString, playerIface), Q_ARG(QVariantMap, playerBatch[idx]),
                                          Q_ARG(QStringList, emptyInvalidated));
            }
        }
    };

    runUpdates();

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        runUpdates();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("propertyAndMetadataUpdates", kPlayerCount * kUpdateRounds, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        runUpdates();
    }
    QVERIFY(!players.at(0)->trackTitle().isEmpty());
}

void MprisBenchmark::benchmarkModelRoleReads()
{
    MprisHost host;
    MprisPlayerModel model;
    model.setHost(&host);

    const QString rootIface = QStringLiteral("org.mpris.MediaPlayer2");
    const QString playerIface = QStringLiteral("org.mpris.MediaPlayer2.Player");
    const QStringList emptyInvalidated;

    for (int i = 0; i < kPlayerCount; ++i) {
        QVERIFY(QMetaObject::invokeMethod(&host, "_q_nameOwnerChanged", Qt::DirectConnection,
                                          Q_ARG(QString, QStringLiteral("org.mpris.MediaPlayer2.read%1").arg(i)),
                                          Q_ARG(QString, QString()),
                                          Q_ARG(QString, QStringLiteral(":1.%1").arg(300 + i))));
        MprisPlayer* p = host.playerAt(i);
        QVERIFY(p != nullptr);
        QVERIFY(QMetaObject::invokeMethod(p, "_q_onPropertiesChanged", Qt::DirectConnection, Q_ARG(QString, rootIface),
                                          Q_ARG(QVariantMap, makeRootProps(i)), Q_ARG(QStringList, emptyInvalidated)));
        QVERIFY(QMetaObject::invokeMethod(p, "_q_onPropertiesChanged", Qt::DirectConnection,
                                          Q_ARG(QString, playerIface), Q_ARG(QVariantMap, makePlayerProps(i, 0)),
                                          Q_ARG(QStringList, emptyInvalidated)));
    }
    QCOMPARE(model.rowCount(), kPlayerCount);
    QVERIFY(!model.data(model.index(0), MprisPlayerModel::TrackTitleRole).toString().isEmpty());

    std::size_t sink = 0;
    auto readAll = [&]() {
        sink += static_cast<std::size_t>(model.roleNames().size());
        for (int row = 0; row < kPlayerCount; ++row) {
            const QModelIndex idx = model.index(row);
            sink += static_cast<std::size_t>(model.data(idx, MprisPlayerModel::IdentityRole).toString().size());
            sink += static_cast<std::size_t>(model.data(idx, MprisPlayerModel::PlaybackStateRole).toInt());
            sink += static_cast<std::size_t>(model.data(idx, MprisPlayerModel::TrackTitleRole).toString().size());
            sink += static_cast<std::size_t>(model.data(idx, MprisPlayerModel::TrackArtistRole).toString().size());
            sink += static_cast<std::size_t>(model.data(idx, MprisPlayerModel::ArtUrlRole).toString().size());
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
        logBench("modelRoleReads", kPlayerCount * 50, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        for (int r = 0; r < 10; ++r)
            readAll();
    }
    QVERIFY(sink > 0);
}

void MprisBenchmark::benchmarkSeekUpdates()
{
    MprisHost host;
    for (int i = 0; i < kPlayerCount; ++i) {
        QVERIFY(QMetaObject::invokeMethod(&host, "_q_nameOwnerChanged", Qt::DirectConnection,
                                          Q_ARG(QString, QStringLiteral("org.mpris.MediaPlayer2.seek%1").arg(i)),
                                          Q_ARG(QString, QString()),
                                          Q_ARG(QString, QStringLiteral(":1.%1").arg(400 + i))));
    }
    const QList<MprisPlayer*> players = host.players();
    QCOMPARE(players.size(), kPlayerCount);

    auto runSeeks = [&]() {
        for (int r = 0; r < kUpdateRounds; ++r) {
            const qlonglong pos = 1000000LL * (r + 1);
            for (int i = 0; i < kPlayerCount; ++i) {
                QMetaObject::invokeMethod(players.at(i), "_q_onSeeked", Qt::DirectConnection, Q_ARG(qlonglong, pos));
            }
        }
    };

    runSeeks();

    {
        AllocScope allocs;
        const auto t0 = std::chrono::steady_clock::now();
        runSeeks();
        const auto t1 = std::chrono::steady_clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
        logBench("seekUpdates", kPlayerCount * kUpdateRounds, static_cast<long long>(us), allocs);
    }

    QBENCHMARK {
        runSeeks();
    }
    QVERIFY(players.at(0)->position() > 0.0);
}

QTEST_GUILESS_MAIN(MprisBenchmark)
#include "test_mpris_benchmark.moc"
