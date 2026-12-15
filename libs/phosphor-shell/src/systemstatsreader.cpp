// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/SystemStatsReader.h>
#include <PhosphorShell/SystemUsage.h>

#include "procparser.h"
#include "systemstatsgpu_p.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStorageInfo>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>

namespace PhosphorShell {

namespace {

constexpr qint64 kMaxStatsReadBytes = 4 * 1024 * 1024;

std::string_view trimAscii(std::string_view view) noexcept
{
    std::size_t start = 0;
    while (start < view.size()
           && (view[start] == ' ' || view[start] == '\t' || view[start] == '\r' || view[start] == '\n')) {
        ++start;
    }
    std::size_t end = view.size();
    while (end > start
           && (view[end - 1] == ' ' || view[end - 1] == '\t' || view[end - 1] == '\r' || view[end - 1] == '\n')) {
        --end;
    }
    return view.substr(start, end - start);
}

std::string_view readStatsInto(const QString& path, QByteArray& buf)
{
    buf.resize(0);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    constexpr qint64 kChunk = 65536;
    while (buf.size() < kMaxStatsReadBytes) {
        const qint64 oldSize = buf.size();
        const qint64 freeCap = buf.capacity() - oldSize;
        const qint64 chunk = freeCap > 0 ? freeCap : kChunk;
        const qint64 toRead = std::min(chunk, kMaxStatsReadBytes - oldSize);
        buf.resize(oldSize + toRead);
        const qint64 got = file.read(buf.data() + oldSize, toRead);
        if (got <= 0) {
            buf.resize(oldSize);
            break;
        }
        buf.resize(oldSize + got);
    }
    return std::string_view(buf.constData(), static_cast<std::size_t>(buf.size()));
}

double numberAt(const QString& path, QByteArray& buf, double divisor = 1.0)
{
    double value = -1.0;
    return ProcParser::parseNonNegativeDouble(readStatsInto(path, buf), divisor, value) ? value : -1.0;
}

QString mountPath(std::string_view raw)
{
    QByteArray value(raw.data(), static_cast<qsizetype>(raw.size()));
    value.replace("\\040", " ").replace("\\011", "\t").replace("\\012", "\n").replace("\\134", "\\");
    return QString::fromUtf8(value);
}

QString interfaceAddress(const QString& name)
{
    ifaddrs* addresses = nullptr;
    if (getifaddrs(&addresses) != 0) {
        return {};
    }
    const QByteArray nameUtf8 = name.toUtf8();
    const std::string_view nameView(nameUtf8.constData(), static_cast<std::size_t>(nameUtf8.size()));
    QString result;
    for (auto* it = addresses; it; it = it->ifa_next) {
        if (!it->ifa_addr || !it->ifa_name || std::string_view(it->ifa_name) != nameView) {
            continue;
        }
        char text[INET6_ADDRSTRLEN]{};
        if (it->ifa_addr->sa_family == AF_INET) {
            auto* address = reinterpret_cast<sockaddr_in*>(it->ifa_addr);
            if (inet_ntop(AF_INET, &address->sin_addr, text, sizeof(text))) {
                result = QString::fromLatin1(text);
                break;
            }
        } else if (it->ifa_addr->sa_family == AF_INET6 && result.isEmpty()) {
            auto* address = reinterpret_cast<sockaddr_in6*>(it->ifa_addr);
            if (inet_ntop(AF_INET6, &address->sin6_addr, text, sizeof(text))) {
                result = QString::fromLatin1(text);
            }
        }
    }
    freeifaddrs(addresses);
    return result;
}

template<typename Fn>
void forEachLine(std::string_view content, Fn&& fn)
{
    std::size_t start = 0;
    const std::size_t len = content.size();
    while (start < len) {
        std::size_t end = content.find('\n', start);
        if (end == std::string_view::npos) {
            end = len;
        }
        fn(content.substr(start, end - start));
        start = end + 1;
    }
}

} // namespace

struct SystemStatsReader::Private
{
    struct CpuSlot
    {
        int index = -1;
        SystemUsage::CpuTotals totals;
    };

