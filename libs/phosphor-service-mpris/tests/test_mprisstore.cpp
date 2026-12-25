// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for the QObject-free data-oriented MprisStore. Covers generational
// handles, dense swap-and-pop, bus-owner lookup, property and metadata
// sanitization, coalesced position and art-retry ticks, and zero steady-state
// heap allocations.

#include <PhosphorServiceMpris/MprisStore.h>

#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QTest>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <memory_resource>
#include <new>
#include <vector>

using namespace PhosphorServiceMpris;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_MPRIS_STORE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_MPRIS_STORE_ASAN 1
#else
#define PHOSPHOR_MPRIS_STORE_ASAN 0
#endif
#else
#define PHOSPHOR_MPRIS_STORE_ASAN 0
#endif

namespace {

#if !PHOSPHOR_MPRIS_STORE_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_MPRIS_STORE_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_MPRIS_STORE_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const
    {
#if !PHOSPHOR_MPRIS_STORE_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
};

} // namespace

#if !PHOSPHOR_MPRIS_STORE_ASAN
void* operator new(std::size_t size)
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

void* operator new(std::size_t size, std::align_val_t alignment)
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

class MprisStoreTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalHandlesAndSwapAndPop();
    void serviceValidationAndBusOwnerLookup();
    void rootAndPlayerSanitization();
    void metadataTrackChangeAndArtUrlPolicy();
    void coalescedPositionTicksAndArtRetries();
    void saturatingPositionTicksAndMoveSemantics();
    void steadyStateZeroHeapAllocations();
};

void MprisStoreTest::generationalHandlesAndSwapAndPop()
{
    MprisStore store;
    const MprisPlayerHandle h1 = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.one"), QStringLiteral(":1.1"));
    const MprisPlayerHandle h2 = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.two"), QStringLiteral(":1.2"));
    const MprisPlayerHandle h3 =
        store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.three"), QStringLiteral(":1.3"));
    QVERIFY(h1.isValid());
    QVERIFY(h2.isValid());
    QVERIFY(h3.isValid());
    QCOMPARE(store.count(), 3u);

    // Removing the first entry exercises swap-and-pop of dense arrays.
    QVERIFY(store.removePlayer(h1));
    QVERIFY(!store.isAlive(h1));
    QCOMPARE(store.cold(h1), nullptr);
    QCOMPARE(store.playbackState(h1), std::nullopt);
    QCOMPARE(store.loopState(h1), std::nullopt);
    QCOMPARE(store.positionUs(h1), std::nullopt);
    QCOMPARE(store.lengthUs(h1), std::nullopt);
    QCOMPARE(store.volume(h1), std::nullopt);
    QCOMPARE(store.rate(h1), std::nullopt);
    QCOMPARE(store.capabilities(h1), std::nullopt);
    QVERIFY(!store.removePlayer(h1));

    // Remaining handles stay live and keep discovery order.
    QCOMPARE(store.count(), 2u);
    QCOMPARE(store.handleAtRow(0), h2);
    QCOMPARE(store.handleAtRow(1), h3);
    QCOMPARE(store.cold(h3)->serviceName, QStringLiteral("org.mpris.MediaPlayer2.three"));

    // Reusing the freed slot bumps generation so h1 stays stale.
    const MprisPlayerHandle h4 = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.four"), QStringLiteral(":1.4"));
    QCOMPARE(h4.index, h1.index);
    QVERIFY(h4.generation != h1.generation);
    QVERIFY(!store.isAlive(h1));
    QVERIFY(store.isAlive(h4));
}

