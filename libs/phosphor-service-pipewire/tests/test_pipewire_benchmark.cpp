// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePipeWire/PipeWireConnection.h>
#include <PhosphorServicePipeWire/PipeWireHost.h>
#include <PhosphorServicePipeWire/PwNode.h>
#include <PhosphorServicePipeWire/PwNodeModel.h>

#include <QDir>
#include <QFile>
#include <QHash>
#include <QList>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>
#include <optional>

using namespace PhosphorServicePipeWire;

#if defined(__SANITIZE_ADDRESS__)
#define PW_BENCH_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PW_BENCH_UNDER_ASAN 1
#endif
#endif

namespace {

#if !defined(PW_BENCH_UNDER_ASAN)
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

} // namespace

#if !defined(PW_BENCH_UNDER_ASAN)
#if defined(__GNUC__) && !defined(__clang__)
#define PW_BENCH_NOINLINE __attribute__((noinline))
#else
#define PW_BENCH_NOINLINE
#endif

PW_BENCH_NOINLINE void* operator new(std::size_t size)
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

PW_BENCH_NOINLINE void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

PW_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_trackAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = static_cast<std::size_t>(alignment);
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

PW_BENCH_NOINLINE void* operator new[](std::size_t size, std::align_val_t alignment)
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

namespace {

constexpr int kSinkCount = 16;
constexpr int kSourceCount = 8;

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

class TestPipeWireBenchmark : public QObject
{
    Q_OBJECT

    QTemporaryDir m_sandbox;
    QProcess m_server;
    QProcess m_policy;
    std::unique_ptr<PipeWireHost> m_host;
    QList<QHash<QString, QString>> m_propSetsA;
    QList<QHash<QString, QString>> m_propSetsB;

    struct SavedEnvVar
    {
        const char* name = nullptr;
        std::optional<QByteArray> value;
    };
    QList<SavedEnvVar> m_savedEnv;

    void saveEnv(const char* name)
    {
        if (qEnvironmentVariableIsSet(name)) {
            m_savedEnv.append(SavedEnvVar{name, qgetenv(name)});
        } else {
            m_savedEnv.append(SavedEnvVar{name, std::nullopt});
        }
    }

    void restoreEnv()
    {
        for (const SavedEnvVar& entry : std::as_const(m_savedEnv)) {
            if (entry.value.has_value()) {
                qputenv(entry.name, *entry.value);
            } else {
                qunsetenv(entry.name);
            }
        }
        m_savedEnv.clear();
    }

    bool createNode(const QString& props, QString& errOut)
    {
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
    }

    bool createVirtualNodes(QString& errOut)
    {
        for (int i = 0; i < kSinkCount; ++i) {
            if (!createNode(QStringLiteral("{ factory.name=support.null-audio-sink "
                                           "node.name=bench_sink_%1 node.nick=\"Bench Sink %1\" "
                                           "node.description=\"Benchmark Virtual Sink %1\" "
                                           "media.class=Audio/Sink audio.position=[FL FR] object.linger=true }")
                                .arg(i),
                            errOut)) {
                return false;
            }
        }
        for (int i = 0; i < kSourceCount; ++i) {
            if (!createNode(QStringLiteral("{ factory.name=audiotestsrc "
                                           "node.name=bench_source_%1 node.nick=\"Bench Source %1\" "
                                           "node.description=\"Benchmark Virtual Source %1\" "
                                           "media.class=Audio/Source audio.position=[MONO] object.linger=true }")
                                .arg(i),
                            errOut)) {
                return false;
            }
        }
        return true;
    }

private Q_SLOTS:
    void initTestCase()
    {
        for (const char* executable : {"pipewire", "wireplumber", "pw-cli"}) {
            if (QStandardPaths::findExecutable(QString::fromLatin1(executable)).isEmpty()) {
                QSKIP("PipeWire benchmark requires pipewire, wireplumber, and pw-cli");
            }
        }
        QVERIFY(m_sandbox.isValid());
        const QString config = m_sandbox.path() + QStringLiteral("/config");
        QVERIFY(QDir().mkpath(config + QStringLiteral("/pipewire/pipewire.conf.d")));
        QFile fragment(config + QStringLiteral("/pipewire/pipewire.conf.d/99-bench.conf"));
        QVERIFY(fragment.open(QIODevice::WriteOnly));
        fragment.write("context.spa-libs = { audiotestsrc = audiotestsrc/libspa-audiotestsrc }\n");
        fragment.close();

        saveEnv("PIPEWIRE_RUNTIME_DIR");
        saveEnv("PIPEWIRE_REMOTE");
        saveEnv("XDG_CONFIG_HOME");
        saveEnv("XDG_STATE_HOME");
        saveEnv("PIPEWIRE_CONFIG_DIR");
        saveEnv("PIPEWIRE_CONFIG_NAME");

        qputenv("PIPEWIRE_RUNTIME_DIR", m_sandbox.path().toUtf8());
        qputenv("PIPEWIRE_REMOTE", "pipewire-0");
        qputenv("XDG_CONFIG_HOME", config.toUtf8());
        qputenv("XDG_STATE_HOME", (m_sandbox.path() + QStringLiteral("/state")).toUtf8());
        qunsetenv("PIPEWIRE_CONFIG_DIR");
        qunsetenv("PIPEWIRE_CONFIG_NAME");

        m_server.start(QStringLiteral("pipewire"));
        QVERIFY(m_server.waitForStarted(5000));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(m_sandbox.path() + QStringLiteral("/pipewire-0")), 5000);

