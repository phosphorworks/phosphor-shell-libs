// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for QObject-free ProcParser routines: /proc/stat, /proc/meminfo,
// /proc/cpuinfo, /proc/net/{route,ipv6_route}, /proc/diskstats,
// /proc/self/mountinfo, /proc/uptime, DRM card names, and zero C++ heap
// allocations.

#include "../src/procparser.h"

#include <QString>
#include <QTest>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <string_view>
#include <vector>

namespace ProcParser = PhosphorShell::ProcParser;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_PROCPARSER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_PROCPARSER_ASAN 1
#else
#define PHOSPHOR_PROCPARSER_ASAN 0
#endif
#else
#define PHOSPHOR_PROCPARSER_ASAN 0
#endif

namespace {

#if !PHOSPHOR_PROCPARSER_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_PROCPARSER_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
        std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_PROCPARSER_ASAN
        std::atomic_signal_fence(std::memory_order_seq_cst);
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const noexcept
    {
#if !PHOSPHOR_PROCPARSER_ASAN
        std::atomic_signal_fence(std::memory_order_seq_cst);
        return t_allocCount;
#else
        return 0;
#endif
    }
};

} // namespace

#if !PHOSPHOR_PROCPARSER_ASAN
[[gnu::noinline]] void* operator new(std::size_t size)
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

[[gnu::noinline]] void* operator new(std::size_t size, std::align_val_t alignment)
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

[[gnu::noinline]] void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

[[gnu::noinline]] void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

[[gnu::noinline]] void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

