// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceBrightness/BrightnessStore.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace PhosphorServiceBrightness {

namespace {

constexpr std::string_view kKbdBacklightFunction = "kbd_backlight";

constexpr bool isAsciiSpace(char ch) noexcept
{
    return ch == ' ' || ch == '\t' || ch == '\v' || ch == '\f';
}

QString joinSysfsPath(const QString& dir, QLatin1StringView leaf)
{
    if (dir.isEmpty() || dir.endsWith(QLatin1Char('/'))) {
        return dir + leaf;
    }
    return dir + QLatin1Char('/') + leaf;
}

std::string joinUtf8Path(std::string_view dir, std::string_view leaf)
{
    std::string out;
    out.reserve(dir.size() + 1 + leaf.size());
    out.append(dir);
    if (!out.empty() && out.back() != '/') {
        out.push_back('/');
    }
    out.append(leaf);
    return out;
}

bool isDirectoryOrSymlinkToDir(const dirent* entry, const std::string& fullPath) noexcept
{
    if (entry->d_type == DT_DIR) {
        return true;
    }
    if (entry->d_type != DT_LNK && entry->d_type != DT_UNKNOWN) {
        return false;
    }
    struct stat st{};
    return ::stat(fullPath.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

struct DirCloser
{
    void operator()(DIR* d) const noexcept
    {
        if (d) {
            ::closedir(d);
        }
    }
};

void scanSysfsSubdir(const std::string& classDir, bool filterKbdBacklight, std::vector<std::string>& outNames)
{
    outNames.clear();
    std::unique_ptr<DIR, DirCloser> dir(::opendir(classDir.c_str()));
    if (!dir) {
        return;
    }

    std::string fullPath;
    fullPath.reserve(classDir.size() + 64);

    while (const dirent* ent = ::readdir(dir.get())) {
        const std::string_view name(ent->d_name);
        if (name == "." || name == "..") {
            continue;
        }
        if (filterKbdBacklight && !BrightnessStore::isKbdBacklightName(name)) {
            continue;
        }
        fullPath.assign(classDir);
        if (!fullPath.empty() && fullPath.back() != '/') {
            fullPath.push_back('/');
        }
        fullPath.append(name);
        if (!isDirectoryOrSymlinkToDir(ent, fullPath)) {
            continue;
        }
        outNames.emplace_back(name);
    }
    dir.reset();

    std::sort(outNames.begin(), outNames.end());
}

} // namespace

bool BrightnessStore::isKbdBacklightName(std::string_view name) noexcept
{
    const std::size_t colon = name.rfind(':');
    if (colon == std::string_view::npos) {
        return false;
    }
    return name.substr(colon + 1) == kKbdBacklightFunction;
}

bool BrightnessStore::readSysfsIntFile(const char* path, int32_t& outValue) noexcept
{
    if (!path || path[0] == '\0') {
        return false;
    }
    int fd = -1;
    do {
        fd = ::open(path, O_RDONLY | O_CLOEXEC);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) {
        return false;
    }

    std::array<char, 64> buf{};
    std::size_t total = 0;
    bool sawLineEnd = false;
    while (total < buf.size()) {
        const ssize_t n = ::read(fd, buf.data() + total, buf.size() - total);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            ::close(fd);
            return false;
        }
        if (n == 0) {
            sawLineEnd = true;
            break;
        }
        const std::size_t chunk = static_cast<std::size_t>(n);
        if (std::memchr(buf.data() + total, '\n', chunk) != nullptr) {
            total += chunk;
            sawLineEnd = true;
            break;
        }
        total += chunk;
    }
    if (!sawLineEnd) {
        char extra = '\0';
        ssize_t n = 0;
        do {
            n = ::read(fd, &extra, 1);
        } while (n < 0 && errno == EINTR);
        ::close(fd);
        if (n != 0 && !(n == 1 && extra == '\n')) {
            return false;
        }
    } else {
        ::close(fd);
    }

    const char* begin = buf.data();
    const char* end = buf.data() + total;
    if (const auto* nl = static_cast<const char*>(std::memchr(begin, '\n', total))) {
        end = nl;
    }
    while (begin < end && (isAsciiSpace(*begin) || *begin == '\r')) {
        ++begin;
    }
    while (end > begin && (isAsciiSpace(*(end - 1)) || *(end - 1) == '\r')) {
        --end;
    }
    if (begin == end) {
        return false;
    }

    int32_t parsed = 0;
    const auto [ptr, ec] = std::from_chars(begin, end, parsed, 10);
    if (ec != std::errc{} || ptr != end) {
        return false;
    }
    outValue = parsed;
    return true;
}

int32_t BrightnessStore::clampBrightness(int32_t value, int32_t maxBrightness) noexcept
{
    if (maxBrightness <= 0) {
        return 0;
    }
    return std::clamp(value, int32_t(0), maxBrightness);
}

bool BrightnessStore::percentageToBrightness(double percentage, int32_t maxBrightness, int32_t& outBrightness) noexcept
{
    if (maxBrightness <= 0 || !std::isfinite(percentage)) {
        return false;
    }
    const double clamped = std::clamp(percentage, 0.0, 1.0);
    const double scaled = clamped * static_cast<double>(maxBrightness);
    outBrightness = std::clamp(static_cast<int32_t>(std::lround(scaled)), int32_t(0), maxBrightness);
    return true;
}

double BrightnessStore::computePercentage(int32_t brightness, int32_t maxBrightness) noexcept
{
    if (maxBrightness <= 0) {
        return 0.0;
    }
    return std::clamp(static_cast<double>(brightness) / static_cast<double>(maxBrightness), 0.0, 1.0);
}

bool BrightnessStore::isValid(BrightnessDeviceHandle handle) const noexcept
{
    return denseIndex(handle) != kInvalidDense;
}

uint32_t BrightnessStore::denseIndex(BrightnessDeviceHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= m_slotGenerations.size()) {
        return kInvalidDense;
    }
    if (m_slotGenerations[handle.index] != handle.generation) {
        return kInvalidDense;
    }
    return m_slotToDense[handle.index];
}