        m_policy.start(QStringLiteral("wireplumber"), {QStringLiteral("--profile=policy")});
        QVERIFY(m_policy.waitForStarted(5000));

        QString errMsg;
        QVERIFY2(createVirtualNodes(errMsg), qPrintable(errMsg));

        m_host = std::make_unique<PipeWireHost>();
        QTRY_VERIFY_WITH_TIMEOUT(m_host->isConnected(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(m_host->connection()->nodes().size() >= kSinkCount + kSourceCount, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_host->defaultSinkName().isEmpty(), 5000);

        // Wait until all nodes have populated names.
        QTRY_VERIFY_WITH_TIMEOUT(
            [this]() {
                const auto list = m_host->connection()->nodes();
                if (list.size() < kSinkCount + kSourceCount) {
                    return false;
                }
                for (PwNode* n : list) {
                    if (!n || n->name().isEmpty()) {
                        return false;
                    }
                }
                return true;
            }(),
            5000);

        // Pre-build property hashes for update benchmarks so benchmark loops
        // do not measure test-fixture hash construction.
        const auto nodes = m_host->connection()->nodes();
        m_propSetsA.reserve(nodes.size());
        m_propSetsB.reserve(nodes.size());
        for (int i = 0; i < nodes.size(); ++i) {
            QHash<QString, QString> a = nodes.at(i)->properties();
            a.insert(QStringLiteral("application.name"), QStringLiteral("BenchApp"));
            a.insert(QStringLiteral("application.icon-name"), QStringLiteral("audio-speakers"));
            a.insert(QStringLiteral("media.name"), QStringLiteral("Track A"));
            a.insert(QStringLiteral("node.nick"), QStringLiteral("Nick A %1").arg(i));
            QHash<QString, QString> b = a;
            b.insert(QStringLiteral("media.name"), QStringLiteral("Track B"));
            b.insert(QStringLiteral("node.nick"), QStringLiteral("Nick B %1").arg(i));
            m_propSetsA.append(std::move(a));
            m_propSetsB.append(std::move(b));
        }
    }

    void cleanupTestCase()
    {
        m_host.reset();
        stopProcess(m_policy);
        stopProcess(m_server);
        restoreEnv();
    }

    void nodeModelRoleReads()
    {
        PwNodeModel model;
        model.setMediaClasses({QStringLiteral("Audio/Sink"), QStringLiteral("Audio/Source")});
        model.setConnection(m_host->connection());
        const int rows = model.rowCount();
        QVERIFY(rows >= kSinkCount + kSourceCount);

        static constexpr int kRoles[] = {
            PwNodeModel::NodeRole,         PwNodeModel::IdRole,
            PwNodeModel::NameRole,         PwNodeModel::NickRole,
            PwNodeModel::DescriptionRole,  PwNodeModel::MediaClassRole,
            PwNodeModel::ChannelCountRole, PwNodeModel::VolumesRole,
            PwNodeModel::MutedRole,        Qt::DisplayRole,
        };

        quint64 sink = 0;
        QBENCHMARK {
            for (int r = 0; r < rows; ++r) {
                const QModelIndex idx = model.index(r, 0);
                for (int role : kRoles) {
                    const QVariant v = model.data(idx, role);
                    sink += v.isValid() ? 1u : 0u;
                }
            }
        }
        QVERIFY(sink > 0);
    }

    void nodeModelSteadyStateRoleReadsAllocs()
    {
#if defined(PW_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        PwNodeModel model;
        model.setMediaClasses({QStringLiteral("Audio/Sink"), QStringLiteral("Audio/Source")});
        model.setConnection(m_host->connection());
        const int rows = model.rowCount();
        QVERIFY(rows >= kSinkCount + kSourceCount);

        static constexpr int kRoles[] = {
            PwNodeModel::NodeRole,         PwNodeModel::IdRole,
            PwNodeModel::NameRole,         PwNodeModel::NickRole,
            PwNodeModel::DescriptionRole,  PwNodeModel::MediaClassRole,
            PwNodeModel::ChannelCountRole, PwNodeModel::VolumesRole,
            PwNodeModel::MutedRole,        Qt::DisplayRole,
        };

        // Warm up caches.
        for (int r = 0; r < rows; ++r) {
            const QModelIndex idx = model.index(r, 0);
            for (int role : kRoles) {
                (void)model.data(idx, role);
            }
        }

        quint64 sink = 0;
        AllocScope scope;
        for (int r = 0; r < rows; ++r) {
            const QModelIndex idx = model.index(r, 0);
            for (int role : kRoles) {
                const QVariant v = model.data(idx, role);
                sink += v.isValid() ? 1u : 0u;
            }
        }
        scope.finish();
        QVERIFY(sink > 0);
        qInfo("BENCH nodeModelSteadyStateRoleReads: rows=%d allocs=%llu bytes=%llu", rows,
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
#endif
    }

    void nodePropertyAccessors()
    {
        const auto nodes = m_host->connection()->nodes();
        QVERIFY(nodes.size() >= kSinkCount + kSourceCount);
        QCOMPARE(nodes.size(), m_propSetsA.size());

        // Apply rich properties once so every accessor hits real keys.
        for (int i = 0; i < nodes.size(); ++i) {
            nodes.at(i)->applyInfo(m_propSetsA.at(i));
        }

        quint64 acc = 0;
        QBENCHMARK {
            for (int round = 0; round < 50; ++round) {
                for (PwNode* n : nodes) {
                    acc += static_cast<quint64>(n->name().size());
                    acc += static_cast<quint64>(n->nick().size());
                    acc += static_cast<quint64>(n->description().size());
                    acc += static_cast<quint64>(n->mediaName().size());
                    acc += static_cast<quint64>(n->applicationName().size());
                    acc += static_cast<quint64>(n->iconName().size());
                    acc += static_cast<quint64>(n->serial().size());
                    acc += static_cast<quint64>(n->targetName().size());
                    acc += n->canMove() ? 1u : 0u;
                    acc += n->running() ? 1u : 0u;
                    acc += n->muted() ? 1u : 0u;
                    acc += n->channelCount();
                }
            }
        }
        QVERIFY(acc > 0);
    }

    void nodePropertyAccessorsAllocs()
    {
#if defined(PW_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        const auto nodes = m_host->connection()->nodes();
        QVERIFY(nodes.size() >= kSinkCount + kSourceCount);
        QCOMPARE(nodes.size(), m_propSetsA.size());
        for (int i = 0; i < nodes.size(); ++i) {
            nodes.at(i)->applyInfo(m_propSetsA.at(i));
        }

        quint64 acc = 0;
        AllocScope scope;
        for (int round = 0; round < 10; ++round) {
            for (PwNode* n : nodes) {
                acc += static_cast<quint64>(n->name().size());
                acc += static_cast<quint64>(n->nick().size());
                acc += static_cast<quint64>(n->description().size());
                acc += static_cast<quint64>(n->mediaName().size());
                acc += static_cast<quint64>(n->applicationName().size());
                acc += static_cast<quint64>(n->iconName().size());
                acc += static_cast<quint64>(n->serial().size());
                acc += static_cast<quint64>(n->targetName().size());
                acc += n->canMove() ? 1u : 0u;
                acc += n->running() ? 1u : 0u;
                acc += n->muted() ? 1u : 0u;
                acc += n->channelCount();
            }
        }
        scope.finish();
        QVERIFY(acc > 0);
        qInfo("BENCH nodePropertyAccessorsSteadyState: nodes=%lld allocs=%llu bytes=%llu",
              static_cast<long long>(nodes.size()), static_cast<unsigned long long>(scope.count),
              static_cast<unsigned long long>(scope.bytes));
#endif
    }

    void modelFilterRebuildChurn()
    {
        PwNodeModel model;
        model.setConnection(m_host->connection());
        const QStringList sinkOnly{QStringLiteral("Audio/Sink")};
        const QStringList sourceOnly{QStringLiteral("Audio/Source")};
        const QStringList both{QStringLiteral("Audio/Sink"), QStringLiteral("Audio/Source")};

        int totalRows = 0;
        QBENCHMARK {
            for (int i = 0; i < 10; ++i) {
                model.setMediaClasses(sinkOnly);
                totalRows += model.rowCount();
                model.setMediaClasses(sourceOnly);
                totalRows += model.rowCount();
                model.setMediaClasses(both);
                totalRows += model.rowCount();
            }
        }
        QVERIFY(totalRows > 0);
    }

    void modelFilterRebuildChurnAllocs()
    {
#if defined(PW_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        PwNodeModel model;
        model.setConnection(m_host->connection());
        const QStringList sinkOnly{QStringLiteral("Audio/Sink")};
        const QStringList sourceOnly{QStringLiteral("Audio/Source")};
        const QStringList both{QStringLiteral("Audio/Sink"), QStringLiteral("Audio/Source")};

        // Warm up model vector capacities before measuring steady-state churn.
        model.setMediaClasses(both);
        QVERIFY(model.rowCount() >= kSinkCount + kSourceCount);

        AllocScope scope;
        for (int i = 0; i < 10; ++i) {
            model.setMediaClasses(sinkOnly);
            model.setMediaClasses(sourceOnly);
            model.setMediaClasses(both);
        }
        scope.finish();
        qInfo("BENCH modelFilterRebuildChurn: allocs=%llu bytes=%llu", static_cast<unsigned long long>(scope.count),
              static_cast<unsigned long long>(scope.bytes));
#endif
    }

    void infoAndPropsUpdateBurst()
    {
        PwSinkModel sinkModel;
        sinkModel.setConnection(m_host->connection());
        PwSourceModel sourceModel;
        sourceModel.setConnection(m_host->connection());
        PwNodeModel allModel;
        allModel.setMediaClasses({QStringLiteral("Audio/Sink"), QStringLiteral("Audio/Source")});
        allModel.setConnection(m_host->connection());

        const auto nodes = m_host->connection()->nodes();
        QVERIFY(nodes.size() >= kSinkCount + kSourceCount);
        QCOMPARE(nodes.size(), m_propSetsA.size());
        const QList<qreal> volA{0.4, 0.4};
        const QList<qreal> volB{0.7, 0.7};

        int round = 0;
        QBENCHMARK {
            const bool toggle = (round++ & 1) == 0;
            const auto& props = toggle ? m_propSetsA : m_propSetsB;
            const auto& vols = toggle ? volA : volB;
            for (int i = 0; i < nodes.size(); ++i) {
                nodes.at(i)->applyInfo(props.at(i));
                nodes.at(i)->applyProps(2, vols, toggle);
            }
        }
    }

    void infoAndPropsUpdateBurstAllocs()
    {
#if defined(PW_BENCH_UNDER_ASAN)
        QSKIP("Allocation counter disabled under ASan");
#else
        PwSinkModel sinkModel;
        sinkModel.setConnection(m_host->connection());
        PwSourceModel sourceModel;
        sourceModel.setConnection(m_host->connection());
        PwNodeModel allModel;
        allModel.setMediaClasses({QStringLiteral("Audio/Sink"), QStringLiteral("Audio/Source")});
        allModel.setConnection(m_host->connection());

        const auto nodes = m_host->connection()->nodes();
        QVERIFY(nodes.size() >= kSinkCount + kSourceCount);
        QCOMPARE(nodes.size(), m_propSetsA.size());
        const QList<qreal> volA{0.4, 0.4};
        const QList<qreal> volB{0.7, 0.7};

        // Prime all nodes to state B so pass 0 (state A) always mutates every node.
        for (int i = 0; i < nodes.size(); ++i) {
            nodes.at(i)->applyInfo(m_propSetsB.at(i));
            nodes.at(i)->applyProps(2, volB, false);
        }

        AllocScope scope;
        for (int pass = 0; pass < 4; ++pass) {
            const bool toggle = (pass & 1) == 0;
            const auto& props = toggle ? m_propSetsA : m_propSetsB;
            const auto& vols = toggle ? volA : volB;
            for (int i = 0; i < nodes.size(); ++i) {
                nodes.at(i)->applyInfo(props.at(i));
                nodes.at(i)->applyProps(2, vols, toggle);
            }
        }
        scope.finish();
        qInfo("BENCH infoAndPropsUpdateBurst: nodes=%lld allocs=%llu bytes=%llu", static_cast<long long>(nodes.size()),
              static_cast<unsigned long long>(scope.count), static_cast<unsigned long long>(scope.bytes));
#endif
    }
};

QTEST_GUILESS_MAIN(TestPipeWireBenchmark)
#include "test_pipewire_benchmark.moc"
