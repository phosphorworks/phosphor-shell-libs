// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePipeWire/PipeWireConnection.h>
#include <PhosphorServicePipeWire/PipeWireHost.h>
#include <PhosphorServicePipeWire/PipeWireStore.h>
#include <PhosphorServicePipeWire/PwNode.h>
#include <PhosphorServicePipeWire/PwNodeModel.h>

#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <memory_resource>
#include <new>
#include <optional>

using namespace PhosphorServicePipeWire;

#if defined(__SANITIZE_ADDRESS__)
#define PW_STORE_TEST_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PW_STORE_TEST_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(PW_STORE_TEST_UNDER_ASAN)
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

void stopProcess(QProcess& process)
{
    if (process.state() == QProcess::NotRunning) {
        return;
    }
    process.terminate();
    if (!process.waitForFinished(3000)) {
        process.kill();
        process.waitForFinished();
    }
}

} // namespace

#if !defined(PW_STORE_TEST_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define PW_STORE_TEST_NOINLINE __attribute__((noinline))
#else
#define PW_STORE_TEST_NOINLINE
#endif

PW_STORE_TEST_NOINLINE void* operator new(std::size_t size)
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

PW_STORE_TEST_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

PW_STORE_TEST_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = static_cast<std::size_t>(alignment);
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

PW_STORE_TEST_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return ::operator new(size, alignment);
}