BrightnessDeviceHandle BrightnessStore::handleAt(uint32_t denseIdx) const noexcept
{
    if (denseIdx >= m_denseHandles.size()) {
        return {};
    }
    return m_denseHandles[denseIdx];
}

const BrightnessDeviceHot* BrightnessStore::hot(BrightnessDeviceHandle handle) const noexcept
{
    const uint32_t idx = denseIndex(handle);
    return idx != kInvalidDense ? &m_denseHot[idx] : nullptr;
}

const BrightnessDeviceCold* BrightnessStore::cold(BrightnessDeviceHandle handle) const noexcept
{
    const uint32_t idx = denseIndex(handle);
    return idx != kInvalidDense ? &m_denseCold[idx] : nullptr;
}

BrightnessDeviceHandle BrightnessStore::findById(const QString& id) const noexcept
{
    const auto it = m_idToHandle.constFind(id);
    return it != m_idToHandle.constEnd() ? it.value() : BrightnessDeviceHandle{};
}

BrightnessDeviceHandle BrightnessStore::findByBrightnessPath(const QString& path) const noexcept
{
    const auto it = m_pathToHandle.constFind(path);
    return it != m_pathToHandle.constEnd() ? it.value() : BrightnessDeviceHandle{};
}

BrightnessDeviceHandle BrightnessStore::allocateSlot()
{
    uint32_t slotIndex = 0;
    if (!m_freeSlots.empty()) {
        slotIndex = m_freeSlots.back();
        m_freeSlots.pop_back();
    } else {
        if (m_slotGenerations.size() >= static_cast<std::size_t>(kInvalidDense)) {
            return {};
        }
        const std::size_t newSize = m_slotGenerations.size() + 1;
        if (newSize > m_slotGenerations.capacity()) {
            const std::size_t grown = std::max<std::size_t>(newSize, m_slotGenerations.capacity() * 2);
            m_slotGenerations.reserve(grown);
            m_slotToDense.reserve(grown);
            m_freeSlots.reserve(grown);
        } else {
            if (m_slotToDense.capacity() < newSize) {
                m_slotToDense.reserve(m_slotGenerations.capacity());
            }
            if (m_freeSlots.capacity() < newSize) {
                m_freeSlots.reserve(m_slotGenerations.capacity());
            }
        }
        slotIndex = static_cast<uint32_t>(m_slotGenerations.size());
        m_slotGenerations.push_back(1u);
        m_slotToDense.push_back(kInvalidDense);
    }
    return {slotIndex, m_slotGenerations[slotIndex]};
}

void BrightnessStore::releaseSlot(uint32_t slotIndex) noexcept
{
    uint32_t nextGen = m_slotGenerations[slotIndex] + 1u;
    if (nextGen == 0u) {
        nextGen = 1u;
    }
    m_slotGenerations[slotIndex] = nextGen;
    m_slotToDense[slotIndex] = kInvalidDense;
    m_freeSlots.push_back(slotIndex);
}

