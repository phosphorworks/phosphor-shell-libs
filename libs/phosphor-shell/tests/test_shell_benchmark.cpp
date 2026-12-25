// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for phosphor-shell hot paths: SystemUsage and SystemStatsReader
// procfs/sysfs parsing, WorkspaceState commit sorting, and PlacementMapParser
// strip parsing and QVariantList serialization.

#include "workspacestate_p.h"

#include <PhosphorShell/PlacementMapParser.h>
#include <PhosphorShell/SystemStatsReader.h>
#include <PhosphorShell/SystemUsage.h>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include <chrono>

using PhosphorShell::SystemStatsReader;
using PhosphorShell::SystemUsage;
using PhosphorShell::WorkspaceState;
namespace PMP = PhosphorShell::PlacementMapParser;

namespace {

void writeFixture(const QString& root, const QString& path, const QByteArray& contents)
{
    const QString target = root + path;
    QDir().mkpath(QFileInfo(target).path());
    QFile f(target);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QCOMPARE(f.write(contents), contents.size());
}

QByteArray buildMemInfoFixture()
{
    return QByteArray(
        "MemTotal:       32768000 kB\n"
        "MemFree:         8192000 kB\n"
        "MemAvailable:   20480000 kB\n"
        "Buffers:          512000 kB\n"
        "Cached:         11264000 kB\n"
        "SwapCached:            0 kB\n"
        "Active:         12000000 kB\n"
        "Inactive:        8000000 kB\n"
        "Active(anon):    6000000 kB\n"
        "Inactive(anon):  1000000 kB\n"
        "Active(file):    6000000 kB\n"
        "Inactive(file):  7000000 kB\n"
        "Unevictable:       32000 kB\n"
        "Mlocked:           32000 kB\n"
        "SwapTotal:       8388608 kB\n"
        "SwapFree:        8000000 kB\n"
        "Zswap:                 0 kB\n"
        "Zswapped:              0 kB\n"
        "Dirty:              1024 kB\n"
        "Writeback:             0 kB\n"
        "AnonPages:       6500000 kB\n"
        "Mapped:          1200000 kB\n"
        "Shmem:            500000 kB\n"
        "KReclaimable:     900000 kB\n"
        "Slab:            1200000 kB\n"
        "SReclaimable:     900000 kB\n"
        "SUnreclaim:       300000 kB\n"
        "KernelStack:       24000 kB\n"
        "PageTables:        64000 kB\n"
        "SecPageTables:         0 kB\n"
        "NFS_Unstable:          0 kB\n"
        "Bounce:                0 kB\n"
        "WritebackTmp:          0 kB\n"
        "CommitLimit:    24772608 kB\n"
        "Committed_AS:   14000000 kB\n"
        "VmallocTotal:   34359738367 kB\n"
        "VmallocUsed:       98000 kB\n"
        "VmallocChunk:          0 kB\n"
        "Percpu:            16384 kB\n"
        "HardwareCorrupted:     0 kB\n"
        "AnonHugePages:   2048000 kB\n"
        "ShmemHugePages:        0 kB\n"
        "ShmemPmdMapped:        0 kB\n"
        "FileHugePages:         0 kB\n"
        "FilePmdMapped:         0 kB\n"
        "HugePages_Total:       0\n"
        "HugePages_Free:        0\n"
        "HugePages_Rsvd:        0\n"
        "HugePages_Surp:        0\n"
        "Hugepagesize:       2048 kB\n"
        "Hugetlb:               0 kB\n"
        "DirectMap4k:      500000 kB\n"
        "DirectMap2M:    16000000 kB\n"
        "DirectMap1G:    17000000 kB\n");
}

QByteArray buildStatFixture(int numCores)
{
    QByteArray out = "cpu  123456 2345 67890 9876543 1234 0 567 0 0 0\n";
    for (int i = 0; i < numCores; ++i) {
        out += "cpu" + QByteArray::number(i) + " " + QByteArray::number(8000 + i * 100) + " 120 "
            + QByteArray::number(4000 + i * 50) + " " + QByteArray::number(600000 + i * 1000) + " 80 0 35 0 0 0\n";
    }
    out += "intr 12345678 0 0 0\nctxt 987654321\nbtime 1700000000\nprocesses 54321\nprocs_running 2\nprocs_blocked 0\n";
    return out;
}

QByteArray buildCpuInfoFixture(int numCores)
{
    QByteArray out;
    for (int i = 0; i < numCores; ++i) {
        out += "processor\t: " + QByteArray::number(i)
            + "\n"
              "vendor_id\t: AuthenticAMD\n"
              "model name\t: AMD Ryzen 9 7950X 16-Core Processor\n"
              "cpu MHz\t\t: "
            + QByteArray::number(4500.0 + i * 12.5, 'f', 3)
            + "\n"
              "physical id\t: 0\n"
              "core id\t\t: "
            + QByteArray::number(i / 2)
            + "\n"
              "flags\t\t: fpu vme de pse tsc msr pae mce cx8 apic sep mtrr pge mca cmov\n\n";
    }
    return out;
}

} // namespace

class TestShellBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_tempDir.isValid());
        m_memInfo = buildMemInfoFixture();
        m_stat = buildStatFixture(16);
        m_cpuInfo = buildCpuInfoFixture(16);

        writeFixture(m_tempDir.path(), QStringLiteral("/proc/stat"), m_stat);
        writeFixture(m_tempDir.path(), QStringLiteral("/proc/cpuinfo"), m_cpuInfo);
        writeFixture(m_tempDir.path(), QStringLiteral("/proc/meminfo"), m_memInfo);
        writeFixture(m_tempDir.path(), QStringLiteral("/proc/uptime"), "123456.78 987654.32\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/proc/net/route"),
                     "Iface\tDestination\tGateway\tFlags\tRefCnt\tUse\tMetric\tMask\tMTU\tWindow\tIRTT\n"
                     "eth0\t00000000\t0100A8C0\t0003\t0\t0\t100\t00000000\t0\t0\t0\n"
                     "eth0\t0000A8C0\t00000000\t0001\t0\t0\t100\t00FFFFFF\t0\t0\t0\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/proc/diskstats"),
                     " 259       0 nvme0n1 10000 100 500000 1000 20000 200 800000 2000 0 1000 3000 0 0 0 0 0 0\n"
                     " 259       1 nvme0n1p1 100 0 2000 10 50 0 1000 5 0 10 15 0 0 0 0 0 0\n"
                     "   7       0 loop0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/proc/self/mountinfo"),
                     "22 1 259:2 / / rw,relatime shared:1 - ext4 /dev/nvme0n1p2 rw\n"
                     "23 22 0:20 / /proc rw,nosuid,nodev,noexec - proc proc rw\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/sys/class/net/eth0/operstate"), "up\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/sys/class/net/eth0/speed"), "2500\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/sys/class/net/eth0/statistics/rx_bytes"), "104857600\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/sys/class/net/eth0/statistics/tx_bytes"), "52428800\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/sys/block/nvme0n1/device/model"), "NVMe\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/sys/class/drm/card0/device/vendor"), "0x1002\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/sys/class/drm/card0/device/gpu_busy_percent"), "42\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/sys/class/drm/card0/device/mem_info_vram_used"),
                     "4000000000\n");
        writeFixture(m_tempDir.path(), QStringLiteral("/sys/class/drm/card0/device/mem_info_vram_total"),
                     "16000000000\n");

        QString cols;
        for (int i = 0; i < 12; ++i) {
            cols +=
                QStringLiteral(R"(%1{"index":%2,"stripPosPx":%3,"extentPx":400,"display":0,"activeTile":0,)"
                               R"("maximized":false,"tiles":[{"windowId":"win-%2-a","crossPx":500,"minimized":false},)"
                               R"({"windowId":"win-%2-b","crossPx":500,"minimized":true}]})")
                    .arg(i == 0 ? QString() : QStringLiteral(","))
                    .arg(i)
                    .arg(i * 400);
        }
        m_stripJson = QStringLiteral(R"({"axis":0,"viewOffsetPx":800,"viewportPx":1600,"stripExtentPx":4800,)"
                                     R"("activeColumn":3,"columns":[%1]})")
                          .arg(cols);
    }

    void systemUsageParseCpuAndMemory()
    {
        SystemUsage::CpuTotals cpu;
        SystemUsage::MemoryTotals mem;
        QVERIFY(SystemUsage::parseCpuTotals(m_stat, &cpu));
        QVERIFY(SystemUsage::parseMemoryTotals(m_memInfo, &mem));

        constexpr int kOps = 1000;
        auto run = [&]() {
            double acc = 0.0;
            for (int i = 0; i < kOps; ++i) {
                SystemUsage::CpuTotals c;
                SystemUsage::MemoryTotals m;
                if (SystemUsage::parseCpuTotals(m_stat, &c))
                    acc += c.total;
                if (SystemUsage::parseMemoryTotals(m_memInfo, &m))
                    acc += m.availableKb;
            }
            return acc;
        };

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const double acc = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QVERIFY(acc > 0.0);
            qInfo("[bench] systemUsageParseCpuAndMemory (%d ops): %lld us", kOps, us);
        }

        double acc = 0.0;
        QBENCHMARK {
            acc = run();
        }
        QVERIFY(acc > 0.0);
    }

    void systemStatsMemoryFrom()
    {
        const QVariantMap warm = SystemStatsReader::memoryFrom(m_memInfo);
        QVERIFY(warm.value(QStringLiteral("total")).toDouble() > 0.0);

        constexpr int kOps = 1000;
        auto run = [&]() {
            double acc = 0.0;
            for (int i = 0; i < kOps; ++i) {
                acc += SystemStatsReader::memoryFrom(m_memInfo).value(QStringLiteral("usage")).toDouble();
            }
            return acc;
        };

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const double acc = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QVERIFY(acc > 0.0);
            qInfo("[bench] systemStatsMemoryFrom (%d ops): %lld us", kOps, us);
        }

        double acc = 0.0;
        QBENCHMARK {
            acc = run();
        }
        QVERIFY(acc > 0.0);
    }

    void systemStatsReaderSample()
    {
        SystemStatsReader reader(m_tempDir.path() + QStringLiteral("/proc"), m_tempDir.path() + QStringLiteral("/sys"));
        const QVariantMap warm = reader.sample();
        QCOMPARE(warm.value(QStringLiteral("cpu")).toMap().value(QStringLiteral("cores")).toInt(), 8);

        constexpr int kOps = 200;
        auto run = [&]() {
            int acc = 0;
            for (int i = 0; i < kOps; ++i) {
                const QVariantMap s = reader.sample();
                acc += s.value(QStringLiteral("cpu")).toMap().value(QStringLiteral("cores")).toInt();
            }
            return acc;
        };

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const int acc = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(acc, kOps * 8);
            qInfo("[bench] systemStatsReaderSample (%d ops): %lld us", kOps, us);
        }

        int acc = 0;
        QBENCHMARK {
            acc = run();
        }
        QCOMPARE(acc, kOps * 8);
    }

    void workspaceStateCommitChurn()
    {
        WorkspaceState state;
        QList<WorkspaceState::Key> groups;
        for (int g = 0; g < 3; ++g) {
            groups.append(state.addGroup());
        }
        QList<WorkspaceState::Key> ws;
        for (int i = 0; i < 12; ++i) {
            const auto key = state.addWorkspace();
            state.setId(key, QStringLiteral("ws-%1").arg(i));
            state.setName(key, QStringLiteral("Workspace %1").arg(i + 1));
            state.setCoordinates(key, {static_cast<uint32_t>(i / 4), static_cast<uint32_t>(3 - (i % 4))});
            state.enterGroup(groups[i % 3], key);
            ws.append(key);
        }
        QVERIFY(state.commit());

        constexpr int kOps = 1000;
        auto run = [&]() {
            int commits = 0;
            for (int i = 0; i < kOps; ++i) {
                const int prev = i % 12;
                const int next = (i + 1) % 12;
                state.setState(ws[prev], 0);
                state.setState(ws[next], WorkspaceState::StateActive);
                if (state.commit())
                    ++commits;
            }
            return commits;
        };

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const int commits = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(commits, kOps);
            qInfo("[bench] workspaceStateCommitChurn (%d ops): %lld us", kOps, us);
        }

        int commits = 0;
        QBENCHMARK {
            commits = run();
        }
        QCOMPARE(commits, kOps);
    }

    void placementMapStripAndVariants()
    {
        const PMP::StripParse warm = PMP::parseStripModel(QJsonDocument::fromJson(m_stripJson.toUtf8()).object());
        QCOMPARE(warm.cells.size(), qsizetype{4});

        constexpr int kOps = 500;
        auto run = [&]() {
            qsizetype total = 0;
            for (int i = 0; i < kOps; ++i) {
                const PMP::StripParse parsed =
                    PMP::parseStripModel(QJsonDocument::fromJson(m_stripJson.toUtf8()).object());
                total += PMP::toVariantList(parsed.cells).size();
            }
            return total;
        };

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const qsizetype total = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(total, qsizetype{kOps * 4});
            qInfo("[bench] placementMapStripAndVariants (%d ops): %lld us", kOps, us);
        }

        qsizetype total = 0;
        QBENCHMARK {
            total = run();
        }
        QCOMPARE(total, qsizetype{kOps * 4});
    }

private:
    QTemporaryDir m_tempDir;
    QByteArray m_memInfo;
    QByteArray m_stat;
    QByteArray m_cpuInfo;
    QString m_stripJson;
};

QTEST_GUILESS_MAIN(TestShellBenchmark)
#include "test_shell_benchmark.moc"