void MprisStoreTest::serviceValidationAndBusOwnerLookup()
{
    MprisStore store;
    QVERIFY(!MprisStore::isValidServiceName(QString()));
    QVERIFY(!MprisStore::isValidServiceName(QStringLiteral("org.mpris.MediaPlayer2.")));
    QVERIFY(!MprisStore::isValidServiceName(QStringLiteral("org.example.Player")));
    QVERIFY(MprisStore::isValidServiceName(QStringLiteral("org.mpris.MediaPlayer2.vlc")));

    QVERIFY(!store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.")).isValid());
    const MprisPlayerHandle a = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.a"), QStringLiteral(":1.50"));
    QVERIFY(a.isValid());
    // addPlayer rejects duplicate service names.
    QVERIFY(!store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.a"), QStringLiteral(":1.51")).isValid());

    // Two services sharing one unique bus owner both appear in collectByBusOwner.
    const MprisPlayerHandle b = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.b"));
    QVERIFY(store.setBusOwner(b, QStringLiteral(":1.50")));

    QCOMPARE(store.findByService(QStringLiteral("org.mpris.MediaPlayer2.a")), a);
    QCOMPARE(store.findByService(QStringLiteral("org.mpris.MediaPlayer2.b")), b);
    QVERIFY(!store.findByService(QStringLiteral("org.mpris.MediaPlayer2.missing")).isValid());

    alignas(MprisPlayerHandle) std::array<std::byte, 8 * sizeof(MprisPlayerHandle)> buf{};
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<MprisPlayerHandle> matches(&arena);
    store.collectByBusOwner(QStringLiteral(":1.50"), matches);
    QCOMPARE(matches.size(), std::size_t{2});
}

void MprisStoreTest::rootAndPlayerSanitization()
{
    MprisStore store;
    const MprisPlayerHandle h = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.test"));
    QVERIFY(h.isValid());

    QVariantMap root;
    root.insert(QStringLiteral("Identity"), QString(5000, QLatin1Char('A')));
    root.insert(QStringLiteral("DesktopEntry"), QString(5000, QLatin1Char('B')));
    const MprisChangeFlags rootChanges = store.applyRoot(h, root);
    QCOMPARE(rootChanges, MprisChangeIdentity | MprisChangeDesktopEntry);
    QCOMPARE(store.cold(h)->identity.size(), MprisStore::kMaxStringChars);
    QCOMPARE(store.cold(h)->desktopEntry.size(), MprisStore::kMaxStringChars);
    // Identical replay emits no change flags.
    QCOMPARE(store.applyRoot(h, root), MprisChangeNone);

    QVariantMap props;
    props.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Playing"));
    props.insert(QStringLiteral("Volume"), 5.0);
    props.insert(QStringLiteral("Rate"), 500.0);
    props.insert(QStringLiteral("LoopStatus"), QStringLiteral("Track"));
    props.insert(QStringLiteral("Shuffle"), true);
    props.insert(QStringLiteral("CanPlay"), true);
    props.insert(QStringLiteral("CanControl"), true);
    props.insert(QStringLiteral("Position"), qlonglong(42000000));

    // Partial PropertiesChanged ignores Position.
    const MprisChangeFlags partialChanges = store.applyPlayer(h, props, false);
    QVERIFY((partialChanges & MprisChangePlaybackState) != 0);
    QVERIFY((partialChanges & MprisChangeVolume) != 0);
    QVERIFY((partialChanges & MprisChangeRate) != 0);
    QVERIFY((partialChanges & MprisChangePosition) == 0);
    QCOMPARE(store.volume(h), std::optional<double>{1.0});
    QCOMPARE(store.rate(h), std::optional<double>{MprisStore::kMaxRate});
    QCOMPARE(store.loopState(h), std::optional<MprisLoopState>{MprisLoopState::LoopTrack});
    QCOMPARE(store.positionUs(h), std::optional<int64_t>{0});
    QCOMPARE(store.playingCount(), 1u);

    // GetAll accepts Position.
    const MprisChangeFlags getAllChanges = store.applyPlayer(h, props, true);
    QCOMPARE(getAllChanges, MprisChangePosition);
    QCOMPARE(store.positionUs(h), std::optional<int64_t>{42000000});

    // applyPlayer drops non-finite Volume and Rate.
    QVariantMap nanProps;
    nanProps.insert(QStringLiteral("Volume"), std::numeric_limits<double>::quiet_NaN());
    nanProps.insert(QStringLiteral("Rate"), std::numeric_limits<double>::infinity());
    QCOMPARE(store.applyPlayer(h, nanProps, false), MprisChangeNone);
    QCOMPARE(store.volume(h), std::optional<double>{1.0});
    QCOMPARE(store.rate(h), std::optional<double>{MprisStore::kMaxRate});

    // Optimistic volume rejects NaN and clamps valid values.
    QVERIFY(!store.setOptimisticVolume(h, std::numeric_limits<double>::quiet_NaN()).valid);
    const MprisVolumeUpdate vol = store.setOptimisticVolume(h, -0.5);
    QVERIFY(vol.valid);
    QVERIFY(vol.changed);
    QCOMPARE(vol.clamped, 0.0);
    QCOMPARE(store.volume(h), std::optional<double>{0.0});

    // A partial change keeps the other properties. GetAll has all of them, so
    // what it leaves out is gone, also when it has none.
    constexpr uint16_t optional = MprisCapHasVolume | MprisCapHasShuffle | MprisCapHasLoopStatus | MprisCapShuffle;
    for (const QVariantMap& left :
         {QVariantMap{{QStringLiteral("PlaybackStatus"), QStringLiteral("Playing")}}, QVariantMap{}}) {
        (void)store.applyPlayer(h, props, true);
        QCOMPARE(store.applyPlayer(h, left, false), MprisChangeNone);
        QCOMPARE(*store.capabilities(h) & optional, optional);
        QCOMPARE(store.applyPlayer(h, left, true), MprisChangeVolume | MprisChangeShuffle | MprisChangeLoopState);
        QCOMPARE(*store.capabilities(h) & optional, 0);
        QCOMPARE(store.volume(h), std::optional<double>{0.0});
        QCOMPARE(store.loopState(h), std::optional<MprisLoopState>{MprisLoopState::LoopNone});
    }
}

void MprisStoreTest::metadataTrackChangeAndArtUrlPolicy()
{
    MprisStore store;
    const MprisPlayerHandle h = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.meta"));

    QVariantMap track1;
    track1.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/track/1"))));
    track1.insert(QStringLiteral("xesam:title"), QStringLiteral("First Song"));
    track1.insert(QStringLiteral("xesam:artist"), QStringList{QStringLiteral("Solo Artist")});
    track1.insert(QStringLiteral("xesam:album"), QStringLiteral("Album One"));
    track1.insert(QStringLiteral("mpris:length"), qlonglong(120000000));
    track1.insert(QStringLiteral("mpris:artUrl"), QStringLiteral("https://example.invalid/high.png"));
    QVERIFY(store.applyMetadata(h, track1));
    QCOMPARE(store.cold(h)->trackTitle, QStringLiteral("First Song"));
    QCOMPARE(store.cold(h)->trackArtist, QStringLiteral("Solo Artist"));
    QCOMPARE(store.cold(h)->trackArtUrl, QStringLiteral("https://example.invalid/high.png"));
    QCOMPARE(store.artRetryPendingCount(), 0u);

    // Same trackid keeps the pinned first artUrl and preserves untouched fields.
    QVariantMap track1Flicker;
    track1Flicker.insert(QStringLiteral("mpris:artUrl"), QStringLiteral("https://example.invalid/low.png"));
    QVERIFY(!store.applyMetadata(h, track1Flicker));
    QCOMPARE(store.cold(h)->trackArtUrl, QStringLiteral("https://example.invalid/high.png"));
    QCOMPARE(store.cold(h)->trackTitle, QStringLiteral("First Song"));

    // New trackid clears stale fields before applying new values and rejects disallowed schemes.
    QVariantMap track2;
    track2.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/track/2"))));
    track2.insert(QStringLiteral("xesam:title"), QStringLiteral("Second Song"));
    track2.insert(QStringLiteral("xesam:artist"), QVariantList{QStringLiteral("A"), QStringLiteral("B")});
    track2.insert(QStringLiteral("mpris:artUrl"), QStringLiteral("javascript:alert(1)"));
    QVERIFY(store.applyMetadata(h, track2));
    QCOMPARE(store.cold(h)->trackTitle, QStringLiteral("Second Song"));
    QCOMPARE(store.cold(h)->trackArtist, QStringLiteral("A, B"));
    QCOMPARE(store.cold(h)->trackAlbum, QString());
    QCOMPARE(store.cold(h)->trackArtUrl, QString());
    QCOMPARE(store.lengthUs(h), std::optional<int64_t>{0});
    QVERIFY((*store.capabilities(h) & MprisFlagArtUrlResolved) != 0);

    // Allowed scheme check covers file, http, https and rejects unsafe schemes.
    QVERIFY(MprisStore::isAllowedArtUrl(QStringLiteral("file:///tmp/cover.png")));
    QVERIFY(MprisStore::isAllowedArtUrl(QStringLiteral("http://example.invalid/cover.png")));
    QVERIFY(MprisStore::isAllowedArtUrl(QStringLiteral("https://example.invalid/cover.png")));
    QVERIFY(!MprisStore::isAllowedArtUrl(QStringLiteral("data:image/png;base64,AAAA")));
    QVERIFY(!MprisStore::isAllowedArtUrl(QStringLiteral("ftp://example.invalid/cover.png")));
    QVERIFY(!MprisStore::isAllowedArtUrl(QStringLiteral("/relative/path.png")));
}

void MprisStoreTest::coalescedPositionTicksAndArtRetries()
{
    MprisStore store;
    const MprisPlayerHandle playing = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.play"));
    const MprisPlayerHandle reverse = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.rev"));
    const MprisPlayerHandle paused = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.pause"));

    QVariantMap playProps;
    playProps.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Playing"));
    playProps.insert(QStringLiteral("Rate"), 1.0);
    Q_UNUSED(store.applyPlayer(playing, playProps, false));

    QVariantMap revProps;
    revProps.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Playing"));
    revProps.insert(QStringLiteral("Rate"), -2.0);
    revProps.insert(QStringLiteral("Position"), qlonglong(1000000));
    Q_UNUSED(store.applyPlayer(reverse, revProps, true));

    QVariantMap pauseProps;
    pauseProps.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Paused"));
    Q_UNUSED(store.applyPlayer(paused, pauseProps, false));

    QCOMPARE(store.playingCount(), 2u);

    alignas(MprisPlayerHandle) std::array<std::byte, 16 * sizeof(MprisPlayerHandle)> buf1{};
    alignas(MprisPlayerHandle) std::array<std::byte, 16 * sizeof(MprisPlayerHandle)> buf2{};
    std::pmr::monotonic_buffer_resource arena1(buf1.data(), buf1.size());
    std::pmr::monotonic_buffer_resource arena2(buf2.data(), buf2.size());
    std::pmr::vector<MprisPlayerHandle> changed(&arena1);
    std::pmr::vector<MprisPlayerHandle> resync(&arena2);

    // Tick 1: playing moves 0 -> 1s, reverse floors at 0 (moved 1s -> 0), paused untouched.
    store.tickPositions(changed, resync);
    QCOMPARE(changed.size(), std::size_t{2});
    QCOMPARE(resync.size(), std::size_t{0});
    QCOMPARE(store.positionUs(playing), std::optional<int64_t>{1000000});
    QCOMPARE(store.positionUs(reverse), std::optional<int64_t>{0});

    // Tick 2: reverse stays floored at 0 so only playing reports a position move.
    store.tickPositions(changed, resync);
    QCOMPARE(changed.size(), std::size_t{1});
    QCOMPARE(changed[0], playing);

    // Ticks 3..29 interpolate. Tick 30 triggers drift resync for both playing entries.
    for (int t = 3; t < MprisStore::kPositionResyncTicks; ++t) {
        store.tickPositions(changed, resync);
        QCOMPARE(resync.size(), std::size_t{0});
    }
    store.tickPositions(changed, resync);
    QCOMPARE(resync.size(), std::size_t{2});
    QCOMPARE(changed.size(), std::size_t{0});

    // Art retry schedule fires at 500ms, 1500ms, and 3000ms then completes.
    QCOMPARE(store.artRetryPendingCount(), 3u);
    std::pmr::vector<MprisPlayerHandle> retries(&arena1);

    store.tickArtRetries(500, retries);
    QCOMPARE(retries.size(), std::size_t{3});
    store.finishPlayerRefresh(playing);
    store.finishPlayerRefresh(reverse);
    store.finishPlayerRefresh(paused);

    // At 1000ms no threshold crossed.
    store.tickArtRetries(500, retries);
    QCOMPARE(retries.size(), std::size_t{0});

    // At 1500ms second retry fires.
    store.tickArtRetries(500, retries);
    QCOMPARE(retries.size(), std::size_t{3});
    store.finishPlayerRefresh(playing);
    store.finishPlayerRefresh(reverse);
    store.finishPlayerRefresh(paused);

    // At 3000ms final retry fires and artRetryPendingCount drops to 0.
    store.tickArtRetries(1500, retries);
    QCOMPARE(retries.size(), std::size_t{3});
    QCOMPARE(store.artRetryPendingCount(), 0u);
}

void MprisStoreTest::saturatingPositionTicksAndMoveSemantics()
{
    MprisStore store;
    const MprisPlayerHandle posMax = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.posmax"));
    const MprisPlayerHandle posMin = store.addPlayer(QStringLiteral("org.mpris.MediaPlayer2.posmin"));

    QVariantMap maxProps;
    maxProps.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Playing"));
    maxProps.insert(QStringLiteral("Rate"), 10.0);
    maxProps.insert(QStringLiteral("Position"), qlonglong(std::numeric_limits<int64_t>::max() - 10));
    Q_UNUSED(store.applyPlayer(posMax, maxProps, true));

    QVariantMap minProps;
    minProps.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Playing"));
    minProps.insert(QStringLiteral("Rate"), -10.0);
    minProps.insert(QStringLiteral("Position"), qlonglong(std::numeric_limits<int64_t>::min() + 10));
    Q_UNUSED(store.applyPlayer(posMin, minProps, true));

    alignas(MprisPlayerHandle) std::array<std::byte, 8 * sizeof(MprisPlayerHandle)> buf1{};
    alignas(MprisPlayerHandle) std::array<std::byte, 8 * sizeof(MprisPlayerHandle)> buf2{};
    std::pmr::monotonic_buffer_resource arena1(buf1.data(), buf1.size());
    std::pmr::monotonic_buffer_resource arena2(buf2.data(), buf2.size());
    std::pmr::vector<MprisPlayerHandle> changed(&arena1);
    std::pmr::vector<MprisPlayerHandle> resync(&arena2);

    store.tickPositions(changed, resync);
    QCOMPARE(store.positionUs(posMax), std::optional<int64_t>{std::numeric_limits<int64_t>::max()});
    QCOMPARE(store.positionUs(posMin), std::optional<int64_t>{0});

    // Moving MprisStore zeroes the moved-from store's active counters.
    MprisStore moved(std::move(store));
    QCOMPARE(store.count(), 0u);
    QCOMPARE(store.playingCount(), 0u);
    QCOMPARE(store.artRetryPendingCount(), 0u);
    QCOMPARE(moved.count(), 2u);
    QCOMPARE(moved.playingCount(), 2u);
    QCOMPARE(moved.artRetryPendingCount(), 2u);

    MprisStore assigned;
    assigned = std::move(moved);
    QCOMPARE(moved.playingCount(), 0u);
    QCOMPARE(moved.artRetryPendingCount(), 0u);
    QCOMPARE(assigned.playingCount(), 2u);
}

void MprisStoreTest::steadyStateZeroHeapAllocations()
{
    constexpr uint32_t kPlayers = 32;
    MprisStore store;

    // Positive baseline verifying operator new interposition observes allocations
    // made inside libPhosphorServiceMpris.so.
    {
        AllocCounter reserveAllocs;
        store.reserve(kPlayers);
#if !PHOSPHOR_MPRIS_STORE_ASAN
        QVERIFY(reserveAllocs.count() > std::size_t{0});
#endif
    }

    std::vector<QString> services;
    std::vector<QString> owners;
    services.reserve(kPlayers);
    owners.reserve(kPlayers);
    for (uint32_t i = 0; i < kPlayers; ++i) {
        services.push_back(QStringLiteral("org.mpris.MediaPlayer2.p%1").arg(i));
        owners.push_back(QStringLiteral(":1.%1").arg(i + 1));
    }

    QVariantMap playingProps;
    playingProps.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Playing"));

    // Warm up slots and containers.
    std::vector<MprisPlayerHandle> handles;
    handles.reserve(kPlayers);
    for (uint32_t i = 0; i < kPlayers; ++i) {
        const MprisPlayerHandle h = store.addPlayer(services[i], owners[i]);
        QVERIFY(h.isValid());
        Q_UNUSED(store.applyPlayer(h, playingProps, false));
        handles.push_back(h);
    }

    alignas(MprisPlayerHandle) std::array<std::byte, 64 * sizeof(MprisPlayerHandle)> buf1{};
    alignas(MprisPlayerHandle) std::array<std::byte, 64 * sizeof(MprisPlayerHandle)> buf2{};
    std::pmr::monotonic_buffer_resource arena1(buf1.data(), buf1.size());
    std::pmr::monotonic_buffer_resource arena2(buf2.data(), buf2.size());
    std::pmr::vector<MprisPlayerHandle> outChanged(&arena1);
    std::pmr::vector<MprisPlayerHandle> outResync(&arena2);
    outChanged.reserve(kPlayers);
    outResync.reserve(kPlayers);

    // Steady-state cycle: lookups, position ticks, art retries, seeks, volume, remove + re-add.
    AllocCounter allocs;
    for (int tick = 0; tick < 35; ++tick)
        store.tickPositions(outChanged, outResync);
    store.tickArtRetries(500, outChanged);
    for (uint32_t i = 0; i < kPlayers; ++i) {
        QCOMPARE(store.findByService(services[i]), handles[i]);
        store.collectByBusOwner(owners[i], outChanged);
        QCOMPARE(outChanged.size(), std::size_t{1});
        QVERIFY(store.applyPosition(handles[i], 5000000 + i));
        QVERIFY(store.applySeeked(handles[i], 1000000 + i));
        QVERIFY(store.setOptimisticVolume(handles[i], 0.5).valid);
    }
    for (uint32_t i = 0; i < kPlayers; ++i)
        QVERIFY(store.removePlayer(handles[i]));
    for (uint32_t i = 0; i < kPlayers; ++i)
        QVERIFY(store.addPlayer(services[i], owners[i]).isValid());
    store.clear();
    QVERIFY(store.isEmpty());

#if !PHOSPHOR_MPRIS_STORE_ASAN
    QCOMPARE(allocs.count(), std::size_t{0});
#endif
}

QTEST_GUILESS_MAIN(MprisStoreTest)
#include "test_mprisstore.moc"