BrightnessDeviceHandle BrightnessStore::addSysfsDevice(BrightnessKind kind, QString name, QString sysfsDir,
                                                       int32_t brightness, int32_t maxBrightness)
{
    if (name.isEmpty() || sysfsDir.isEmpty() || kind == BrightnessKind::ExternalDisplay
        || m_idToHandle.contains(name)) {
        return {};
    }

    // Build cold strings and pre-reserve all parallel vectors before mutating
    // store state so allocation failure cannot leave arrays desynchronized.
    BrightnessDeviceCold coldEntry{};
    coldEntry.id = name;
    coldEntry.name = std::move(name);
    coldEntry.sysfsDir = std::move(sysfsDir);
    coldEntry.brightnessPath = joinSysfsPath(coldEntry.sysfsDir, QLatin1StringView("brightness"));
    const QByteArray utf8 = coldEntry.brightnessPath.toUtf8();
    coldEntry.brightnessPathUtf8.assign(utf8.constData(), static_cast<std::size_t>(utf8.size()));

    const std::size_t newDenseSize = m_denseHandles.size() + 1;
    const std::size_t grownDense = std::max<std::size_t>(newDenseSize, m_denseHandles.capacity() * 2);
    if (m_denseHandles.capacity() < newDenseSize) {
        m_denseHandles.reserve(grownDense);
    }
    if (m_denseHot.capacity() < newDenseSize) {
        m_denseHot.reserve(std::max(grownDense, m_denseHandles.capacity()));
    }
    if (m_denseCold.capacity() < newDenseSize) {
        m_denseCold.reserve(std::max(grownDense, m_denseHandles.capacity()));
    }

    m_idToHandle.reserve(m_idToHandle.size() + 1);
    m_pathToHandle.reserve(m_pathToHandle.size() + 1);

    const BrightnessDeviceHandle handle = allocateSlot();
    if (!handle.isValid()) {
        return {};
    }

    const uint32_t denseIdx = static_cast<uint32_t>(m_denseHandles.size());
    BrightnessDeviceHot hotEntry{};
    hotEntry.brightness = brightness;
    hotEntry.maxBrightness = maxBrightness;
    hotEntry.kind = kind;
    hotEntry.flags = BrightnessDeviceFlagSysfs;
    hotEntry.slotIndex = handle.index;

    m_idToHandle.insert(coldEntry.id, handle);
    m_pathToHandle.insert(coldEntry.brightnessPath, handle);
    m_denseHandles.push_back(handle);
    m_denseHot.push_back(hotEntry);
    m_denseCold.push_back(std::move(coldEntry));
    m_slotToDense[handle.index] = denseIdx;
    ++m_sysfsCount;
    return handle;
}

BrightnessDeviceHandle BrightnessStore::addExternalDevice(QString id, QString name, int32_t brightness,
                                                          int32_t maxBrightness)
{
    if (id.isEmpty() || m_idToHandle.contains(id)) {
        return {};
    }

    BrightnessDeviceCold coldEntry{};
    coldEntry.id = std::move(id);
    coldEntry.name = std::move(name);

    const std::size_t newDenseSize = m_denseHandles.size() + 1;
    const std::size_t grownDense = std::max<std::size_t>(newDenseSize, m_denseHandles.capacity() * 2);
    if (m_denseHandles.capacity() < newDenseSize) {
        m_denseHandles.reserve(grownDense);
    }
    if (m_denseHot.capacity() < newDenseSize) {
        m_denseHot.reserve(std::max(grownDense, m_denseHandles.capacity()));
    }
    if (m_denseCold.capacity() < newDenseSize) {
        m_denseCold.reserve(std::max(grownDense, m_denseHandles.capacity()));
    }
    m_idToHandle.reserve(m_idToHandle.size() + 1);

    const BrightnessDeviceHandle handle = allocateSlot();
    if (!handle.isValid()) {
        return {};
    }

    const uint32_t denseIdx = static_cast<uint32_t>(m_denseHandles.size());
    BrightnessDeviceHot hotEntry{};
    hotEntry.brightness = maxBrightness > 0 ? std::clamp(brightness, int32_t(0), maxBrightness) : brightness;
    hotEntry.maxBrightness = maxBrightness;
    hotEntry.kind = BrightnessKind::ExternalDisplay;
    hotEntry.flags = BrightnessDeviceFlagNone;
    hotEntry.slotIndex = handle.index;

    m_idToHandle.insert(coldEntry.id, handle);
    m_denseHandles.push_back(handle);
    m_denseHot.push_back(hotEntry);
    m_denseCold.push_back(std::move(coldEntry));
    m_slotToDense[handle.index] = denseIdx;
    return handle;
}