void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestPipeWireStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void mediaClassConversionAndBits()
    {
        QCOMPARE(mediaClassFromString(QStringLiteral("Audio/Sink")), PwMediaClass::AudioSink);
        QCOMPARE(mediaClassFromString(QStringLiteral("Audio/Source")), PwMediaClass::AudioSource);
        QCOMPARE(mediaClassFromString(QStringLiteral("Audio/Source/Virtual")), PwMediaClass::AudioSource);
        QCOMPARE(mediaClassFromString(QStringLiteral("Stream/Output/Audio")), PwMediaClass::StreamOutputAudio);
        QCOMPARE(mediaClassFromString(QStringLiteral("Stream/Input/Audio")), PwMediaClass::StreamInputAudio);
        QCOMPARE(mediaClassFromString(QStringLiteral("Video/Source")), PwMediaClass::Unknown);
        QCOMPARE(mediaClassFromString(QString()), PwMediaClass::Unknown);

        QCOMPARE(mediaClassFromUtf8("Audio/Sink"), PwMediaClass::AudioSink);
        QCOMPARE(mediaClassFromUtf8("Audio/Source"), PwMediaClass::AudioSource);
        QCOMPARE(mediaClassFromUtf8("Audio/Source/Virtual"), PwMediaClass::AudioSource);
        QCOMPARE(mediaClassFromUtf8("Stream/Output/Audio"), PwMediaClass::StreamOutputAudio);
        QCOMPARE(mediaClassFromUtf8("Stream/Input/Audio"), PwMediaClass::StreamInputAudio);
        QCOMPARE(mediaClassFromUtf8("Video/Source"), PwMediaClass::Unknown);
        QCOMPARE(mediaClassFromUtf8(nullptr), PwMediaClass::Unknown);

        QCOMPARE(mediaClassToString(PwMediaClass::AudioSink), QStringLiteral("Audio/Sink"));
        QCOMPARE(mediaClassToString(PwMediaClass::AudioSource), QStringLiteral("Audio/Source"));
        QCOMPARE(mediaClassToString(PwMediaClass::StreamOutputAudio), QStringLiteral("Stream/Output/Audio"));
        QCOMPARE(mediaClassToString(PwMediaClass::StreamInputAudio), QStringLiteral("Stream/Input/Audio"));
        QCOMPARE(mediaClassToString(PwMediaClass::Unknown), QString());

        QVERIFY(isAudioMediaClass(PwMediaClass::AudioSink));
        QVERIFY(!isAudioMediaClass(PwMediaClass::Unknown));
        QVERIFY(isDefaultableEndpointClass(PwMediaClass::AudioSink));
        QVERIFY(isDefaultableEndpointClass(PwMediaClass::AudioSource));
        QVERIFY(!isDefaultableEndpointClass(PwMediaClass::StreamOutputAudio));
        QVERIFY(!isDefaultableEndpointClass(PwMediaClass::StreamInputAudio));
        QVERIFY(!isDefaultableEndpointClass(PwMediaClass::Unknown));
        QCOMPARE(mediaClassBit(PwMediaClass::AudioSink), kMediaClassAudioSink);
        QCOMPARE(mediaClassBit(PwMediaClass::Unknown), kMediaClassNone);
    }

    void generationalSlotLifecycleAndCompaction()
    {
        PipeWireStore store;
        const PwNodeHandle h1 = store.addNode(10, QStringLiteral("Audio/Sink"));
        const PwNodeHandle h2 = store.addNode(20, QStringLiteral("Audio/Source"));
        const PwNodeHandle h3 = store.addNode(30, QStringLiteral("Stream/Output/Audio"));
        QVERIFY(h1.isValid());
        QVERIFY(h2.isValid());
        QVERIFY(h3.isValid());
        QCOMPARE(store.count(), std::size_t(3));

        // Duplicate PipeWire id must be rejected.
        QVERIFY(!store.addNode(10, QStringLiteral("Audio/Sink")).isValid());
        QCOMPARE(store.count(), std::size_t(3));

        // Remove middle handle to exercise swap-and-pop compaction.
        QVERIFY(store.removeNode(h2));
        QVERIFY(!store.contains(h2));
        QCOMPARE(store.hot(h2), nullptr);
        QCOMPARE(store.cold(h2), nullptr);
        QVERIFY(!store.removeNode(h2));
        QCOMPARE(store.findByPwId(20), PwNodeHandle{});
        QCOMPARE(store.count(), std::size_t(2));

        // Remaining handles remain addressable and intact.
        QVERIFY(store.contains(h1));
        QVERIFY(store.contains(h3));
        QCOMPARE(store.findByPwId(10), h1);
        QCOMPARE(store.findByPwId(30), h3);
        QCOMPARE(store.hot(h3)->pwId, 30u);

        // Reusing freed slot bumps generation so stale handle cannot alias it.
        const PwNodeHandle h4 = store.addNode(40, QStringLiteral("Audio/Source"));
        QVERIFY(h4.isValid());
        QCOMPARE(h4.index, h2.index);
        QVERIFY(h4.generation != h2.generation);
        QVERIFY(!store.contains(h2));
        QCOMPARE(store.updateRunning(h2, true), PwNodeChangeNone);
        QVERIFY(store.contains(h4));
        QCOMPARE(store.hot(h4)->pwId, 40u);
    }

    void infoPropsAndTargetPrecedence()
    {
        PipeWireStore store;
        // Pending target arrives before node exists.
        PwNodeHandle preHandle{};
        QCOMPARE(store.setPendingOrLiveTarget(55, QStringLiteral("sink_a"), true, &preHandle), PwNodeChangeNone);
        QVERIFY(!preHandle.isValid());

        const PwNodeHandle h = store.addNode(55, QStringLiteral("Stream/Output/Audio"));
        QVERIFY(h.isValid());

        QHash<QString, QString> props;
        props.insert(QStringLiteral("node.name"), QStringLiteral("player_node"));
        props.insert(QStringLiteral("device.description"), QStringLiteral("Fallback Desc"));
        props.insert(QStringLiteral("media.name"), QStringLiteral("Song 1"));
        props.insert(QStringLiteral("application.name"), QStringLiteral("Music"));
        props.insert(QStringLiteral("device.icon-name"), QStringLiteral("audio-card"));
        props.insert(QStringLiteral("object.serial"), QStringLiteral("501"));
        props.insert(QStringLiteral("target.object"), QStringLiteral("prop_target"));
        props.insert(QStringLiteral("node.dont-move"), QStringLiteral("true"));

        const PwNodeChangeMask mask1 = store.updateInfo(h, props);
        QVERIFY((mask1 & PwNodeChangeInfo) != 0);
        QVERIFY((mask1 & PwNodeChangeDisplay) != 0);
        QVERIFY((mask1 & PwNodeChangeDefaultKey) != 0);

        const PwNodeHot* hot = store.hot(h);
        const PwNodeCold* cold = store.cold(h);
        QVERIFY(hot && cold);
        QCOMPARE(cold->name, QStringLiteral("player_node"));
        QCOMPARE(cold->description, QStringLiteral("Fallback Desc"));
        QCOMPARE(cold->displayName, QStringLiteral("Fallback Desc"));
        QCOMPARE(cold->mediaName, QStringLiteral("Song 1"));
        QCOMPARE(cold->applicationName, QStringLiteral("Music"));
        QCOMPARE(cold->iconName, QStringLiteral("audio-card"));
        QCOMPARE(cold->serial, QStringLiteral("501"));
        QCOMPARE(cold->effectiveTarget, QStringLiteral("prop_target"));
        QVERIFY(!hot->canMove());

        // Idempotent update returns PwNodeChangeNone.
        QCOMPARE(store.updateInfo(h, props), PwNodeChangeNone);

        // Apply pending target override.
        QString pending;
        QVERIFY(store.takePendingTarget(55, pending));
        QCOMPARE(pending, QStringLiteral("sink_a"));
        QCOMPARE(store.updateTarget(h, pending, true), PwNodeChangeInfo);
        QCOMPARE(store.cold(h)->effectiveTarget, QStringLiteral("sink_a"));
        QVERIFY(store.hot(h)->hasTarget());

        // Changing only media.name does not set Display or DefaultKey flags.
        props.insert(QStringLiteral("media.name"), QStringLiteral("Song 2"));
        props.insert(QStringLiteral("application.icon-name"), QStringLiteral("audio-headphones"));
        props.remove(QStringLiteral("node.dont-move"));
        const PwNodeChangeMask mask2 = store.updateInfo(h, props);
        QCOMPARE(mask2, PwNodeChangeInfo);
        QCOMPARE(store.cold(h)->iconName, QStringLiteral("audio-headphones"));
        QVERIFY(store.hot(h)->canMove());
        QCOMPARE(store.cold(h)->effectiveTarget, QStringLiteral("sink_a"));

        // Clearing all targets reverts effectiveTarget to target.object.
        std::array<std::byte, 256> buf;
        std::pmr::monotonic_buffer_resource pool(buf.data(), buf.size());
        std::pmr::vector<PwNodeHandle> changed(&pool);
        store.clearAllTargets(changed);
        QCOMPARE(changed.size(), std::size_t(1));
        QCOMPARE(changed.front(), h);
        QVERIFY(!store.hot(h)->hasTarget());
        QCOMPARE(store.cold(h)->effectiveTarget, QStringLiteral("prop_target"));

        // Props update and idempotency.
        QCOMPARE(store.updateProps(h, 2, {0.25, 0.5}, true), PwNodeChangeProps);
        QCOMPARE(store.hot(h)->channelCount, 2u);
        QVERIFY(store.hot(h)->muted());
        QCOMPARE(store.cold(h)->volumes, (QList<qreal>{0.25, 0.5}));
        QCOMPARE(store.updateProps(h, 2, {0.25, 0.5}, true), PwNodeChangeNone);

        // A volume of 0 has no balance, so the last one stays.
        QCOMPARE(store.cold(h)->balance, (QList<qreal>{0.25, 0.5}));
        QCOMPARE(store.updateProps(h, 2, {0, 0}, true), PwNodeChangeProps);
        QCOMPARE(store.cold(h)->balance, (QList<qreal>{0.25, 0.5}));
        QCOMPARE(store.updateProps(h, 2, {0, 0.5}, true), PwNodeChangeProps);
        QCOMPARE(store.cold(h)->balance, (QList<qreal>{0, 0.5}));
    }

    void defaultResolutionAndQueries()
    {
        PipeWireStore store;
        const PwNodeHandle sinkHigh = store.addNode(90, QStringLiteral("Audio/Sink"));
        const PwNodeHandle sinkLow = store.addNode(12, QStringLiteral("Audio/Sink"));
        const PwNodeHandle source = store.addNode(15, QStringLiteral("Audio/Source"));
        const PwNodeHandle stream = store.addNode(1, QStringLiteral("Stream/Output/Audio"));
        const PwNodeHandle custom = store.addNode(77, QStringLiteral("Audio/Duplex"));

        QHash<QString, QString> dupProps;
        dupProps.insert(QStringLiteral("node.name"), QStringLiteral("shared_name"));
        dupProps.insert(QStringLiteral("object.serial"), QStringLiteral("900"));
        (void)store.updateInfo(sinkHigh, dupProps);
        dupProps.insert(QStringLiteral("object.serial"), QStringLiteral("120"));
        (void)store.updateInfo(sinkLow, dupProps);
        (void)store.updateInfo(source, dupProps);
        (void)store.updateInfo(stream, dupProps);

        // Empty default name never resolves.
        QVERIFY(!store.resolveDefaultSink().isValid());
        QVERIFY(!store.resolveDefaultSource().isValid());

        QVERIFY(store.setDefaultSinkName(QStringLiteral("shared_name")));
        QVERIFY(!store.setDefaultSinkName(QStringLiteral("shared_name")));
        QVERIFY(store.setDefaultSourceName(QStringLiteral("shared_name")));

        // Lowest pwId wins among sinks. Streams never match.
        QCOMPARE(store.resolveDefaultSink(), sinkLow);
        QCOMPARE(store.resolveDefaultSource(), source);

        // Sink serial lookup finds sink serial and ignores non-sinks.
        const PwNodeHandle uniqueSource = store.addNode(16, QStringLiteral("Audio/Source"));
        QHash<QString, QString> uniqueSourceProps;
        uniqueSourceProps.insert(QStringLiteral("node.name"), QStringLiteral("only_source"));
        uniqueSourceProps.insert(QStringLiteral("object.serial"), QStringLiteral("160"));
        (void)store.updateInfo(uniqueSource, uniqueSourceProps);
        QVERIFY(!store.findSinkSerialByName(QStringLiteral("shared_name")).isEmpty());
        QVERIFY(store.findSinkSerialByName(QStringLiteral("only_source")).isEmpty());
        QVERIFY(store.findSinkSerialByName(QStringLiteral("missing")).isEmpty());

        std::array<std::byte, 256> buf;
        std::pmr::monotonic_buffer_resource pool(buf.data(), buf.size());
        std::pmr::vector<PwNodeHandle> out(&pool);
        const std::array<QString, 1> customFilter = {QStringLiteral("Audio/Duplex")};
        store.queryByMediaClasses(kMediaClassAudioSink, customFilter, out);
        QCOMPARE(out.size(), std::size_t(3));
        QVERIFY(std::find(out.begin(), out.end(), sinkHigh) != out.end());
        QVERIFY(std::find(out.begin(), out.end(), sinkLow) != out.end());
        QVERIFY(std::find(out.begin(), out.end(), custom) != out.end());
    }

    void zeroAllocSteadyStateQueries()
    {
#if defined(PW_STORE_TEST_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        PipeWireStore store;

        // Cross-DSO positive baseline: adding nodes inside libPhosphorServicePipeWire allocates.
        const QString sinkClass = QStringLiteral("Audio/Sink");
        const QString sourceClass = QStringLiteral("Audio/Source");
        {
            AllocCounterScope baseline;
            for (quint32 i = 1; i <= 32; ++i) {
                const PwNodeHandle h = store.addNode(i, (i % 2 == 0) ? sinkClass : sourceClass);
                if (!h.isValid()) {
                    baseline.finish();
                    QFAIL("Unexpected invalid handle during baseline");
                }
            }
            baseline.finish();
            QVERIFY2(baseline.count > 0, "Cross-DSO allocation counter did not observe library heap allocations");
        }
        for (quint32 i = 1; i <= 32; ++i) {
            const PwNodeHandle h = store.findByPwId(i);
            QHash<QString, QString> p;
            p.insert(QStringLiteral("node.name"), QStringLiteral("node_%1").arg(i));
            p.insert(QStringLiteral("object.serial"), QStringLiteral("%1").arg(1000 + i));
            (void)store.updateInfo(h, std::move(p));
        }

        (void)store.setDefaultSinkName(QStringLiteral("node_16"));
        (void)store.setDefaultSourceName(QStringLiteral("node_15"));

        std::array<std::byte, 1024> stackBuf;
        std::pmr::monotonic_buffer_resource pool(stackBuf.data(), stackBuf.size());
        std::pmr::vector<PwNodeHandle> out(&pool);
        out.reserve(32);

        const QString sinkLiteral = QStringLiteral("Audio/Sink");
        const PwNodeHandle expectedSink = store.findByPwId(16);
        const PwNodeHandle expectedSource = store.findByPwId(15);

        AllocCounterScope steady;
        for (int round = 0; round < 200; ++round) {
            out.clear();
            store.queryByMediaClasses(kMediaClassAudioSink | kMediaClassAudioSource, {}, out);
            const PwNodeHandle s = store.resolveDefaultSink();
            const PwNodeHandle src = store.resolveDefaultSource();
            const PwNodeHandle byId = store.findByPwId(16);
            const PwNodeHot* h = store.hot(byId);
            const PwNodeCold* c = store.cold(byId);
            const PwMediaClass parsedA = mediaClassFromString(sinkLiteral);
            const PwMediaClass parsedB = mediaClassFromUtf8("Audio/Sink");
            if (s != expectedSink || src != expectedSource || !h || !c || parsedA != PwMediaClass::AudioSink
                || parsedB != PwMediaClass::AudioSink || out.size() != 32) {
                steady.finish();
                QFAIL("Steady-state query mismatch");
            }
        }
        steady.finish();
        QCOMPARE(steady.count, uint64_t(0));
#endif
    }

    void modelTesterAndReentrancyOnLiveServer()
    {
        for (const char* executable : {"pipewire", "wireplumber", "pw-cli"}) {
            if (QStandardPaths::findExecutable(QString::fromLatin1(executable)).isEmpty()) {
                QSKIP("Live model reentrancy test requires pipewire, wireplumber, and pw-cli");
            }
        }
        QTemporaryDir sandbox;
        QVERIFY(sandbox.isValid());
        const QString config = sandbox.path() + QStringLiteral("/config");
        QVERIFY(QDir().mkpath(config));

        auto captureEnv = [](const char* key) -> std::optional<QByteArray> {
            return qEnvironmentVariableIsSet(key) ? std::optional<QByteArray>(qgetenv(key)) : std::nullopt;
        };
        const auto prevRuntime = captureEnv("PIPEWIRE_RUNTIME_DIR");
        const auto prevRemote = captureEnv("PIPEWIRE_REMOTE");
        const auto prevConfig = captureEnv("XDG_CONFIG_HOME");
        const auto prevState = captureEnv("XDG_STATE_HOME");
        const auto prevPwConfigDir = captureEnv("PIPEWIRE_CONFIG_DIR");
        const auto prevPwConfigName = captureEnv("PIPEWIRE_CONFIG_NAME");
        auto restoreEnv = qScopeGuard([&]() {
            auto restore = [](const char* key, const std::optional<QByteArray>& val) {
                if (val.has_value()) {
                    qputenv(key, *val);
                } else {
                    qunsetenv(key);
                }
            };
            restore("PIPEWIRE_RUNTIME_DIR", prevRuntime);
            restore("PIPEWIRE_REMOTE", prevRemote);
            restore("XDG_CONFIG_HOME", prevConfig);
            restore("XDG_STATE_HOME", prevState);
            restore("PIPEWIRE_CONFIG_DIR", prevPwConfigDir);
            restore("PIPEWIRE_CONFIG_NAME", prevPwConfigName);
        });

        qputenv("PIPEWIRE_RUNTIME_DIR", sandbox.path().toUtf8());
        qputenv("PIPEWIRE_REMOTE", "pipewire-0");
        qputenv("XDG_CONFIG_HOME", config.toUtf8());
        qputenv("XDG_STATE_HOME", (sandbox.path() + QStringLiteral("/state")).toUtf8());
        qunsetenv("PIPEWIRE_CONFIG_DIR");
        qunsetenv("PIPEWIRE_CONFIG_NAME");

        QProcess server;
        QProcess policy;
        auto cleanupProcs = qScopeGuard([&]() {
            stopProcess(policy);
            stopProcess(server);
        });

        server.start(QStringLiteral("pipewire"));
        QVERIFY(server.waitForStarted(5000));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(sandbox.path() + QStringLiteral("/pipewire-0")), 5000);

        policy.start(QStringLiteral("wireplumber"), {QStringLiteral("--profile=policy")});
        QVERIFY(policy.waitForStarted(5000));

        auto createNode = [](const QString& props, QString& errOut) -> bool {
            QProcess cli;
            cli.start(QStringLiteral("pw-cli"), {QStringLiteral("create-node"), QStringLiteral("adapter"), props});
            if (!cli.waitForFinished(5000)) {
                errOut = QStringLiteral("pw-cli timed out");
                return false;
            }
            if (cli.exitCode() != 0) {
                errOut = QString::fromUtf8(cli.readAllStandardError());
                return false;
            }
            return true;
        };
        QString errMsg;
        QVERIFY2(createNode(QStringLiteral("{ factory.name=support.null-audio-sink node.name=reent_sink_1 "
                                           "media.class=Audio/Sink audio.position=[FL FR] object.linger=true }"),
                            errMsg),
                 qPrintable(errMsg));
        QVERIFY2(
            createNode(QStringLiteral("{ factory.name=support.null-audio-sink node.name=reent_src_1 "
                                      "media.class=Audio/Source/Virtual audio.position=[MONO] object.linger=true }"),
                       errMsg),
            qPrintable(errMsg));

        auto connA = std::make_unique<PipeWireConnection>();
        auto connB = std::make_unique<PipeWireConnection>();
        connA->connectToDaemon();
        connB->connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(connA->isConnected() && connB->isConnected(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(connA->store().count() >= 2 && connB->store().count() >= 2, 5000);

        PwSinkModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);

        // 1. Reentrant setConnection + setMediaClasses inside rowsAboutToBeInserted with no duplicate notifies.
        QSignalSpy reentConnSpy(&model, &PwNodeModel::connectionChanged);
        QSignalSpy reentClassesSpy(&model, &PwNodeModel::mediaClassesChanged);
        bool swapped = false;
        QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeInserted, &model, [&]() {
            if (!swapped) {
                swapped = true;
                model.setConnection(connB.get());
                model.setMediaClasses({QStringLiteral("Audio/Source")});
            }
        });
        model.setConnection(connA.get());
        QVERIFY(swapped);
        QCOMPARE(model.connection(), connB.get());
        QCOMPARE(model.mediaClasses(), QStringList{QStringLiteral("Audio/Source")});
        QVERIFY(model.rowCount() >= 1);
        QCOMPARE(reentConnSpy.count(), 1);
        QCOMPARE(reentClassesSpy.count(), 1);

        // 2. rowsAboutToBeRemoved during setConnection(connA) reads connB's old node, not connA's.
        PwNode* const expectedOldFirst = model.firstNode();
        QVERIFY(expectedOldFirst != nullptr);
        const quint32 expectedOldId = expectedOldFirst->id();
        bool checkedRemoveSwap = false;
        PwNode* observedOldFirst = nullptr;
        quint32 observedOldId = 0;
        const auto swapCheckConn = QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved, &model, [&]() {
            if (!checkedRemoveSwap) {
                checkedRemoveSwap = true;
                observedOldFirst = model.firstNode();
                observedOldId = model.data(model.index(0, 0), PwNodeModel::IdRole).toUInt();
            }
        });
        model.setConnection(connA.get());
        QObject::disconnect(swapCheckConn);
        QVERIFY(checkedRemoveSwap);
        QCOMPARE(observedOldFirst, expectedOldFirst);
        QCOMPARE(observedOldId, expectedOldId);

        // 3. onNodeChanged during rowsInserted queues and flushes dataChanged after the transaction.
        PwSinkModel queuedChangeModel;
        QAbstractItemModelTester queuedTester(&queuedChangeModel,
                                              QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy queuedDataSpy(&queuedChangeModel, &QAbstractItemModel::dataChanged);
        bool mutatedDuringInsert = false;
        QObject::connect(&queuedChangeModel, &QAbstractItemModel::rowsInserted, &queuedChangeModel, [&]() {
            if (!mutatedDuringInsert && queuedChangeModel.firstNode()) {
                mutatedDuringInsert = true;
                queuedChangeModel.firstNode()->applyProps(2, {0.33, 0.33}, true);
            }
        });
        queuedChangeModel.setConnection(connA.get());
        QVERIFY(mutatedDuringInsert);
        QVERIFY(queuedDataSpy.count() >= 1);
        queuedChangeModel.setConnection(nullptr);

        // 4. Sibling model destroyed from model1::connectionChanged during connection teardown must not UAF.
        auto siblingConn = std::make_unique<PipeWireConnection>();
        siblingConn->connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(siblingConn->isConnected() && siblingConn->store().count() >= 2, 5000);
        PwSinkModel model1;
        auto model2 = std::make_unique<PwSourceModel>();
        model1.setConnection(siblingConn.get());
        model2->setConnection(siblingConn.get());
        QObject::connect(&model1, &PwNodeModel::connectionChanged, &model1, [&]() {
            model2.reset();
        });
        siblingConn.reset();
        QCOMPARE(model1.connection(), nullptr);
        QCOMPARE(model1.rowCount(), 0);
        QVERIFY(!model2);

        // 5. Deleting conn from rowsAboutToBeRemoved on a populated model still emits firstNodeChanged once.
        auto oneShotConn = std::make_unique<PipeWireConnection>();
        oneShotConn->connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(oneShotConn->isConnected() && oneShotConn->store().count() >= 2, 5000);
        PwSinkModel dropModel;
        QAbstractItemModelTester dropTester(&dropModel, QAbstractItemModelTester::FailureReportingMode::QtTest);
        dropModel.setConnection(oneShotConn.get());
        QVERIFY(dropModel.rowCount() >= 1);
        QSignalSpy dropFirstSpy(&dropModel, &PwNodeModel::firstNodeChanged);
        bool deletedDuringRemove = false;
        QObject::connect(&dropModel, &QAbstractItemModel::rowsAboutToBeRemoved, &dropModel, [&]() {
            if (!deletedDuringRemove) {
                deletedDuringRemove = true;
                oneShotConn.reset();
            }
        });
        dropModel.setConnection(nullptr);
        QVERIFY(deletedDuringRemove);
        QCOMPARE(dropModel.rowCount(), 0);
        QCOMPARE(dropModel.firstNode(), nullptr);
        QCOMPARE(dropFirstSpy.count(), 1);

        // 6. Queueing setConnection(connB) then destroying conn during rowsAboutToBeInserted switches to connB.
        auto swapLiveConn = std::make_unique<PipeWireConnection>();
        swapLiveConn->connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(swapLiveConn->isConnected() && swapLiveConn->store().count() >= 2, 5000);
        PwSinkModel queueSwapModel;
        QAbstractItemModelTester queueSwapTester(&queueSwapModel,
                                                 QAbstractItemModelTester::FailureReportingMode::QtTest);
        bool queuedThenDestroyed = false;
        QObject::connect(&queueSwapModel, &QAbstractItemModel::rowsAboutToBeInserted, &queueSwapModel, [&]() {
            if (!queuedThenDestroyed) {
                queuedThenDestroyed = true;
                queueSwapModel.setConnection(connB.get());
                swapLiveConn.reset();
            }
        });
        queueSwapModel.setConnection(swapLiveConn.get());
        QVERIFY(queuedThenDestroyed);
        QCOMPARE(queueSwapModel.connection(), connB.get());
        QVERIFY(queueSwapModel.rowCount() >= 1);
        queueSwapModel.setConnection(nullptr);

        // 7. Destroying PipeWireHost inside defaultSinkChanged must not UAF while resolving defaultSource.
        auto host = std::make_unique<PipeWireHost>();
        QTRY_VERIFY_WITH_TIMEOUT(host->isConnected() && host->defaultSink() != nullptr, 5000);
        bool hostDestroyedInSignal = false;
        QObject::connect(host.get(), &PipeWireHost::defaultSinkChanged, this, [&]() {
            hostDestroyedInSignal = true;
            host.reset();
        });
        host->disconnectFromDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(hostDestroyedInSignal, 5000);
        QVERIFY(!host);

        // 8. External connection destruction while rows are live notifies and clears safely.
        QSignalSpy connSpy(&model, &PwNodeModel::connectionChanged);
        QSignalSpy countSpy(&model, &PwNodeModel::countChanged);
        QSignalSpy firstSpy(&model, &PwNodeModel::firstNodeChanged);
        connA.reset();
        QCOMPARE(model.connection(), nullptr);
        QCOMPARE(model.rowCount(), 0);
        QCOMPARE(model.firstNode(), nullptr);
        QCOMPARE(connSpy.count(), 1);
        QVERIFY(countSpy.count() >= 1);
        QCOMPARE(firstSpy.count(), 1);

        connB.reset();
    }
};

QTEST_GUILESS_MAIN(TestPipeWireStore)
#include "test_pipewirestore.moc"
