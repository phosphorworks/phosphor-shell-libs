// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "procparser.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>

namespace PhosphorShell::ProcParser {

namespace {

constexpr bool isAsciiSpace(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

constexpr std::string_view trimAscii(std::string_view s) noexcept
{
    std::size_t start = 0;
    while (start < s.size() && isAsciiSpace(s[start])) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && isAsciiSpace(s[end - 1])) {
        --end;
    }
    return s.substr(start, end - start);
}

inline bool nextToken(std::string_view line, std::size_t& pos, std::string_view& out) noexcept
{
    const std::size_t n = line.size();
    while (pos < n && isAsciiSpace(line[pos])) {
        ++pos;
    }
    if (pos >= n) {
        return false;
    }
    const std::size_t start = pos;
    while (pos < n && !isAsciiSpace(line[pos])) {
        ++pos;
    }
    out = line.substr(start, pos - start);
    return true;
}

inline bool parseDoubleToken(std::string_view token, double& out) noexcept
{
    if (token.empty()) {
        return false;
    }
    // std::from_chars does not accept leading '+' whereas QByteArray::toDouble does.
    if (token.front() == '+') {
        token.remove_prefix(1);
        if (token.empty() || token.front() == '-' || token.front() == '+') {
            return false;
        }
    }
    double val = 0.0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), val);
    if (ec != std::errc{} || ptr != token.data() + token.size() || !std::isfinite(val)) {
        return false;
    }
    out = val;
    return true;
}

inline bool parseUint64Token(std::string_view token, int base, uint64_t& out) noexcept
{
    if (token.empty()) {
        return false;
    }
    uint64_t val = 0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), val, base);
    if (ec != std::errc{} || ptr != token.data() + token.size()) {
        return false;
    }
    out = val;
    return true;
}

inline bool parseUint32Token(std::string_view token, int base, uint32_t& out) noexcept
{
    if (token.empty()) {
        return false;
    }
    uint32_t val = 0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), val, base);
    if (ec != std::errc{} || ptr != token.data() + token.size()) {
        return false;
    }
    out = val;
    return true;
}

inline uint64_t packCoreIdentity(std::string_view pkg, std::string_view core) noexcept
{
    // Prefer exact numeric packing for standard Linux physical/core IDs.
    // Bit 63 is reserved for the FNV-1a fallback so numeric and hashed IDs never overlap.
    uint32_t pkgNum = 0;
    uint32_t coreNum = 0;
    const bool pkgOk = pkg.empty() || (parseUint32Token(pkg, 10, pkgNum) && pkgNum < 0x7FFF0000u);
    if (pkgOk && parseUint32Token(core, 10, coreNum)) {
        const uint64_t high = pkg.empty() ? 0x7FFF0000ull : static_cast<uint64_t>(pkgNum);
        return (high << 32) | static_cast<uint64_t>(coreNum);
    }
    // Fallback FNV-1a 64-bit hash with bit 63 set to avoid colliding with small numeric IDs.
    uint64_t hash = 14695981039346656037ull;
    for (const char c : pkg) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ull;
    }
    hash ^= static_cast<unsigned char>(':');
    hash *= 1099511628211ull;
    for (const char c : core) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ull;
    }
    return hash | (1ull << 63);
}

} // namespace

bool parseCpuLine(std::string_view line, bool allowPerCore, int& outCpuIndex, double& outTotal,
                  double& outIdle) noexcept
{
    if (!allowPerCore && !line.starts_with("cpu ")) {
        return false;
    }

    std::size_t pos = 0;
    std::string_view label;
    if (!nextToken(line, pos, label) || !label.starts_with("cpu")) {
        return false;
    }

    int index = -1;
    if (label.size() > 3) {
        if (!allowPerCore) {
            return false;
        }
        const std::string_view suffix = label.substr(3);
        int parsed = -1;
        const auto [ptr, ec] = std::from_chars(suffix.data(), suffix.data() + suffix.size(), parsed, 10);
        if (ec != std::errc{} || ptr != suffix.data() + suffix.size() || parsed < 0) {
            return false;
        }
        index = parsed;
    }

    double total = 0.0;
    double idle = 0.0;
    int fieldCount = 0;
    std::string_view tok;
    while (fieldCount < 8 && nextToken(line, pos, tok)) {
        ++fieldCount;
        // Stop counting after steal (field 8): guest and guest_nice are already
        // included in user and nice by the Linux kernel.
        double val = 0.0;
        if (!parseDoubleToken(tok, val)) {
            return false;
        }
        total += val;
        if (fieldCount == 4 || fieldCount == 5) {
            idle += val;
        }
    }
    if (fieldCount < 4 || !std::isfinite(total) || !std::isfinite(idle)) {
        return false;
    }
    outCpuIndex = index;
    outTotal = total;
    outIdle = idle;
    return true;
}