bool BrightnessStore::removeDevice(BrightnessDeviceHandle handle)
{
    const uint32_t denseIdx = denseIndex(handle);
    if (denseIdx == kInvalidDense) {
        return false;
    }

    const bool wasSysfs = m_denseHot[denseIdx].isSysfs();
    m_idToHandle.remove(m_denseCold[denseIdx].id);
    if (wasSysfs) {
        if (const auto pathIt = m_pathToHandle.find(m_denseCold[denseIdx].brightnessPath);
            pathIt != m_pathToHandle.end() && pathIt.value() == handle) {
            m_pathToHandle.erase(pathIt);
        }
        --m_sysfsCount;
    }

    m_denseHandles.erase(m_denseHandles.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_denseHot.erase(m_denseHot.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_denseCold.erase(m_denseCold.begin() + static_cast<std::ptrdiff_t>(denseIdx));

    for (uint32_t i = denseIdx; i < m_denseHandles.size(); ++i) {
        m_slotToDense[m_denseHandles[i].index] = i;
    }
    releaseSlot(handle.index);
    return true;
}

bool BrightnessStore::setSysfsBrightness(BrightnessDeviceHandle handle, int32_t value) noexcept
{
    const uint32_t denseIdx = denseIndex(handle);
    if (denseIdx == kInvalidDense) {
        return false;
    }
    BrightnessDeviceHot& entry = m_denseHot[denseIdx];
    if (!entry.isSysfs() || entry.brightness == value) {
        return false;
    }
    entry.brightness = value;
    return true;
}

bool BrightnessStore::applyExternalBrightness(BrightnessDeviceHandle handle, int32_t value) noexcept
{
    const uint32_t denseIdx = denseIndex(handle);
    if (denseIdx == kInvalidDense) {
        return false;
    }
    BrightnessDeviceHot& entry = m_denseHot[denseIdx];
    if (entry.kind != BrightnessKind::ExternalDisplay || entry.maxBrightness <= 0) {
        return false;
    }
    const int32_t clamped = std::clamp(value, int32_t(0), entry.maxBrightness);
    if (clamped == entry.brightness) {
        return false;
    }
    entry.brightness = clamped;
    return true;
}

bool BrightnessStore::refreshSysfsDevice(BrightnessDeviceHandle handle) noexcept
{
    const uint32_t denseIdx = denseIndex(handle);
    if (denseIdx == kInvalidDense || !m_denseHot[denseIdx].isSysfs()) {
        return false;
    }
    int32_t readVal = 0;
    if (!readSysfsIntFile(m_denseCold[denseIdx].brightnessPathUtf8.c_str(), readVal)) {
        return false;
    }
    if (readVal == m_denseHot[denseIdx].brightness) {
        return false;
    }
    m_denseHot[denseIdx].brightness = readVal;
    return true;
}

uint32_t BrightnessStore::enumerateSysfs(const QString& sysfsRoot, std::vector<BrightnessDeviceHandle>* addedOut)
{
    if (sysfsRoot.isEmpty()) {
        return 0u;
    }
    const QByteArray rootUtf8Bytes = sysfsRoot.toUtf8();
    const std::string_view rootUtf8(rootUtf8Bytes.constData(), static_cast<std::size_t>(rootUtf8Bytes.size()));

    uint32_t addedCount = 0;
    std::vector<std::string> entryNames;
    std::string entryDirUtf8;
    std::string attrPathUtf8;

    const auto ingestClass = [&](std::string_view subdir, BrightnessKind kind, bool filterKbd) {
        const std::string classDirUtf8 = joinUtf8Path(rootUtf8, subdir);
        scanSysfsSubdir(classDirUtf8, filterKbd, entryNames);
        if (entryNames.empty()) {
            return;
        }
        const QString classDir =
            joinSysfsPath(sysfsRoot, QLatin1StringView(subdir.data(), static_cast<qsizetype>(subdir.size())));
        for (const std::string& nameUtf8 : entryNames) {
            entryDirUtf8 = joinUtf8Path(classDirUtf8, nameUtf8);

            attrPathUtf8 = joinUtf8Path(entryDirUtf8, "max_brightness");
            int32_t maxVal = 0;
            (void)readSysfsIntFile(attrPathUtf8.c_str(), maxVal);

            attrPathUtf8 = joinUtf8Path(entryDirUtf8, "brightness");
            int32_t curVal = 0;
            (void)readSysfsIntFile(attrPathUtf8.c_str(), curVal);

            const QString name = QString::fromUtf8(nameUtf8.data(), static_cast<qsizetype>(nameUtf8.size()));
            const QString entryDir = classDir + QLatin1Char('/') + name;
            const BrightnessDeviceHandle handle = addSysfsDevice(kind, name, entryDir, curVal, maxVal);
            if (handle.isValid()) {
                ++addedCount;
                if (addedOut) {
                    addedOut->push_back(handle);
                }
            }
        }
    };

    ingestClass("class/backlight", BrightnessKind::Display, false);
    ingestClass("class/leds", BrightnessKind::Keyboard, true);
    return addedCount;
}

void BrightnessStore::clear()
{
    for (const BrightnessDeviceHandle handle : m_denseHandles) {
        releaseSlot(handle.index);
    }
    m_denseHandles.clear();
    m_denseHot.clear();
    m_denseCold.clear();
    m_idToHandle.clear();
    m_pathToHandle.clear();
    m_sysfsCount = 0u;
}

} // namespace PhosphorServiceBrightness
