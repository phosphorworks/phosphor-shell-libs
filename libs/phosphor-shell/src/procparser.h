// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

// Internal QObject-free parsers for Linux procfs and sysfs snapshots.
// Every function operates on non-owning views and stack storage with zero
// heap allocations.

#include <QStringView>

#include <cstdint>
#include <string_view>

namespace PhosphorShell::ProcParser {

struct MemInfoSnapshot
{
    double totalKb = -1.0;
    double availableKb = -1.0;
    double freeKb = -1.0;
    double swapTotalKb = -1.0;
    double swapFreeKb = -1.0;
    bool hasTotal = false;
    bool hasAvailable = false;
    bool hasFree = false;
    bool hasSwapTotal = false;
    bool hasSwapFree = false;
};

struct CpuInfoSummary
{
    std::string_view modelName;
    double avgMhz = -1.0;
    int physicalCores = -1;
};

// Parses one /proc/stat CPU line ("cpu ..." or "cpu<N> ...").
// When allowPerCore is false, only the aggregate "cpu " line matches.
// Returns true on valid parse, writing cpuIndex (-1 for aggregate, >= 0 for
// per-core), total jiffies (fields 1..8), and idle+iowait jiffies (fields 4..5).
[[nodiscard]] bool parseCpuLine(std::string_view line, bool allowPerCore, int& outCpuIndex, double& outTotal,
                                double& outIdle) noexcept;

// Parses /proc/meminfo for the five memory counters used by SystemUsage and
// SystemStatsReader. When stopAfterBasic is true, stops once MemTotal and
// MemAvailable are found. When requireNonNegative is true, negative values
// are ignored.
void parseMemInfo(std::string_view content, MemInfoSnapshot& out, bool stopAfterBasic,
                  bool requireNonNegative) noexcept;

// Parses /proc/cpuinfo in one pass for model name (or Hardware fallback),
// mean positive cpu MHz, and distinct physical core count.
void parseCpuInfo(std::string_view content, CpuInfoSummary& out) noexcept;

// Parses one /proc/net/route line for an IPv4 default route (destination and
// mask both "00000000").
[[nodiscard]] bool parseIpv4DefaultRoute(std::string_view line, std::string_view& outIface, uint64_t& outMetric,
                                         uint32_t& outFlags) noexcept;

// Parses one /proc/net/ipv6_route line for an IPv6 default route (32 zeros
// destination and "00" prefix length).
[[nodiscard]] bool parseIpv6DefaultRoute(std::string_view line, std::string_view& outIface, uint64_t& outMetric,
                                         uint32_t& outFlags) noexcept;

// Parses one /proc/diskstats line (at least 14 whitespace-delimited fields).
[[nodiscard]] bool parseDiskStatLine(std::string_view line, std::string_view& outDevice, uint64_t& outReadSectors,
                                     uint64_t& outWriteSectors) noexcept;

// Parses one /proc/self/mountinfo line into device major:minor, raw mount path,
// filesystem type, and mount source.
[[nodiscard]] bool parseMountInfoLine(std::string_view line, std::string_view& outDevId, std::string_view& outMountRaw,
                                      std::string_view& outFsType, std::string_view& outSource) noexcept;

// Returns true when fsType is a local disk filesystem tracked by storage stats.
[[nodiscard]] bool isLocalFilesystem(std::string_view fsType) noexcept;

// Parses the first whitespace-delimited non-negative finite double from
// /proc/uptime.
[[nodiscard]] bool parseUptimeSeconds(std::string_view content, double& outSeconds) noexcept;

// Parses a trimmed finite non-negative double and divides by divisor.
[[nodiscard]] bool parseNonNegativeDouble(std::string_view content, double divisor, double& outValue) noexcept;

// Parses a trimmed unsigned 64-bit integer in base 10.
[[nodiscard]] bool parseUint64(std::string_view content, uint64_t& outValue) noexcept;

// Matches DRM card directory names ("card" followed by one or more ASCII digits).
[[nodiscard]] bool isDrmCardName(QStringView name) noexcept;

} // namespace PhosphorShell::ProcParser
