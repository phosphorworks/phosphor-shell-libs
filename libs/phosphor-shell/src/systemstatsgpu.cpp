// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include "systemstatsgpu_p.h"
#include "procparser.h"
#include <QDir>
#include <QFile>
#include <QLibrary>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace PhosphorShell {
namespace {
QByteArray readGpuFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(65536).trimmed() : QByteArray{};
}
double sensor(const QString& path, double divisor = 1)
{
    const QByteArray raw = readGpuFile(path);
    double value = -1.0;
    return ProcParser::parseNonNegativeDouble(std::string_view(raw.constData(), static_cast<std::size_t>(raw.size())),
                                              divisor, value)
        ? value
        : -1.0;
}
QVariantMap emptyGpu(const QString& id, const QString& name)
{
    return {{QStringLiteral("id"), id},
            {QStringLiteral("name"), name},
            {QStringLiteral("usage"), -1.0},
            {QStringLiteral("memoryUsed"), -1.0},
            {QStringLiteral("memoryTotal"), -1.0},
            {QStringLiteral("temperature"), -1.0},
            {QStringLiteral("power"), -1.0},
            {QStringLiteral("clock"), -1.0},
            {QStringLiteral("encode"), -1.0},
            {QStringLiteral("decode"), -1.0}};
}
} // namespace
struct SystemStatsGpu::Private
{
    // Stable, unversioned NVML C ABI. Load the driver's library at runtime so the
    // shell has no build-time CUDA SDK or proprietary driver dependency.
    // https://docs.nvidia.com/deploy/nvml-api/api/group__nvmlDeviceQueries.html
    struct nvmlDevice_st;
    using Device = nvmlDevice_st*;
    struct Utilization
    {
        unsigned int gpu;
        unsigned int memory;
    };
    struct Memory
    {
        unsigned long long total;
        unsigned long long free;
        unsigned long long used;
    };

