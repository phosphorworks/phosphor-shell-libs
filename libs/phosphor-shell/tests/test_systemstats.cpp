// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorShell/SystemStats.h>
#include <PhosphorShell/SystemStatsReader.h>
#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <algorithm>
#include <atomic>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
using namespace PhosphorShell;
class TestSystemStats : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void memoryBreakdown();
    void malformedMemory();
    void ratesRejectResetAndInvalidTime();
    void collectorRebaselines();
    void networkDisconnectAndCounterReset();
    void gpuAvailability();
    void readsChunkedShortReadProcFile();
    void sharedSamplingAndPause();
    void destroyWhileASampleHangs();
    void onlyAPauseIsAGap();
};
namespace {
void write(const QString& root, const QString& path, const QByteArray& contents)
{
    const QString target = root + path;
    QDir().mkpath(QFileInfo(target).path());
    QFile f(target);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QCOMPARE(f.write(contents), contents.size());
}
// QThread gives the kernel the first 15 characters of its object name.
bool hasCollectorThread()
{
    const QDir tasks(QStringLiteral("/proc/self/task"));
    const auto ids = tasks.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    return std::any_of(ids.cbegin(), ids.cend(), [&tasks](const QString& id) {
        QFile comm(tasks.filePath(id + QStringLiteral("/comm")));
        return comm.open(QIODevice::ReadOnly) && comm.readAll().startsWith("SystemStatsColl");
    });
}
}
void TestSystemStats::memoryBreakdown()
{
    const auto m = SystemStatsReader::memoryFrom(
        "MemTotal: 64000 kB\nMemFree: 16000 kB\nMemAvailable: 40000 kB\nSwapTotal: 8000 kB\nSwapFree: 6000 kB\n");
    QCOMPARE(m.value(QStringLiteral("total")).toDouble(), 64000.0 * 1024);
    QCOMPARE(m.value(QStringLiteral("used")).toDouble(), 24000.0 * 1024);
    QCOMPARE(m.value(QStringLiteral("cached")).toDouble(), 24000.0 * 1024);
    QCOMPARE(m.value(QStringLiteral("free")).toDouble(), 16000.0 * 1024);
    QCOMPARE(m.value(QStringLiteral("usage")).toDouble(), 37.5);
    QCOMPARE(m.value(QStringLiteral("swapUsed")).toDouble(), 2000.0 * 1024);
}
void TestSystemStats::malformedMemory()
{
    for (const QByteArray& body :
         {QByteArray{}, QByteArray{"MemTotal: 64 kB\n"}, QByteArray{"MemTotal: 0 kB\nMemAvailable: 0 kB\n"},
          QByteArray{"MemTotal: 64 kB\nMemAvailable: 65 kB\n"}, QByteArray{"MemTotal: nan kB\nMemAvailable: 30 kB\n"},
          QByteArray{"MemTotal: 64 kB\nMemAvailable: -1 kB\n"}}) {
        const auto m = SystemStatsReader::memoryFrom(body);
        QCOMPARE(m.value(QStringLiteral("used")).toDouble(), -1.0);
        QCOMPARE(m.value(QStringLiteral("usage")).toDouble(), -1.0);
    }
    // An unavailable cache breakdown must not fabricate zero cache.
    const auto m = SystemStatsReader::memoryFrom("MemTotal: 64 kB\nMemAvailable: 40 kB\n");
    QCOMPARE(m.value(QStringLiteral("cached")).toDouble(), -1.0);
    QCOMPARE(m.value(QStringLiteral("used")).toDouble(), 24.0 * 1024);
}
void TestSystemStats::ratesRejectResetAndInvalidTime()
{
    QCOMPARE(SystemStatsReader::counterRate(100, 500, 2), 200.0);
    QCOMPARE(SystemStatsReader::counterRate(500, 100, 2), -1.0);
    QCOMPARE(SystemStatsReader::counterRate(100, 500, 0), -1.0);
    QCOMPARE(SystemStatsReader::counterRate(100, 500, -2), -1.0);
    QCOMPARE(SystemStatsReader::counterRate(100, 500, std::numeric_limits<double>::quiet_NaN()), -1.0);
    QCOMPARE(SystemStatsReader::counterRate(100, 100, 2), 0.0);
}
void TestSystemStats::collectorRebaselines()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    write(dir.path(), QStringLiteral("/proc/stat"), "cpu 100 0 0 100\ncpu0 100 0 0 100\n");
    SystemStatsReader reader(dir.path() + QStringLiteral("/proc"), dir.path() + QStringLiteral("/sys"));
    auto first = reader.sample();
    QCOMPARE(first.value(QStringLiteral("cpu")).toMap().value(QStringLiteral("usage")).toInt(), -1);
    QTest::qWait(10);
    write(dir.path(), QStringLiteral("/proc/stat"), "cpu 200 0 0 100\ncpu0 200 0 0 100\ncpu2 200 0 0 100\n");
    auto next = reader.sample().value(QStringLiteral("cpu")).toMap();
    QCOMPARE(next.value(QStringLiteral("usage")).toInt(), 100);
    const auto threads = next.value(QStringLiteral("threads")).toList();
    QCOMPARE(threads.size(), 2);
    QCOMPARE(threads[1].toMap().value(QStringLiteral("usage")).toInt(), -1);
    reader.resetRates();
    QTest::qWait(10);
    QCOMPARE(reader.sample().value(QStringLiteral("cpu")).toMap().value(QStringLiteral("usage")).toInt(), -1);
    write(dir.path(), QStringLiteral("/proc/stat"), "bad input\n");
    QCOMPARE(reader.sample().value(QStringLiteral("cpu")).toMap().value(QStringLiteral("usage")).toInt(), -1);
}
void TestSystemStats::networkDisconnectAndCounterReset()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    write(dir.path(), QStringLiteral("/proc/net/route"),
          "Iface Destination Gateway Flags RefCnt Use Metric Mask\neth0 00000000 00000000 0003 0 0 10 00000000\n");
    write(dir.path(), QStringLiteral("/sys/class/net/eth0/operstate"), "up\n");
    write(dir.path(), QStringLiteral("/sys/class/net/eth0/statistics/rx_bytes"), "1000\n");
    write(dir.path(), QStringLiteral("/sys/class/net/eth0/statistics/tx_bytes"), "2000\n");
    SystemStatsReader reader(dir.path() + QStringLiteral("/proc"), dir.path() + QStringLiteral("/sys"));
    auto net = reader.sample().value(QStringLiteral("network")).toMap();
    QVERIFY(net.value(QStringLiteral("connected")).toBool());
    QCOMPARE(net.value(QStringLiteral("down")).toDouble(), -1.0);
    QTest::qWait(10);
    write(dir.path(), QStringLiteral("/sys/class/net/eth0/statistics/rx_bytes"), "3000\n");
    net = reader.sample().value(QStringLiteral("network")).toMap();
    QVERIFY(net.value(QStringLiteral("down")).toDouble() > 0);
    QCOMPARE(net.value(QStringLiteral("received")).toDouble(), 2000.0);
    write(dir.path(), QStringLiteral("/sys/class/net/eth0/statistics/rx_bytes"), "10\n");
    QTest::qWait(10);
    net = reader.sample().value(QStringLiteral("network")).toMap();
    QCOMPARE(net.value(QStringLiteral("down")).toDouble(), -1.0);
    write(dir.path(), QStringLiteral("/sys/class/net/eth0/operstate"), "down\n");
    net = reader.sample().value(QStringLiteral("network")).toMap();
    QVERIFY(!net.value(QStringLiteral("connected")).toBool());
    QCOMPARE(net.value(QStringLiteral("received")).toDouble(), -1.0);
}
void TestSystemStats::gpuAvailability()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    write(dir.path(), QStringLiteral("/sys/class/drm/card0/device/vendor"), "0x1002\n");
    write(dir.path(), QStringLiteral("/sys/class/drm/card0/device/gpu_busy_percent"), "87\n");
    write(dir.path(), QStringLiteral("/sys/class/drm/card0/device/mem_info_vram_total"), "16000000000\n");
    SystemStatsReader reader(dir.path() + QStringLiteral("/proc"), dir.path() + QStringLiteral("/sys"));
    auto gpus = reader.sample().value(QStringLiteral("gpus")).toList();
    QCOMPARE(gpus.size(), 1);
    QCOMPARE(gpus.first().toMap().value(QStringLiteral("usage")).toDouble(), 87.0);
    QCOMPARE(gpus.first().toMap().value(QStringLiteral("temperature")).toDouble(), -1.0);
    write(dir.path(), QStringLiteral("/sys/class/drm/card0/device/gpu_busy_percent"), "N/A\n");
    gpus = reader.sample().value(QStringLiteral("gpus")).toList();
    QCOMPARE(gpus.first().toMap().value(QStringLiteral("usage")).toDouble(), -1.0);
    QDir(dir.path() + QStringLiteral("/sys/class/drm/card0")).removeRecursively();
    QVERIFY(reader.sample().value(QStringLiteral("gpus")).toList().isEmpty());
}
void TestSystemStats::readsChunkedShortReadProcFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString procDir = dir.path() + QStringLiteral("/proc");
    QVERIFY(QDir().mkpath(procDir));
    const QString cpuInfoPath = procDir + QStringLiteral("/cpuinfo");
    const QByteArray cpuInfoPathBytes = QFile::encodeName(cpuInfoPath);
    QCOMPARE(::mkfifo(cpuInfoPathBytes.constData(), 0600), 0);

    // Deliver /proc/cpuinfo across two short reads, matching Linux seq_file page chunking.
    QByteArray chunk1;
    for (int i = 0; i < 4; ++i) {
        chunk1 += "processor\t: " + QByteArray::number(i)
            + "\nmodel name\t: Chunked CPU\ncpu MHz\t\t: 4000.0\nphysical id\t: 0\ncore id\t\t: "
            + QByteArray::number(i) + "\n\n";
    }
    QByteArray chunk2;
    for (int i = 4; i < 8; ++i) {
        chunk2 += "processor\t: " + QByteArray::number(i)
            + "\nmodel name\t: Chunked CPU\ncpu MHz\t\t: 4000.0\nphysical id\t: 0\ncore id\t\t: "
            + QByteArray::number(i) + "\n\n";
    }

    auto writeAll = [](int fd, const QByteArray& data) {
        qsizetype offset = 0;
        while (offset < data.size()) {
            const ssize_t n = ::write(fd, data.constData() + offset, static_cast<std::size_t>(data.size() - offset));
            if (n <= 0) {
                break;
            }
            offset += n;
        }
    };

    std::thread writer([&]() {
        const int fd = ::open(cpuInfoPathBytes.constData(), O_WRONLY);
        if (fd < 0) {
            return;
        }
        writeAll(fd, chunk1);
        QThread::msleep(5);
        writeAll(fd, chunk2);
        ::close(fd);
    });

    SystemStatsReader reader(procDir, dir.path() + QStringLiteral("/sys"));
    const QVariantMap cpu = reader.sample().value(QStringLiteral("cpu")).toMap();
    writer.join();

    QCOMPARE(cpu.value(QStringLiteral("name")).toString(), QStringLiteral("Chunked CPU"));
    QCOMPARE(cpu.value(QStringLiteral("cores")).toInt(), 8);
    QCOMPARE(cpu.value(QStringLiteral("clock")).toDouble(), 4000.0);
}
void TestSystemStats::sharedSamplingAndPause()
{
    SystemStats service;
    QObject bar, popup;
    QSignalSpy sample(&service, &SystemStats::sampled);
    QVERIFY(!service.active());
    service.watch(&bar, true);
    service.watch(&popup, true);
    QTRY_VERIFY_WITH_TIMEOUT(sample.count() >= 1, 10000);
    service.setInterval(20000);
    QCOMPARE(service.interval(), 10000);
    service.setInterval(1);
    QCOMPARE(service.interval(), 1000);
    service.watch(&bar, false);
    QVERIFY(service.active());
    service.setPaused(true);
    const auto frozen = service.snapshot();
    const auto frames = sample.count();
    QTest::qWait(1200);
    QCOMPARE(service.snapshot(), frozen);
    QCOMPARE(sample.count(), frames);
    service.setPaused(false);
    QTRY_VERIFY_WITH_TIMEOUT(sample.count() > frames, 10000);
    const auto history = service.history(QStringLiteral("cpu"));
    QVERIFY(!history.isEmpty());
    QVERIFY(history.size() <= 181);
    for (const auto& row : history) {
        const auto x = row.toMap().value(QStringLiteral("x")).toDouble();
        QVERIFY(x >= 0 && x <= 1);
    }
    service.watch(&popup, false);
    QVERIFY(!service.active());
    {
        QObject transient;
        service.watch(&transient, true);
        QVERIFY(service.active());
    }
    QVERIFY(!service.active());
}
void TestSystemStats::destroyWhileASampleHangs()
{
    QTemporaryDir dir;
    const QString proc = dir.path() + QStringLiteral("/proc");
    QVERIFY(QDir().mkpath(proc));
    // The open of a FIFO hangs until something writes to it.
    const QByteArray fifo = QFile::encodeName(proc + QStringLiteral("/stat"));
    QCOMPARE(::mkfifo(fifo.constData(), 0600), 0);

    // A service that waits for the sample fails the test and does not hang it:
    // this writer ends the hang after 5 seconds, or when the test is done. The
    // open for writing succeeds only while the sample hangs in its open.
    std::atomic_bool hangs = false;
    std::atomic_bool done = false;
    std::thread writer([&] {
        int fd = -1;
        while (!done && (fd = ::open(fifo.constData(), O_WRONLY | O_NONBLOCK)) < 0)
            QThread::msleep(5);
        // The write end is open and empty, so the read of the sample hangs now.
        hangs = fd >= 0;
        QElapsedTimer timer;
        timer.start();
        while (!done && timer.elapsed() < 5000)
            QThread::msleep(5);
        if (fd >= 0)
            ::close(fd);
    });
    const auto join = qScopeGuard([&] {
        done = true;
        writer.join();
    });

    auto service = std::make_unique<SystemStats>(proc, dir.path() + QStringLiteral("/sys"));
    QObject consumer;
    service->watch(&consumer, true);
    QTRY_VERIFY(hangs);
    QElapsedTimer timer;
    timer.start();
    service.reset();
    QVERIFY2(timer.elapsed() < 2500, "the service waited for the end of the sample");
    // The thread stays until its sample ends, and then goes away.
    QVERIFY(hasCollectorThread());
    done = true;
    QTRY_VERIFY(!hasCollectorThread());
    // Lets this thread delete the QThread object.
    QTest::qWait(1);
}
void TestSystemStats::onlyAPauseIsAGap()
{
    SystemStats service;
    QObject panel;
    QSignalSpy sample(&service, &SystemStats::sampled);
    const auto gaps = [&service](const QString& metric) {
        const auto rows = service.history(metric);
        return std::count_if(rows.begin(), rows.end(), [](const QVariant& row) {
            return row.toMap().value(QStringLiteral("value")).toDouble() < 0;
        });
    };
    const QString cpu = QStringLiteral("cpu"), memory = QStringLiteral("memory");
    service.setInterval(1000);
    service.watch(&panel, true);
    QTRY_VERIFY_WITH_TIMEOUT(sample.count() >= 2, 10000);
    // The first sample has no rate yet.
    const auto first = gaps(cpu);
    QCOMPARE(gaps(memory), 0);
    // Another interval goes on with the line.
    service.setInterval(2000);
    QTRY_VERIFY_WITH_TIMEOUT(sample.count() >= 3, 10000);
    QCOMPARE(gaps(cpu), first);
    QCOMPARE(gaps(memory), 0);
    // A pause ends it, also a short one.
    service.setPaused(true);
    service.setPaused(false);
    QTRY_VERIFY_WITH_TIMEOUT(sample.count() >= 4, 10000);
    QCOMPARE(gaps(memory), 1);
}
QTEST_GUILESS_MAIN(TestSystemStats)
#include "test_systemstats.moc"