void parseMemInfo(std::string_view content, MemInfoSnapshot& out, bool stopAfterBasic, bool requireNonNegative) noexcept
{
    out = MemInfoSnapshot{};
    std::size_t lineStart = 0;
    const std::size_t len = content.size();
    while (lineStart < len) {
        std::size_t lineEnd = content.find('\n', lineStart);
        if (lineEnd == std::string_view::npos) {
            lineEnd = len;
        }
        const std::string_view line = content.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1;

        std::size_t pos = 0;
        std::string_view key;
        if (!nextToken(line, pos, key) || key.size() < 8 || key.back() != ':') {
            continue;
        }

        double* target = nullptr;
        bool* flag = nullptr;
        if (key == "MemTotal:") {
            target = &out.totalKb;
            flag = &out.hasTotal;
        } else if (key == "MemAvailable:") {
            target = &out.availableKb;
            flag = &out.hasAvailable;
        } else if (!stopAfterBasic) {
            if (key == "MemFree:") {
                target = &out.freeKb;
                flag = &out.hasFree;
            } else if (key == "SwapTotal:") {
                target = &out.swapTotalKb;
                flag = &out.hasSwapTotal;
            } else if (key == "SwapFree:") {
                target = &out.swapFreeKb;
                flag = &out.hasSwapFree;
            }
        }
        if (!target) {
            continue;
        }

        std::string_view numTok;
        double val = 0.0;
        if (!nextToken(line, pos, numTok) || !parseDoubleToken(numTok, val)) {
            continue;
        }
        if (requireNonNegative && val < 0.0) {
            continue;
        }
        *target = val;
        *flag = true;

        if (stopAfterBasic) {
            if (out.hasTotal && out.hasAvailable) {
                return;
            }
        } else if (out.hasTotal && out.hasAvailable && out.hasFree && out.hasSwapTotal && out.hasSwapFree) {
            return;
        }
    }
}

void parseCpuInfo(std::string_view content, CpuInfoSummary& out) noexcept
{
    out = CpuInfoSummary{};

    constexpr std::size_t kMaxTrackedCores = 512;
    std::array<uint64_t, kMaxTrackedCores> seenCores{};
    std::size_t uniqueCores = 0;

    std::string_view package;
    std::string_view core;
    double freqSum = 0.0;
    int freqCount = 0;

    const auto finishCore = [&]() noexcept {
        if (!core.empty()) {
            const uint64_t id = packCoreIdentity(package, core);
            bool found = false;
            for (std::size_t i = 0; i < uniqueCores; ++i) {
                if (seenCores[i] == id) {
                    found = true;
                    break;
                }
            }
            if (!found && uniqueCores < kMaxTrackedCores) {
                seenCores[uniqueCores++] = id;
            }
        }
        package = {};
        core = {};
    };

    std::size_t lineStart = 0;
    const std::size_t len = content.size();
    while (lineStart < len) {
        std::size_t lineEnd = content.find('\n', lineStart);
        if (lineEnd == std::string_view::npos) {
            lineEnd = len;
        }
        const std::string_view line = content.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1;

        if (trimAscii(line).empty()) {
            finishCore();
            continue;
        }
        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        const std::string_view key = trimAscii(line.substr(0, colon));
        const std::string_view value = trimAscii(line.substr(colon + 1));
        if (key == "model name" || (key == "Hardware" && out.modelName.empty())) {
            out.modelName = value;
        } else if (key == "physical id") {
            package = value;
        } else if (key == "core id") {
            core = value;
        } else if (key == "cpu MHz") {
            double mhz = 0.0;
            if (parseDoubleToken(value, mhz) && mhz > 0.0) {
                freqSum += mhz;
                ++freqCount;
            }
        }
    }
    finishCore();

    out.physicalCores = uniqueCores == 0 ? -1 : static_cast<int>(uniqueCores);
    out.avgMhz = freqCount > 0 ? (freqSum / freqCount) : -1.0;
}

bool parseIpv4DefaultRoute(std::string_view line, std::string_view& outIface, uint64_t& outMetric,
                           uint32_t& outFlags) noexcept
{
    std::size_t pos = 0;
    std::string_view fields[8];
    for (int i = 0; i < 8; ++i) {
        if (!nextToken(line, pos, fields[i])) {
            return false;
        }
    }
    if (fields[1] != "00000000" || fields[7] != "00000000") {
        return false;
    }
    uint64_t metric = 0;
    if (!parseUint64Token(fields[6], 10, metric)) {
        return false;
    }
    uint32_t flags = 0;
    (void)parseUint32Token(fields[3], 16, flags);
    outIface = fields[0];
    outMetric = metric;
    outFlags = flags;
    return true;
}