    static const SystemUsage::CpuTotals* findCpuSlot(const std::vector<CpuSlot>& cpuSlots, int index) noexcept
    {
        for (const CpuSlot& slot : cpuSlots) {
            if (slot.index == index) {
                return &slot.totals;
            }
        }
        return nullptr;
    }

    QString proc;
    QString sys;
    SystemStatsGpu gpu;
    QElapsedTimer clock;
    double previousTime = -1;
    std::vector<CpuSlot> previousCpu;
    std::vector<CpuSlot> currentCpuScratch;
    QString networkId;
    quint64 rx = 0;
    quint64 tx = 0;
    quint64 baseRx = 0;
    quint64 baseTx = 0;
    bool haveNetwork = false;
    QMap<QString, QPair<quint64, quint64>> previousDisks;
    double energy = -1;
    QByteArray readBuf;
    QByteArray auxBuf;

    Private(const QString& procRoot, const QString& sysRoot)
        : proc(procRoot)
        , sys(sysRoot)
        , gpu(sysRoot)
    {
        readBuf.reserve(65536);
        auxBuf.reserve(4096);
        clock.start();
    }

    QVariantMap cpu(double elapsed)
    {
        static const QString kUsage = QStringLiteral("usage");
        static const QString kTemperature = QStringLiteral("temperature");
        static const QString kPower = QStringLiteral("power");
        static const QString kClock = QStringLiteral("clock");
        static const QString kName = QStringLiteral("name");
        static const QString kCores = QStringLiteral("cores");
        static const QString kThreads = QStringLiteral("threads");
        static const QString kId = QStringLiteral("id");

        QVariantMap result{
            {kUsage, -1.0}, {kTemperature, -1.0},      {kPower, -1.0}, {kClock, -1.0}, {kName, QString()},
            {kCores, 0},    {kThreads, QVariantList{}}};

        currentCpuScratch.clear();
        QVariantList threads;
        const std::string_view statView = readStatsInto(proc + QStringLiteral("/stat"), readBuf);
        forEachLine(statView, [&](std::string_view line) {
            int index = -1;
            SystemUsage::CpuTotals totals;
            if (!ProcParser::parseCpuLine(line, true, index, totals.total, totals.idle)) {
                return;
            }
            // Overwrite if duplicate cpu index appears, matching QMap semantics.
            bool updated = false;
            for (CpuSlot& slot : currentCpuScratch) {
                if (slot.index == index) {
                    slot.totals = totals;
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                currentCpuScratch.push_back(CpuSlot{index, totals});
            }
            const SystemUsage::CpuTotals* prev = elapsed > 0 ? findCpuSlot(previousCpu, index) : nullptr;
            const int usage = prev ? SystemUsage::cpuPercentBetween(*prev, totals) : -1;
            if (index == -1) {
                result[kUsage] = usage;
            } else {
                threads.append(QVariantMap{{kId, index}, {kUsage, usage}});
            }
        });
        std::swap(previousCpu, currentCpuScratch);
        result[kThreads] = threads;

        ProcParser::CpuInfoSummary cpuInfo;
        ProcParser::parseCpuInfo(readStatsInto(proc + QStringLiteral("/cpuinfo"), readBuf), cpuInfo);
        if (!cpuInfo.modelName.empty()) {
            result[kName] =
                QString::fromUtf8(cpuInfo.modelName.data(), static_cast<qsizetype>(cpuInfo.modelName.size()));
        }
        result[kCores] = cpuInfo.physicalCores;
        if (cpuInfo.avgMhz > 0.0) {
            result[kClock] = cpuInfo.avgMhz;
        }

        const QDir hwmon(sys + QStringLiteral("/class/hwmon"));
        for (const auto& dir : hwmon.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const auto path = hwmon.filePath(dir);
            const std::string_view trimmedName = trimAscii(readStatsInto(path + QStringLiteral("/name"), auxBuf));
            if (trimmedName != "coretemp" && trimmedName != "k10temp" && trimmedName != "zenpower"
                && trimmedName != "cpu_thermal") {
                continue;
            }
            for (const auto& input : QDir(path).entryList({QStringLiteral("temp*_input")}, QDir::Files)) {
                const double temperature = numberAt(path + QLatin1Char('/') + input, auxBuf, 1000.0);
                if (temperature <= 150.0) {
                    result[kTemperature] = std::max(result.value(kTemperature).toDouble(), temperature);
                }
            }
        }

        const auto rapl = sys + QStringLiteral("/class/powercap/intel-rapl:0");
        const double joules = numberAt(rapl + QStringLiteral("/energy_uj"), auxBuf, 1000000.0);
        if (joules >= 0.0 && energy >= 0.0 && elapsed > 0.0) {
            double delta = joules - energy;
            if (delta < 0.0) {
                const double max = numberAt(rapl + QStringLiteral("/max_energy_range_uj"), auxBuf, 1000000.0);
                if (max > energy) {
                    delta += max;
                }
            }
            if (delta >= 0.0) {
                result[kPower] = delta / elapsed;
            }
        }
        energy = joules;
        return result;
    }

    QVariantMap network(double elapsed)
    {
        QVariantMap result{{QStringLiteral("connected"), false},  {QStringLiteral("interface"), QString()},
                           {QStringLiteral("wireless"), false},   {QStringLiteral("down"), -1.0},
                           {QStringLiteral("up"), -1.0},          {QStringLiteral("speed"), -1.0},
                           {QStringLiteral("received"), -1.0},    {QStringLiteral("sent"), -1.0},
                           {QStringLiteral("address"), QString()}};
        QString selected;
        quint64 bestMetric = std::numeric_limits<quint64>::max();

        auto isUp = [&](const QString& id) {
            const std::string_view state = trimAscii(
                readStatsInto(sys + QStringLiteral("/class/net/") + id + QStringLiteral("/operstate"), auxBuf));
            return state == "up" || state == "unknown";
        };

        forEachLine(readStatsInto(proc + QStringLiteral("/net/route"), readBuf), [&](std::string_view line) {
            std::string_view iface;
            uint64_t metric = 0;
            uint32_t flags = 0;
            if (!ProcParser::parseIpv4DefaultRoute(line, iface, metric, flags)) {
                return;
            }
            if ((flags & 1u) == 0u || metric >= bestMetric) {
                return;
            }
            const QString id = QString::fromUtf8(iface.data(), static_cast<qsizetype>(iface.size()));
            if (isUp(id)) {
                selected = id;
                bestMetric = metric;
            }
        });

        if (selected.isEmpty()) {
            forEachLine(readStatsInto(proc + QStringLiteral("/net/ipv6_route"), readBuf), [&](std::string_view line) {
                std::string_view iface;
                uint64_t metric = 0;
                uint32_t flags = 0;
                if (!ProcParser::parseIpv6DefaultRoute(line, iface, metric, flags)) {
                    return;
                }
                if ((flags & 1u) == 0u || metric >= bestMetric || iface == "lo") {
                    return;
                }
                const QString id = QString::fromUtf8(iface.data(), static_cast<qsizetype>(iface.size()));
                if (isUp(id)) {
                    selected = id;
                    bestMetric = metric;
                }
            });
        }

        if (selected.isEmpty()) {
            for (const auto& id :
                 QDir(sys + QStringLiteral("/class/net")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                if (id != QLatin1String("lo")
                    && QFileInfo::exists(sys + QStringLiteral("/class/net/") + id + QStringLiteral("/device"))
                    && isUp(id)) {
                    selected = id;
                    break;
                }
            }
        }

        if (selected.isEmpty()) {
            haveNetwork = false;
            networkId.clear();
            return result;
        }
        result[QStringLiteral("interface")] = selected;
        result[QStringLiteral("connected")] = true;
        const auto path = sys + QStringLiteral("/class/net/") + selected;
        result[QStringLiteral("wireless")] = QFileInfo::exists(path + QStringLiteral("/wireless"));
        result[QStringLiteral("speed")] = numberAt(path + QStringLiteral("/speed"), auxBuf);
        if (sys == QLatin1String("/sys")) {
            result[QStringLiteral("address")] = interfaceAddress(selected);
        }
        uint64_t currentRx = 0;
        uint64_t currentTx = 0;
        const bool rxOk =
            ProcParser::parseUint64(readStatsInto(path + QStringLiteral("/statistics/rx_bytes"), auxBuf), currentRx);
        const bool txOk =
            ProcParser::parseUint64(readStatsInto(path + QStringLiteral("/statistics/tx_bytes"), auxBuf), currentTx);
        if (!rxOk || !txOk) {
            haveNetwork = false;
            return result;
        }
        const bool continuous = haveNetwork && networkId == selected && currentRx >= rx && currentTx >= tx;
        if (!continuous) {
            baseRx = currentRx;
            baseTx = currentTx;
        } else if (elapsed > 0) {
            result[QStringLiteral("down")] = SystemStatsReader::counterRate(rx, currentRx, elapsed);
            result[QStringLiteral("up")] = SystemStatsReader::counterRate(tx, currentTx, elapsed);
        }
        result[QStringLiteral("received")] = double(currentRx - baseRx);
        result[QStringLiteral("sent")] = double(currentTx - baseTx);
        networkId = selected;
        rx = currentRx;
        tx = currentTx;
        haveNetwork = true;
        return result;
    }

    QVariantMap storage(double elapsed)
    {
        QVariantList drives;
        QSet<QByteArray> devices;
        forEachLine(readStatsInto(proc + QStringLiteral("/self/mountinfo"), readBuf), [&](std::string_view line) {
            std::string_view devId;
            std::string_view mountRaw;
            std::string_view fsType;
            std::string_view source;
            if (!ProcParser::parseMountInfoLine(line, devId, mountRaw, fsType, source)
                || !ProcParser::isLocalFilesystem(fsType)) {
                return;
            }
            const QByteArray devKey(devId.data(), static_cast<qsizetype>(devId.size()));
            // Exclude container bind mounts and duplicate Btrfs subvolumes.
            if (devices.contains(devKey)) {
                return;
            }
            devices.insert(devKey);
            if (proc != QLatin1String("/proc")) {
                return;
            }
            const QString mount = mountPath(mountRaw);
            const QStorageInfo volume(mount);
            if (!volume.isValid() || !volume.isReady() || volume.bytesTotal() <= 0) {
                return;
            }
            const double total = volume.bytesTotal();
            const double free = std::clamp(double(volume.bytesAvailable()), 0.0, total);
            drives.append(QVariantMap{
                {QStringLiteral("mount"), mount},
                {QStringLiteral("name"), volume.name()},
                {QStringLiteral("device"), QString::fromUtf8(source.data(), static_cast<qsizetype>(source.size()))},
                {QStringLiteral("total"), total},
                {QStringLiteral("free"), free},
                {QStringLiteral("used"), total - free},
                {QStringLiteral("usage"), (total - free) / total * 100.0}});
        });

        QMap<QString, QPair<quint64, quint64>> disks;
        double read = 0.0;
        double write = 0.0;
        bool haveRate = false;
        forEachLine(readStatsInto(proc + QStringLiteral("/diskstats"), readBuf), [&](std::string_view line) {
            std::string_view dev;
            uint64_t readSectors = 0;
            uint64_t writeSectors = 0;
            if (!ProcParser::parseDiskStatLine(line, dev, readSectors, writeSectors)) {
                return;
            }
            const QString id = QString::fromUtf8(dev.data(), static_cast<qsizetype>(dev.size()));
            if (!QFileInfo::exists(sys + QStringLiteral("/block/") + id + QStringLiteral("/device"))) {
                return;
            }
            disks[id] = {readSectors, writeSectors};
            const auto prevIt = previousDisks.constFind(id);
            if (prevIt == previousDisks.constEnd() || elapsed <= 0) {
                return;
            }
            const double r = SystemStatsReader::counterRate(prevIt.value().first, readSectors, elapsed);
            const double w = SystemStatsReader::counterRate(prevIt.value().second, writeSectors, elapsed);
            if (r >= 0 && w >= 0) {
                read += r * 512.0;
                write += w * 512.0;
                haveRate = true;
            }
        });
        previousDisks = std::move(disks);
        return {{QStringLiteral("drives"), drives},
                {QStringLiteral("read"), haveRate ? read : -1.0},
                {QStringLiteral("write"), haveRate ? write : -1.0}};
    }
};

SystemStatsReader::SystemStatsReader(const QString& procRoot, const QString& sysRoot)
    : d(std::make_unique<Private>(procRoot, sysRoot))
{
}

SystemStatsReader::~SystemStatsReader() = default;

void SystemStatsReader::resetRates()
{
    d->previousTime = -1;
    d->previousCpu.clear();
    d->previousDisks.clear();
    d->energy = -1;
}

double SystemStatsReader::counterRate(quint64 previous, quint64 current, double seconds)
{
    return std::isfinite(seconds) && seconds > 0 && current >= previous ? double(current - previous) / seconds : -1;
}

QVariantMap SystemStatsReader::memoryFrom(const QByteArray& content)
{
    static const QString kTotal = QStringLiteral("total");
    static const QString kUsed = QStringLiteral("used");
    static const QString kAvailable = QStringLiteral("available");
    static const QString kFree = QStringLiteral("free");
    static const QString kCached = QStringLiteral("cached");
    static const QString kUsage = QStringLiteral("usage");
    static const QString kSwapUsed = QStringLiteral("swapUsed");
    static const QString kSwapTotal = QStringLiteral("swapTotal");

    QVariantMap result{{kTotal, -1.0},  {kUsed, -1.0},  {kAvailable, -1.0}, {kFree, -1.0},
                       {kCached, -1.0}, {kUsage, -1.0}, {kSwapUsed, -1.0},  {kSwapTotal, -1.0}};

    ProcParser::MemInfoSnapshot snap;
    ProcParser::parseMemInfo(std::string_view(content.constData(), static_cast<std::size_t>(content.size())), snap,
                             false, true);
    if (!snap.hasTotal || !snap.hasAvailable || snap.totalKb <= 0.0 || snap.availableKb > snap.totalKb) {
        return result;
    }

    const double total = snap.totalKb * 1024.0;
    const double available = snap.availableKb * 1024.0;
    result[kTotal] = total;
    result[kAvailable] = available;
    result[kUsed] = total - available;
    result[kUsage] = (total - available) / total * 100.0;
    if (snap.hasFree && snap.freeKb <= snap.availableKb) {
        const double freeBytes = snap.freeKb * 1024.0;
        result[kFree] = freeBytes;
        // The reclaimable part of MemAvailable forms a disjoint breakdown.
        result[kCached] = available - freeBytes;
    }
    if (snap.hasSwapTotal && snap.hasSwapFree && snap.swapFreeKb <= snap.swapTotalKb) {
        const double swapTotalBytes = snap.swapTotalKb * 1024.0;
        result[kSwapTotal] = swapTotalBytes;
        result[kSwapUsed] = swapTotalBytes - snap.swapFreeKb * 1024.0;
    }
    return result;
}

QVariantMap SystemStatsReader::sample()
{
    const double now = d->clock.elapsed() / 1000.0;
    const double elapsed = d->previousTime < 0 ? -1.0 : now - d->previousTime;
    const auto storage = d->storage(elapsed);
    double uptime = -1.0;
    const bool uptimeOk =
        ProcParser::parseUptimeSeconds(readStatsInto(d->proc + QStringLiteral("/uptime"), d->auxBuf), uptime);
    const QVariantMap cpuMap = d->cpu(elapsed);
    const std::string_view memView = readStatsInto(d->proc + QStringLiteral("/meminfo"), d->readBuf);
    const QVariantMap memMap =
        memoryFrom(QByteArray::fromRawData(memView.data(), static_cast<qsizetype>(memView.size())));
    QVariantMap result{{QStringLiteral("cpu"), cpuMap},
                       {QStringLiteral("memory"), memMap},
                       {QStringLiteral("network"), d->network(elapsed)},
                       {QStringLiteral("gpus"), d->gpu.sample()},
                       {QStringLiteral("storage"), storage},
                       {QStringLiteral("uptime"), uptimeOk ? uptime : -1.0}};
    d->previousTime = now;
    return result;
}

} // namespace PhosphorShell