    QString sys;
    QLibrary nvml{QStringLiteral("libnvidia-ml.so.1")};
    bool initialized = false;
    bool initAttempted = false;
    int (*countFn)(unsigned int*) = nullptr;
    int (*handleFn)(unsigned int, Device*) = nullptr;
    int (*nameFn)(Device, char*, unsigned int) = nullptr;
    int (*uuidFn)(Device, char*, unsigned int) = nullptr;
    int (*usageFn)(Device, Utilization*) = nullptr;
    int (*memoryFn)(Device, Memory*) = nullptr;
    int (*temperatureFn)(Device, unsigned int, unsigned int*) = nullptr;
    int (*clockFn)(Device, unsigned int, unsigned int*) = nullptr;
    int (*powerFn)(Device, unsigned int*) = nullptr;
    int (*encodeFn)(Device, unsigned int*, unsigned int*) = nullptr;
    int (*decodeFn)(Device, unsigned int*, unsigned int*) = nullptr;
    int (*shutdownFn)() = nullptr;
    template<typename F>
    F resolve(const char* name)
    {
        return reinterpret_cast<F>(nvml.resolve(name));
    }
    QVariantList nvidia()
    {
        QVariantList result;
        if (!initialized && !initAttempted) {
            initAttempted = true;
            auto init = resolve<int (*)()>("nvmlInit_v2");
            initialized = init && init() == 0;
            if (initialized) {
                countFn = resolve<int (*)(unsigned int*)>("nvmlDeviceGetCount_v2");
                handleFn = resolve<int (*)(unsigned int, Device*)>("nvmlDeviceGetHandleByIndex_v2");
                nameFn = resolve<int (*)(Device, char*, unsigned int)>("nvmlDeviceGetName");
                uuidFn = resolve<int (*)(Device, char*, unsigned int)>("nvmlDeviceGetUUID");
                usageFn = resolve<int (*)(Device, Utilization*)>("nvmlDeviceGetUtilizationRates");
                memoryFn = resolve<int (*)(Device, Memory*)>("nvmlDeviceGetMemoryInfo");
                temperatureFn = resolve<int (*)(Device, unsigned int, unsigned int*)>("nvmlDeviceGetTemperature");
                clockFn = resolve<int (*)(Device, unsigned int, unsigned int*)>("nvmlDeviceGetClockInfo");
                powerFn = resolve<int (*)(Device, unsigned int*)>("nvmlDeviceGetPowerUsage");
                encodeFn = resolve<int (*)(Device, unsigned int*, unsigned int*)>("nvmlDeviceGetEncoderUtilization");
                decodeFn = resolve<int (*)(Device, unsigned int*, unsigned int*)>("nvmlDeviceGetDecoderUtilization");
                shutdownFn = resolve<int (*)()>("nvmlShutdown");
            }
        }
        if (!initialized)
            return result;
        unsigned int count = 0;
        if (!countFn || !handleFn || countFn(&count) != 0)
            return result;
        for (unsigned int i = 0; i < std::min(count, 32u); ++i) {
            Device device = nullptr;
            if (handleFn(i, &device) != 0)
                continue;
            char name[128]{};
            if (nameFn)
                nameFn(device, name, sizeof(name));
            char uuid[96]{};
            const auto id = uuidFn && uuidFn(device, uuid, sizeof(uuid)) == 0 ? QString::fromLatin1(uuid)
                                                                              : QStringLiteral("nvidia-%1").arg(i);
            auto gpu = emptyGpu(id, QString::fromUtf8(name[0] ? name : "NVIDIA GPU"));
            Utilization usage{};
            if (usageFn && usageFn(device, &usage) == 0 && usage.gpu <= 100)
                gpu[QStringLiteral("usage")] = double(usage.gpu);
            Memory memory{};
            if (memoryFn && memoryFn(device, &memory) == 0 && memory.used <= memory.total) {
                gpu[QStringLiteral("memoryUsed")] = double(memory.used);
                gpu[QStringLiteral("memoryTotal")] = double(memory.total);
            }
            unsigned int n = 0;
            if (temperatureFn && temperatureFn(device, 0, &n) == 0)
                gpu[QStringLiteral("temperature")] = double(n);
            if (clockFn && clockFn(device, 0, &n) == 0)
                gpu[QStringLiteral("clock")] = double(n);
            if (powerFn && powerFn(device, &n) == 0)
                gpu[QStringLiteral("power")] = double(n) / 1000;
            unsigned int period = 0;
            if (encodeFn && encodeFn(device, &n, &period) == 0 && n <= 100)
                gpu[QStringLiteral("encode")] = double(n);
            if (decodeFn && decodeFn(device, &n, &period) == 0 && n <= 100)
                gpu[QStringLiteral("decode")] = double(n);
            result.append(gpu);
        }
        return result;
    }
};
SystemStatsGpu::SystemStatsGpu(const QString& sysRoot)
    : d(std::make_unique<Private>())
{
    d->sys = sysRoot;
}
SystemStatsGpu::~SystemStatsGpu()
{
    if (d->initialized && d->shutdownFn) {
        d->shutdownFn();
    }
}
QVariantList SystemStatsGpu::sample()
{
    // Fixture roots must never fall through to the machine's GPU driver.
    QVariantList result;
    const QDir drm(d->sys + QStringLiteral("/class/drm"));
    const auto cards = drm.entryList({QStringLiteral("card*")}, QDir::Dirs, QDir::Name);
    bool nvidiaRead = false;
    bool haveNvidia = false;
    for (const QString& card : cards) {
        if (!ProcParser::isDrmCardName(card))
            continue;
        const auto path = drm.filePath(card + QStringLiteral("/device"));
        const auto vendor = readGpuFile(path + QStringLiteral("/vendor"));
        if (vendor == "0x10de" && d->sys == QLatin1String("/sys")) {
            if (!nvidiaRead) {
                const auto devices = d->nvidia();
                haveNvidia = !devices.isEmpty();
                result += devices;
                nvidiaRead = true;
            }
            if (haveNvidia)
                continue;
        }
        auto name = QString::fromUtf8(readGpuFile(path + QStringLiteral("/product_name")));
        if (name.isEmpty())
            name = QString::fromUtf8(vendor == "0x1002"       ? "AMD GPU"
                                         : vendor == "0x8086" ? "Intel GPU"
                                         : vendor == "0x10de" ? "NVIDIA GPU"
                                                              : "GPU");
        auto gpu = emptyGpu(card, name);
        const double usage = sensor(path + QStringLiteral("/gpu_busy_percent"));
        gpu[QStringLiteral("usage")] = usage <= 100 ? usage : -1;
        gpu[QStringLiteral("memoryUsed")] = sensor(path + QStringLiteral("/mem_info_vram_used"));
        gpu[QStringLiteral("memoryTotal")] = sensor(path + QStringLiteral("/mem_info_vram_total"));
        const QDir hwmon(path + QStringLiteral("/hwmon"));
        for (const auto& dir : hwmon.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const auto base = hwmon.filePath(dir);
            gpu[QStringLiteral("temperature")] = sensor(base + QStringLiteral("/temp1_input"), 1000);
            const double average = sensor(base + QStringLiteral("/power1_average"), 1000000);
            gpu[QStringLiteral("power")] =
                average >= 0 ? average : sensor(base + QStringLiteral("/power1_input"), 1000000);
            gpu[QStringLiteral("clock")] = sensor(base + QStringLiteral("/freq1_input"), 1000000);
            break;
        }
        result.append(gpu);
    }
    return result;
}
}