bool parseIpv6DefaultRoute(std::string_view line, std::string_view& outIface, uint64_t& outMetric,
                           uint32_t& outFlags) noexcept
{
    static constexpr std::string_view kZeroAddr = "00000000000000000000000000000000";
    std::size_t pos = 0;
    std::string_view tok;
    std::string_view f0;
    std::string_view f1;
    std::string_view f5;
    std::string_view f8;
    std::string_view last;
    int count = 0;
    while (nextToken(line, pos, tok)) {
        if (count == 0) {
            f0 = tok;
        } else if (count == 1) {
            f1 = tok;
        } else if (count == 5) {
            f5 = tok;
        } else if (count == 8) {
            f8 = tok;
        }
        last = tok;
        ++count;
    }
    if (count < 10 || f0 != kZeroAddr || f1 != "00") {
        return false;
    }
    uint64_t metric = 0;
    if (!parseUint64Token(f5, 16, metric)) {
        return false;
    }
    uint32_t flags = 0;
    (void)parseUint32Token(f8, 16, flags);
    outIface = last;
    outMetric = metric;
    outFlags = flags;
    return true;
}

bool parseDiskStatLine(std::string_view line, std::string_view& outDevice, uint64_t& outReadSectors,
                       uint64_t& outWriteSectors) noexcept
{
    std::size_t pos = 0;
    std::string_view tok;
    std::string_view dev;
    std::string_view readTok;
    std::string_view writeTok;
    int count = 0;
    while (nextToken(line, pos, tok)) {
        if (count == 2) {
            dev = tok;
        } else if (count == 5) {
            readTok = tok;
        } else if (count == 9) {
            writeTok = tok;
        }
        ++count;
        if (count == 14) {
            break;
        }
    }
    if (count < 14) {
        return false;
    }
    uint64_t r = 0;
    uint64_t w = 0;
    if (!parseUint64Token(readTok, 10, r) || !parseUint64Token(writeTok, 10, w)) {
        return false;
    }
    outDevice = dev;
    outReadSectors = r;
    outWriteSectors = w;
    return true;
}

bool parseMountInfoLine(std::string_view line, std::string_view& outDevId, std::string_view& outMountRaw,
                        std::string_view& outFsType, std::string_view& outSource) noexcept
{
    // Fields in /proc/self/mountinfo are single-space delimited (spaces inside
    // paths are escaped as \040). Match QByteArray::split(' ') semantics.
    std::size_t start = 0;
    const std::size_t len = line.size();
    int idx = 0;
    int sepIdx = -1;
    bool haveSource = false;
    std::string_view devId;
    std::string_view mountRaw;
    std::string_view fsType;
    std::string_view source;

    while (start <= len) {
        std::size_t end = line.find(' ', start);
        if (end == std::string_view::npos) {
            end = len;
        }
        const std::string_view field = line.substr(start, end - start);
        if (sepIdx < 0 && field == "-") {
            if (idx < 6) {
                return false;
            }
            sepIdx = idx;
        } else if (idx == 2) {
            devId = field;
        } else if (idx == 4) {
            mountRaw = field;
        } else if (sepIdx >= 0) {
            if (idx == sepIdx + 1) {
                fsType = field;
            } else if (idx == sepIdx + 2) {
                source = field;
                haveSource = true;
                break;
            }
        }
        ++idx;
        if (end == len) {
            break;
        }
        start = end + 1;
    }

    if (sepIdx < 6 || !haveSource || fsType.empty()) {
        return false;
    }
    outDevId = devId;
    outMountRaw = mountRaw;
    outFsType = fsType;
    outSource = source;
    return true;
}

bool isLocalFilesystem(std::string_view fsType) noexcept
{
    static constexpr std::array<std::string_view, 10> kLocalTypes{
        "ext2", "ext3", "ext4", "btrfs", "xfs", "f2fs", "vfat", "exfat", "ntfs3", "zfs",
    };
    for (const std::string_view candidate : kLocalTypes) {
        if (fsType == candidate) {
            return true;
        }
    }
    return false;
}

bool parseUptimeSeconds(std::string_view content, double& outSeconds) noexcept
{
    std::size_t pos = 0;
    std::string_view first;
    double val = 0.0;
    if (!nextToken(content, pos, first) || !parseDoubleToken(first, val) || val < 0.0) {
        return false;
    }
    outSeconds = val;
    return true;
}

bool parseNonNegativeDouble(std::string_view content, double divisor, double& outValue) noexcept
{
    if (!(divisor > 0.0) || !std::isfinite(divisor)) {
        return false;
    }
    double val = 0.0;
    if (!parseDoubleToken(trimAscii(content), val) || val < 0.0) {
        return false;
    }
    const double scaled = val / divisor;
    if (!std::isfinite(scaled)) {
        return false;
    }
    outValue = scaled;
    return true;
}

bool parseUint64(std::string_view content, uint64_t& outValue) noexcept
{
    return parseUint64Token(trimAscii(content), 10, outValue);
}

bool isDrmCardName(QStringView name) noexcept
{
    if (name.size() < 5 || !name.startsWith(u"card")) {
        return false;
    }
    const char16_t* const data = name.utf16();
    for (qsizetype i = 4; i < name.size(); ++i) {
        if (data[i] < u'0' || data[i] > u'9') {
            return false;
        }
    }
    return true;
}

} // namespace PhosphorShell::ProcParser