[[gnu::noinline]] void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestProcParser : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void parsesCpuLinesAndRejectsMalformed()
    {
        int index = 0;
        double total = 0.0;
        double idle = 0.0;

        // Aggregate line with guest/guest_nice fields ignored past field 8.
        QVERIFY(ProcParser::parseCpuLine("cpu  10 20 30 40 50 60 70 80 999 888", false, index, total, idle));
        QCOMPARE(index, -1);
        QCOMPARE(total, 360.0);
        QCOMPARE(idle, 90.0);

        // Per-core rejected when allowPerCore is false, accepted when true.
        QVERIFY(!ProcParser::parseCpuLine("cpu3 1 2 3 4", false, index, total, idle));
        QVERIFY(ProcParser::parseCpuLine("cpu3 1 2 3 4", true, index, total, idle));
        QCOMPARE(index, 3);
        QCOMPARE(total, 10.0);
        QCOMPARE(idle, 4.0);

        // Rejects too few fields, non-numeric, NaN, Inf, bad cpu suffix.
        QVERIFY(!ProcParser::parseCpuLine("cpu 1 2 3", true, index, total, idle));
        QVERIFY(!ProcParser::parseCpuLine("cpuX 1 2 3 4", true, index, total, idle));
        QVERIFY(!ProcParser::parseCpuLine("cpu-1 1 2 3 4", true, index, total, idle));
        QVERIFY(!ProcParser::parseCpuLine("cpu 1 nan 3 4", true, index, total, idle));
        QVERIFY(!ProcParser::parseCpuLine("cpu 1 inf 3 4", true, index, total, idle));
        QVERIFY(!ProcParser::parseCpuLine("intr 1 2 3 4", true, index, total, idle));
    }

    void parsesMemInfoAndCpuInfo()
    {
        ProcParser::MemInfoSnapshot snap;
        const std::string_view mem =
            "MemTotal:       64000 kB\n"
            "MemFree:        16000 kB\n"
            "MemAvailable:   40000 kB\n"
            "SwapTotal:       8000 kB\n"
            "SwapFree:        6000 kB\n";
        ProcParser::parseMemInfo(mem, snap, false, true);
        QVERIFY(snap.hasTotal && snap.hasAvailable && snap.hasFree && snap.hasSwapTotal && snap.hasSwapFree);
        QCOMPARE(snap.totalKb, 64000.0);
        QCOMPARE(snap.freeKb, 16000.0);
        QCOMPARE(snap.availableKb, 40000.0);
        QCOMPARE(snap.swapTotalKb, 8000.0);
        QCOMPARE(snap.swapFreeKb, 6000.0);

        // Negative values ignored when requireNonNegative is true.
        ProcParser::parseMemInfo("MemTotal: 64 kB\nMemAvailable: -5 kB\n", snap, false, true);
        QVERIFY(snap.hasTotal);
        QVERIFY(!snap.hasAvailable);

        // stopAfterBasic stops after MemTotal and MemAvailable, and requireNonNegative=false accepts negatives.
        ProcParser::parseMemInfo(
            "MemTotal: 64000 kB\nMemAvailable: -5 kB\nMemFree: 16000 kB\nSwapTotal: 8000 kB\nSwapFree: 6000 kB\n", snap,
            true, false);
        QVERIFY(snap.hasTotal);
        QVERIFY(snap.hasAvailable);
        QCOMPARE(snap.availableKb, -5.0);
        QVERIFY(!snap.hasFree);
        QVERIFY(!snap.hasSwapTotal);
        QVERIFY(!snap.hasSwapFree);

        // CpuInfo deduplicates SMT siblings and falls back to Hardware when model name is absent.
        ProcParser::CpuInfoSummary cpu;
        const std::string_view cpuinfo =
            "processor : 0\n"
            "model name : Test CPU\n"
            "cpu MHz : 4000.0\n"
            "physical id : 0\n"
            "core id : 0\n\n"
            "processor : 1\n"
            "model name : Test CPU\n"
            "cpu MHz : 5000.0\n"
            "physical id : 0\n"
            "core id : 0\n\n"
            "processor : 2\n"
            "model name : Test CPU\n"
            "cpu MHz : 4500.0\n"
            "physical id : 0\n"
            "core id : 1\n";
        ProcParser::parseCpuInfo(cpuinfo, cpu);
        QCOMPARE(cpu.modelName, std::string_view("Test CPU"));
        QCOMPARE(cpu.physicalCores, 2);
        QCOMPARE(cpu.avgMhz, 4500.0);

        ProcParser::parseCpuInfo("Hardware\t: ARM Board\n", cpu);
        QCOMPARE(cpu.modelName, std::string_view("ARM Board"));
        QCOMPARE(cpu.physicalCores, -1);
        QCOMPARE(cpu.avgMhz, -1.0);
    }

    void parsesNetworkDiskMountAndDrmCards()
    {
        std::string_view iface;
        uint64_t metric = 0;
        uint32_t flags = 0;
        QVERIFY(ProcParser::parseIpv4DefaultRoute("eth0\t00000000\t0100A8C0\t0003\t0\t0\t100\t00000000", iface, metric,
                                                  flags));
        QCOMPARE(iface, std::string_view("eth0"));
        QCOMPARE(metric, uint64_t{100});
        QCOMPARE(flags, uint32_t{3});
        QVERIFY(
            !ProcParser::parseIpv4DefaultRoute("eth0 0000A8C0 00000000 0001 0 0 100 00FFFFFF", iface, metric, flags));

        QVERIFY(ProcParser::parseIpv6DefaultRoute(
            "00000000000000000000000000000000 00 00000000000000000000000000000000 00 fe800000000000000000000000000001 "
            "00000064 00000001 00000000 00000003 wlan0",
            iface, metric, flags));
        QCOMPARE(iface, std::string_view("wlan0"));
        QCOMPARE(metric, uint64_t{0x64});
        QCOMPARE(flags, uint32_t{3});
        // Reject non-default IPv6 prefix and truncated IPv6 route lines.
        QVERIFY(!ProcParser::parseIpv6DefaultRoute(
            "20010db8000000000000000000000000 20 00000000000000000000000000000000 00 fe800000000000000000000000000001 "
            "00000064 00000001 00000000 00000003 wlan0",
            iface, metric, flags));
        QVERIFY(!ProcParser::parseIpv6DefaultRoute("00000000000000000000000000000000 00 wlan0", iface, metric, flags));

        std::string_view dev;
        uint64_t rSec = 0;
        uint64_t wSec = 0;
        QVERIFY(ProcParser::parseDiskStatLine(" 259 0 nvme0n1 10 0 500 1 20 0 800 2 0 1 3", dev, rSec, wSec));
        QCOMPARE(dev, std::string_view("nvme0n1"));
        QCOMPARE(rSec, uint64_t{500});
        QCOMPARE(wSec, uint64_t{800});
        QVERIFY(!ProcParser::parseDiskStatLine(" 259 0 nvme0n1 10 0 500", dev, rSec, wSec));

        std::string_view devId;
        std::string_view mountRaw;
        std::string_view fsType;
        std::string_view source;
        QVERIFY(ProcParser::parseMountInfoLine(
            "22 1 259:2 / /mnt/my\\040disk rw,relatime shared:1 - ext4 /dev/nvme0n1p2 rw", devId, mountRaw, fsType,
            source));
        QCOMPARE(devId, std::string_view("259:2"));
        QCOMPARE(mountRaw, std::string_view("/mnt/my\\040disk"));
        QCOMPARE(fsType, std::string_view("ext4"));
        QCOMPARE(source, std::string_view("/dev/nvme0n1p2"));
        QVERIFY(ProcParser::isLocalFilesystem(fsType));
        QVERIFY(!ProcParser::isLocalFilesystem("tmpfs"));
        QVERIFY(!ProcParser::parseMountInfoLine("22 1 259:2 / / rw - ext4", devId, mountRaw, fsType, source));
        // Reject '-' appearing before field 6 even when another '-' appears later.
        QVERIFY(!ProcParser::parseMountInfoLine("22 1 - / / rw shared:1 - ext4 /dev/nvme0n1p2 rw", devId, mountRaw,
                                                fsType, source));
        QVERIFY(!ProcParser::parseMountInfoLine("22 1 259:2 / - rw shared:1 - ext4 /dev/nvme0n1p2 rw", devId, mountRaw,
                                                fsType, source));

        double uptime = 0.0;
        QVERIFY(ProcParser::parseUptimeSeconds("1234.5 9999.0\n", uptime));
        QCOMPARE(uptime, 1234.5);
        QVERIFY(ProcParser::parseUptimeSeconds(" 123.4\t567.8\n", uptime));
        QCOMPARE(uptime, 123.4);
        QVERIFY(!ProcParser::parseUptimeSeconds("-10.0 0.0\n", uptime));
        QVERIFY(!ProcParser::parseUptimeSeconds("+-0 0.0\n", uptime));

        double sensor = 0.0;
        QVERIFY(ProcParser::parseNonNegativeDouble(" 45000\n", 1000.0, sensor));
        QCOMPARE(sensor, 45.0);
        QVERIFY(!ProcParser::parseNonNegativeDouble("45000", 0.0, sensor));
        QVERIFY(!ProcParser::parseNonNegativeDouble("-1", 1.0, sensor));
        QVERIFY(!ProcParser::parseNonNegativeDouble("+-0", 1.0, sensor));
        QVERIFY(!ProcParser::parseNonNegativeDouble("+-1", 1.0, sensor));
        QVERIFY(!ProcParser::parseNonNegativeDouble("1e308", 1e-10, sensor));

        uint64_t bytes = 0;
        QVERIFY(ProcParser::parseUint64(" 1048576\n", bytes));
        QCOMPARE(bytes, uint64_t{1048576});
        QVERIFY(!ProcParser::parseUint64("-5", bytes));

        QVERIFY(ProcParser::isDrmCardName(u"card0"));
        QVERIFY(ProcParser::isDrmCardName(u"card12"));
        QVERIFY(!ProcParser::isDrmCardName(u"card"));
        QVERIFY(!ProcParser::isDrmCardName(u"card0-DP-1"));
        QVERIFY(!ProcParser::isDrmCardName(u"renderD128"));
    }

    void parsersPerformZeroHeapAllocations()
    {
#if PHOSPHOR_PROCPARSER_ASAN
        QSKIP("Global operator new interposition is disabled under ASan");
#endif
        std::size_t baselineAllocs = 0;
        const void* volatile probeEscape = nullptr;
        {
            std::vector<uint32_t> probe;
            AllocCounter baseline;
            probe.reserve(64);
            probeEscape = probe.data();
            baselineAllocs = baseline.count();
        }
        QVERIFY(probeEscape != nullptr);
        QVERIFY(baselineAllocs >= std::size_t{1});

        const std::string_view statLine = "cpu0 8000 120 4000 600000 80 0 35 0 0 0";
        const std::string_view memText =
            "MemTotal: 32768000 kB\nMemFree: 8192000 kB\nMemAvailable: 20480000 kB\n"
            "SwapTotal: 8388608 kB\nSwapFree: 8000000 kB\n";
        const std::string_view cpuText =
            "processor : 0\nmodel name : AMD\ncpu MHz : 4200\nphysical id : 0\ncore id : 0\n";
        const std::string_view routeLine = "eth0 00000000 0100A8C0 0003 0 0 100 00000000";
        const std::string_view route6Line =
            "00000000000000000000000000000000 00 00000000000000000000000000000000 00 fe800000000000000000000000000001 "
            "00000064 00000001 00000000 00000003 wlan0";
        const std::string_view diskLine = " 259 0 nvme0n1 10 0 500 1 20 0 800 2 0 1 3";
        const std::string_view mountLine = "22 1 259:2 / / rw,relatime shared:1 - ext4 /dev/nvme0n1p2 rw";
        const std::string_view uptimeText = "12345.67 89012.34\n";
        const std::string_view sensorText = " 45000\n";
        const std::string_view uintText = " 1048576\n";

        std::size_t steadyAllocs = 0;
        uint64_t sink = 0;
        {
            AllocCounter steady;
            for (int i = 0; i < 200; ++i) {
                int idx = 0;
                double tot = 0.0;
                double idl = 0.0;
                if (ProcParser::parseCpuLine(statLine, true, idx, tot, idl))
                    sink += static_cast<uint64_t>(tot);
                ProcParser::MemInfoSnapshot mem;
                ProcParser::parseMemInfo(memText, mem, false, true);
                sink += static_cast<uint64_t>(mem.totalKb);
                ProcParser::CpuInfoSummary cpu;
                ProcParser::parseCpuInfo(cpuText, cpu);
                sink += static_cast<uint64_t>(cpu.physicalCores);
                std::string_view iface;
                uint64_t metric = 0;
                uint32_t flags = 0;
                if (ProcParser::parseIpv4DefaultRoute(routeLine, iface, metric, flags))
                    sink += metric;
                if (ProcParser::parseIpv6DefaultRoute(route6Line, iface, metric, flags))
                    sink += metric;
                std::string_view dev;
                uint64_t r = 0;
                uint64_t w = 0;
                if (ProcParser::parseDiskStatLine(diskLine, dev, r, w))
                    sink += r + w;
                std::string_view devId, mnt, fs, src;
                if (ProcParser::parseMountInfoLine(mountLine, devId, mnt, fs, src))
                    sink += ProcParser::isLocalFilesystem(fs) ? 1u : 0u;
                double uptime = 0.0;
                if (ProcParser::parseUptimeSeconds(uptimeText, uptime))
                    sink += static_cast<uint64_t>(uptime);
                double sensor = 0.0;
                if (ProcParser::parseNonNegativeDouble(sensorText, 1000.0, sensor))
                    sink += static_cast<uint64_t>(sensor);
                uint64_t uval = 0;
                if (ProcParser::parseUint64(uintText, uval))
                    sink += uval;
                sink += ProcParser::isDrmCardName(u"card0") ? 1u : 0u;
            }
            steadyAllocs = steady.count();
        }
        QVERIFY(sink > 0u);
        QCOMPARE(steadyAllocs, std::size_t{0});
    }
};

QTEST_GUILESS_MAIN(TestProcParser)
#include "test_procparser.moc"
