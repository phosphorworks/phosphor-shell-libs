// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceIconTheme/IconThemeStore.h>

#include "transparentqstring_p.h"

#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <charconv>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <unistd.h>

Q_LOGGING_CATEGORY(lcIconThemeStore, "phosphor.service.icontheme")

namespace PhosphorServiceIconTheme {

namespace detail {

struct ParsedDirEntry
{
    std::string_view group;
    IconDirectoryHot hot;
    std::string_view context;
    bool hasSize = false;
    bool hasMinSize = false;
    bool hasMaxSize = false;
    bool seen = false;
};

struct ThemeSlotMeta
{
    uint32_t generation = 0;
    bool occupied = false;
};

struct ThemeHot
{
    uint32_t dirBegin = 0;
    uint32_t dirCount = 0;
    uint32_t rootBegin = 0;
    uint32_t rootCount = 0;
    uint32_t chainBegin = 0;
    uint32_t chainCount = 0;
    bool chainBuilt = false;
};

struct ThemeCold
{
    QString name;
    std::vector<QString> inherits;
};

} // namespace detail

namespace {

constexpr std::size_t kMaxFileBytes = 1u << 20; // 1 MiB
constexpr std::size_t kMaxLineBytes = 1u << 16; // 64 KiB

constexpr std::array<std::string_view, 3> kIconExtensions = {
    ".png",
    ".svg",
    ".xpm",
};

[[nodiscard]] constexpr bool isAsciiSpace(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

[[nodiscard]] std::string_view trimAscii(std::string_view sv) noexcept
{
    while (!sv.empty() && isAsciiSpace(sv.front())) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && isAsciiSpace(sv.back())) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] std::optional<int32_t> parseInt(std::string_view sv) noexcept
{
    sv = trimAscii(sv);
    if (sv.empty()) {
        return std::nullopt;
    }
    if (sv.front() == '+') {
        sv.remove_prefix(1);
        if (sv.empty() || sv.front() == '-') {
            return std::nullopt;
        }
    }
    int32_t value = 0;
    const char* begin = sv.data();
    const char* end = sv.data() + sv.size();
    const auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] bool isSuspiciousDirectoryGroup(std::string_view group) noexcept
{
    if (group.empty()) {
        return true;
    }
    if (group.front() == '/') {
        return true;
    }
    if (group.find("..") != std::string_view::npos) {
        return true;
    }
    if (group.find('\\') != std::string_view::npos) {
        return true;
    }
    if (group.find('\0') != std::string_view::npos) {
        return true;
    }
    return false;
}

[[nodiscard]] bool containsPathTraversal(QStringView s) noexcept
{
    return s.contains(QLatin1Char('/')) || s.contains(QLatin1Char('\\')) || s.contains(QLatin1String(".."))
        || s.contains(QChar(QChar::Null));
}

void appendUtf8(std::string& out, QStringView sv)
{
    const qsizetype len = sv.size();
    const char16_t* data = sv.utf16();
    for (qsizetype i = 0; i < len; ++i) {
        uint32_t cp = data[i];
        if (cp < 0x80u) {
            out.push_back(static_cast<char>(cp));
            continue;
        }
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            if (i + 1 < len && data[i + 1] >= 0xDC00u && data[i + 1] <= 0xDFFFu) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (static_cast<uint32_t>(data[i + 1]) - 0xDC00u));
                ++i;
            } else {
                cp = 0xFFFDu;
            }
        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
            cp = 0xFFFDu;
        }

        if (cp < 0x800u) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp < 0x10000u) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }
}

[[nodiscard]] bool containsUnsafeUtf8IconName(std::string_view name) noexcept
{
    if (name.empty()) {
        return true;
    }
    return name.find('/') != std::string_view::npos || name.find('\\') != std::string_view::npos
        || name.find("..") != std::string_view::npos || name.find('\0') != std::string_view::npos;
}

[[nodiscard]] bool containsUnsafeUtf8IconDir(std::string_view dir) noexcept
{
    if (dir == "..") {
        return true;
    }
    if (dir.find("/../") != std::string_view::npos || dir.starts_with("../") || dir.ends_with("/..")) {
        return true;
    }
    if (dir.find('\0') != std::string_view::npos) {
        return true;
    }
    return false;
}

[[nodiscard]] bool pathExistsOnDisk(const std::string& pathUtf8) noexcept
{
    return ::access(pathUtf8.c_str(), F_OK) == 0;
}

void splitCsvViews(std::string_view raw, std::vector<std::string_view>& out)
{
    std::size_t pos = 0;
    while (pos <= raw.size()) {
        const std::size_t comma = raw.find(',', pos);
        const std::string_view token =
            trimAscii(comma == std::string_view::npos ? raw.substr(pos) : raw.substr(pos, comma - pos));
        if (!token.empty()) {
            out.push_back(token);
        }
        if (comma == std::string_view::npos) {
            break;
        }
        pos = comma + 1;
    }
}

bool readFileBounded(const std::string& pathUtf8, std::string& outBuffer)
{
    outBuffer.clear();
    QFile f(QString::fromUtf8(pathUtf8.data(), static_cast<qsizetype>(pathUtf8.size())));
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const qint64 declaredSize = f.size();
    if (declaredSize > static_cast<qint64>(kMaxFileBytes)) {
        qCWarning(lcIconThemeStore) << "index.theme exceeds size cap, skipping:" << f.fileName()
                                    << "size=" << declaredSize;
        return false;
    }
    if (declaredSize > 0) {
        outBuffer.reserve(static_cast<std::size_t>(declaredSize));
    }
    char chunk[8192];
    while (true) {
        const qint64 n = f.read(chunk, sizeof(chunk));
        if (n < 0) {
            outBuffer.clear();
            return false;
        }
        if (n == 0) {
            break;
        }
        if (outBuffer.size() + static_cast<std::size_t>(n) > kMaxFileBytes) {
            qCWarning(lcIconThemeStore) << "index.theme exceeds size cap while reading, skipping:" << f.fileName();
            outBuffer.clear();
            return false;
        }
        outBuffer.append(chunk, static_cast<std::size_t>(n));
    }
    return true;
}

template<typename LineCallback>
void forEachIniLine(std::string_view content, LineCallback&& cb)
{
    std::size_t pos = 0;
    const std::size_t total = content.size();
    while (pos < total) {
        const std::size_t nl = content.find('\n', pos);
        const std::size_t lineEnd = (nl == std::string_view::npos) ? total : nl;
        std::size_t lineLen = lineEnd - pos;
        if (lineLen > kMaxLineBytes) {
            lineLen = kMaxLineBytes;
        }
        const std::string_view line = trimAscii(content.substr(pos, lineLen));
        if (!line.empty() && line.front() != '#' && line.front() != ';') {
            cb(line);
        }
        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }
}

} // namespace

class IconThemeStore::Private
{
public:
    Private()
    {
        candidateScratch.reserve(256);
        iconNameScratch.reserve(64);
        extraDirScratch.reserve(128);
        fileBuffer.reserve(16384);
    }

    QStringList searchPaths;
    std::vector<std::string> searchPathsUtf8;

    // Generational slot map for themes.
    std::vector<detail::ThemeSlotMeta> slotMeta;
    std::vector<detail::ThemeHot> themeHot;
    std::vector<detail::ThemeCold> themeCold;
    std::vector<uint32_t> freeSlots;
    uint32_t liveThemes = 0;
    std::unordered_map<QString, uint32_t, detail::TransparentQStringHash, detail::TransparentQStringEqual> nameToSlot;

    // Flat SoA tables shared across all themes.
    std::vector<IconDirectoryHot> dirHot;
    std::vector<IconDirectoryCold> dirCold;
    std::vector<std::string> themeRootsUtf8;
    std::vector<IconThemeHandle> chainHandles;

    // Reusable scratch buffers to keep steady-state lookups allocation-free.
    std::string candidateScratch;
    std::string resultScratch;
    std::string iconNameScratch;
    std::string extraDirScratch;
    std::string fileBuffer;
    std::vector<std::string_view> allowedScratch;
    std::vector<detail::ParsedDirEntry> parsedDirScratch;
    std::vector<uint8_t> visitedScratch;
    std::vector<IconThemeHandle> dfsStackScratch;
    std::vector<uint32_t> liveRootIndicesScratch;

    [[nodiscard]] bool isAlive(IconThemeHandle handle) const noexcept
    {
        return handle.generation != 0 && handle.index < slotMeta.size() && slotMeta[handle.index].occupied
            && slotMeta[handle.index].generation == handle.generation;
    }

    [[nodiscard]] IconThemeHandle findTheme(QStringView themeName) const noexcept
    {
        const auto it = nameToSlot.find(themeName);
        if (it == nameToSlot.end()) {
            return {};
        }
        const uint32_t idx = it->second;
        return IconThemeHandle{idx, slotMeta[idx].generation};
    }

    void clearThemes()
    {
        freeSlots.clear();
        freeSlots.reserve(slotMeta.size());
        for (uint32_t i = static_cast<uint32_t>(slotMeta.size()); i > 0; --i) {
            const uint32_t idx = i - 1u;
            if (slotMeta[idx].occupied) {
                slotMeta[idx].occupied = false;
                uint32_t nextGen = slotMeta[idx].generation + 1u;
                if (nextGen == 0) {
                    nextGen = 1u;
                }
                slotMeta[idx].generation = nextGen;
            }
            themeHot[idx] = detail::ThemeHot{};
            themeCold[idx] = detail::ThemeCold{};
            freeSlots.push_back(idx);
        }
        liveThemes = 0;
        nameToSlot.clear();
        dirHot.clear();
        dirCold.clear();
        themeRootsUtf8.clear();
        chainHandles.clear();
    }

    IconThemeHandle allocateThemeSlot(const QString& themeName)
    {
        uint32_t slotIdx = 0;
        if (!freeSlots.empty()) {
            slotIdx = freeSlots.back();
            freeSlots.pop_back();
            uint32_t gen = slotMeta[slotIdx].generation;
            if (gen == 0) {
                gen = 1u;
            }
            slotMeta[slotIdx].generation = gen;
            slotMeta[slotIdx].occupied = true;
            themeHot[slotIdx] = detail::ThemeHot{};
            themeCold[slotIdx] = detail::ThemeCold{};
        } else {
            slotIdx = static_cast<uint32_t>(slotMeta.size());
            slotMeta.push_back(detail::ThemeSlotMeta{1u, true});
            themeHot.push_back(detail::ThemeHot{});
            themeCold.push_back(detail::ThemeCold{});
        }
        themeCold[slotIdx].name = themeName;
        nameToSlot.emplace(themeName, slotIdx);
        ++liveThemes;
        return IconThemeHandle{slotIdx, slotMeta[slotIdx].generation};
    }

    void parseIndexFileIntoTheme(const std::string& indexPathUtf8, bool& foundHeader, std::vector<QString>& inheritsOut)
    {
        if (!readFileBounded(indexPathUtf8, fileBuffer)) {
            return;
        }
        const std::string_view content(fileBuffer);

        allowedScratch.clear();
        std::string_view currentGroup;
        std::string_view inheritsRaw;
        bool sawIconThemeGroup = false;

        // Pass 1: collect [Icon Theme] header keys (Inherits, Directories, ScaledDirectories).
        forEachIniLine(content, [&](std::string_view line) {
            if (line.front() == '[' && line.back() == ']') {
                currentGroup = line.substr(1, line.size() - 2);
                if (currentGroup == "Icon Theme") {
                    sawIconThemeGroup = true;
                }
                return;
            }
            if (currentGroup != "Icon Theme") {
                return;
            }
            const std::size_t eq = line.find('=');
            if (eq == std::string_view::npos || eq == 0) {
                return;
            }
            const std::string_view key = trimAscii(line.substr(0, eq));
            if (key.find('[') != std::string_view::npos) {
                return;
            }
            const std::string_view value = trimAscii(line.substr(eq + 1));
            if (key == "Inherits") {
                inheritsRaw = value;
            } else if (key == "Directories" || key == "ScaledDirectories") {
                splitCsvViews(value, allowedScratch);
            }
        });

        if (sawIconThemeGroup && !foundHeader) {
            foundHeader = true;
            if (!inheritsRaw.empty()) {
                std::vector<std::string_view> parentViews;
                splitCsvViews(inheritsRaw, parentViews);
                inheritsOut.reserve(inheritsOut.size() + parentViews.size());
                for (const std::string_view pv : parentViews) {
                    inheritsOut.push_back(QString::fromUtf8(pv.data(), static_cast<qsizetype>(pv.size())));
                }
            }
        }

        if (allowedScratch.empty()) {
            return;
        }

        // Deduplicate allowed directory names in O(D log D) without hash allocations.
        parsedDirScratch.clear();
        parsedDirScratch.reserve(allowedScratch.size());

        std::sort(allowedScratch.begin(), allowedScratch.end());
        allowedScratch.erase(std::unique(allowedScratch.begin(), allowedScratch.end()), allowedScratch.end());

        for (const std::string_view g : allowedScratch) {
            if (isSuspiciousDirectoryGroup(g)) {
                qCWarning(lcIconThemeStore)
                    << "rejected suspicious directory in"
                    << QString::fromUtf8(indexPathUtf8.data(), static_cast<qsizetype>(indexPathUtf8.size())) << ":"
                    << QString::fromUtf8(g.data(), static_cast<qsizetype>(g.size()));
                continue;
            }
            detail::ParsedDirEntry entry;
            entry.group = g;
            parsedDirScratch.push_back(entry);
        }
        if (parsedDirScratch.empty()) {
            return;
        }

        // Pass 2: stream every allowed [group] directly into parsedDirScratch.
        // Because parsedDirScratch is sorted by `group`, binary search runs in O(log D).
        currentGroup = {};
        detail::ParsedDirEntry* activeDir = nullptr;

        forEachIniLine(content, [&](std::string_view line) {
            if (line.front() == '[' && line.back() == ']') {
                currentGroup = line.substr(1, line.size() - 2);
                if (currentGroup == "Icon Theme") {
                    activeDir = nullptr;
                    return;
                }
                const auto it = std::lower_bound(parsedDirScratch.begin(), parsedDirScratch.end(), currentGroup,
                                                 [](const detail::ParsedDirEntry& entry, std::string_view target) {
                                                     return entry.group < target;
                                                 });
                if (it != parsedDirScratch.end() && it->group == currentGroup) {
                    activeDir = &(*it);
                    activeDir->seen = true;
                } else {
                    activeDir = nullptr;
                }
                return;
            }
            if (!activeDir) {
                return;
            }
            const std::size_t eq = line.find('=');
            if (eq == std::string_view::npos || eq == 0) {
                return;
            }
            const std::string_view key = trimAscii(line.substr(0, eq));
            if (key.find('[') != std::string_view::npos) {
                return;
            }
            const std::string_view value = trimAscii(line.substr(eq + 1));

            if (key == "Size") {
                if (const auto parsed = parseInt(value); parsed && *parsed > 0) {
                    activeDir->hot.size = *parsed;
                    activeDir->hasSize = true;
                }
            } else if (key == "Scale") {
                if (const auto parsed = parseInt(value); parsed && *parsed > 0) {
                    activeDir->hot.scale = *parsed;
                }
            } else if (key == "MinSize") {
                if (const auto parsed = parseInt(value); parsed && *parsed > 0) {
                    activeDir->hot.minSize = *parsed;
                    activeDir->hasMinSize = true;
                }
            } else if (key == "MaxSize") {
                if (const auto parsed = parseInt(value); parsed && *parsed > 0) {
                    activeDir->hot.maxSize = *parsed;
                    activeDir->hasMaxSize = true;
                }
            } else if (key == "Threshold") {
                if (const auto parsed = parseInt(value); parsed && *parsed >= 0) {
                    activeDir->hot.threshold = *parsed;
                }
            } else if (key == "Type") {
                if (value == "Fixed") {
                    activeDir->hot.type = IconDirectoryType::Fixed;
                } else if (value == "Scalable") {
                    activeDir->hot.type = IconDirectoryType::Scalable;
                } else {
                    activeDir->hot.type = IconDirectoryType::Threshold;
                }
            } else if (key == "Context") {
                activeDir->context = value;
            }
        });

        for (detail::ParsedDirEntry& pd : parsedDirScratch) {
            if (!pd.seen || !pd.hasSize || pd.hot.size <= 0) {
                continue;
            }
            if (!pd.hasMinSize) {
                pd.hot.minSize = pd.hot.size;
            }
            if (!pd.hasMaxSize) {
                pd.hot.maxSize = pd.hot.size;
            }
            dirHot.push_back(pd.hot);
            IconDirectoryCold cold;
            cold.relativePathUtf8.assign(pd.group.data(), pd.group.size());
            if (!pd.context.empty()) {
                cold.context = QString::fromUtf8(pd.context.data(), static_cast<qsizetype>(pd.context.size()));
            }
            dirCold.push_back(std::move(cold));
        }
    }

    IconThemeHandle parseThemeIndexOnly(QStringView themeName)
    {
        if (const IconThemeHandle existing = findTheme(themeName); existing.isValid()) {
            return existing;
        }
        if (themeName.isEmpty() || containsPathTraversal(themeName)) {
            return {};
        }

        const QString themeNameStr = themeName.toString();
        const IconThemeHandle handle = allocateThemeSlot(themeNameStr);
        const uint32_t slotIdx = handle.index;

        std::string themeNameUtf8;
        themeNameUtf8.reserve(static_cast<std::size_t>(themeName.size()));
        appendUtf8(themeNameUtf8, themeName);

        const uint32_t rootBegin = static_cast<uint32_t>(themeRootsUtf8.size());
        themeRootsUtf8.reserve(themeRootsUtf8.size() + searchPathsUtf8.size());
        for (const std::string& root : searchPathsUtf8) {
            std::string themeRoot;
            themeRoot.reserve(root.size() + 1 + themeNameUtf8.size());
            themeRoot.append(root);
            themeRoot.push_back('/');
            themeRoot.append(themeNameUtf8);
            themeRootsUtf8.push_back(std::move(themeRoot));
        }
        const uint32_t rootCount = static_cast<uint32_t>(themeRootsUtf8.size()) - rootBegin;

        const uint32_t dirBegin = static_cast<uint32_t>(dirHot.size());
        bool foundHeader = false;
        std::vector<QString> inherits;

        for (uint32_t i = 0; i < rootCount; ++i) {
            candidateScratch.clear();
            candidateScratch.append(themeRootsUtf8[rootBegin + i]);
            candidateScratch.append("/index.theme");
            if (!pathExistsOnDisk(candidateScratch)) {
                continue;
            }
            parseIndexFileIntoTheme(candidateScratch, foundHeader, inherits);
        }
        const uint32_t dirCount = static_cast<uint32_t>(dirHot.size()) - dirBegin;

        themeHot[slotIdx].dirBegin = dirBegin;
        themeHot[slotIdx].dirCount = dirCount;
        themeHot[slotIdx].rootBegin = rootBegin;
        themeHot[slotIdx].rootCount = rootCount;
        themeCold[slotIdx].inherits = std::move(inherits);
        return handle;
    }

    void buildChainForSlot(IconThemeHandle rootHandle)
    {
        if (!isAlive(rootHandle) || themeHot[rootHandle.index].chainBuilt) {
            return;
        }

        // Iterative depth-first traversal matching XDG Icon Theme Spec order while
        // preventing infinite recursion on cyclic Inherits= graphs.
        dfsStackScratch.clear();
        dfsStackScratch.push_back(rootHandle);

        visitedScratch.assign(slotMeta.size(), 0);
        const uint32_t chainBegin = static_cast<uint32_t>(chainHandles.size());

        while (!dfsStackScratch.empty()) {
            const IconThemeHandle current = dfsStackScratch.back();
            dfsStackScratch.pop_back();
            if (!isAlive(current)) {
                continue;
            }
            if (current.index >= visitedScratch.size()) {
                visitedScratch.resize(slotMeta.size(), 0);
            }
            if (visitedScratch[current.index] != 0) {
                continue;
            }
            visitedScratch[current.index] = 1;
            chainHandles.push_back(current);

            // Push parents in reverse order so the first declared parent is popped first.
            const std::size_t parentCount = themeCold[current.index].inherits.size();
            for (std::size_t i = parentCount; i > 0; --i) {
                // Copy QString before parseThemeIndexOnly because vector growth can relocate themeCold.
                const QString parentName = themeCold[current.index].inherits[i - 1];
                const IconThemeHandle parentHandle = parseThemeIndexOnly(parentName);
                if (parentHandle.isValid()) {
                    dfsStackScratch.push_back(parentHandle);
                }
            }
        }

        // Append hicolor once at the end of the inheritance chain per XDG Icon Theme Spec 0.13
        // when not already visited through explicit Inherits= declarations.
        const IconThemeHandle hicolorHandle = parseThemeIndexOnly(QStringView(u"hicolor"));
        if (hicolorHandle.isValid()) {
            if (hicolorHandle.index >= visitedScratch.size()) {
                visitedScratch.resize(slotMeta.size(), 0);
            }
            if (visitedScratch[hicolorHandle.index] == 0) {
                visitedScratch[hicolorHandle.index] = 1;
                chainHandles.push_back(hicolorHandle);
            }
        }

        const uint32_t chainCount = static_cast<uint32_t>(chainHandles.size()) - chainBegin;
        themeHot[rootHandle.index].chainBegin = chainBegin;
        themeHot[rootHandle.index].chainCount = chainCount;
        themeHot[rootHandle.index].chainBuilt = true;
    }

    IconThemeHandle ensureThemeLoaded(QStringView themeName)
    {
        const IconThemeHandle rootHandle = parseThemeIndexOnly(themeName);
        if (!rootHandle.isValid()) {
            return {};
        }
        if (themeHot[rootHandle.index].chainBuilt) {
            return rootHandle;
        }

        buildChainForSlot(rootHandle);

        // Also build chains for every transitively loaded theme in the subgraph so
        // inheritanceChain(h) upholds its contract for every live handle.
        const uint32_t begin = themeHot[rootHandle.index].chainBegin;
        const uint32_t count = themeHot[rootHandle.index].chainCount;
        for (uint32_t i = 0; i < count; ++i) {
            const IconThemeHandle member = chainHandles[begin + i];
            if (isAlive(member) && !themeHot[member.index].chainBuilt) {
                buildChainForSlot(member);
            }
        }
        return rootHandle;
    }

    bool probeTheme(IconThemeHandle handle, std::string_view iconNameUtf8, int size, int scale, std::string& outPath)
    {
        const detail::ThemeHot& th = themeHot[handle.index];
        if (th.dirCount == 0 || th.rootCount == 0) {
            return false;
        }

        // Check once per theme root whether the theme directory exists on disk before
        // probing every (directory x extension) combination.
        liveRootIndicesScratch.clear();
        for (uint32_t r = 0; r < th.rootCount; ++r) {
            const uint32_t rootIdx = th.rootBegin + r;
            if (pathExistsOnDisk(themeRootsUtf8[rootIdx])) {
                liveRootIndicesScratch.push_back(rootIdx);
            }
        }
        if (liveRootIndicesScratch.empty()) {
            return false;
        }

        const uint32_t dirEnd = th.dirBegin + th.dirCount;

        // Pass 1: exact size match per directory descriptor.
        for (uint32_t d = th.dirBegin; d < dirEnd; ++d) {
            if (!dirHot[d].matchesSize(size, scale)) {
                continue;
            }
            const std::string& relDir = dirCold[d].relativePathUtf8;
            for (const uint32_t rootIdx : liveRootIndicesScratch) {
                const std::string& root = themeRootsUtf8[rootIdx];
                candidateScratch.clear();
                candidateScratch.append(root);
                candidateScratch.push_back('/');
                candidateScratch.append(relDir);
                candidateScratch.push_back('/');
                candidateScratch.append(iconNameUtf8);
                const std::size_t baseLen = candidateScratch.size();
                for (const std::string_view ext : kIconExtensions) {
                    candidateScratch.resize(baseLen);
                    candidateScratch.append(ext);
                    if (pathExistsOnDisk(candidateScratch)) {
                        outPath.assign(candidateScratch);
                        return true;
                    }
                }
            }
        }

        // Pass 2: closest size by XDG distance. Directories that matched size were already
        // probed in pass 1 and missed, so skip them here to avoid duplicate stat syscalls.
        int bestDist = INT_MAX;
        bool found = false;
        for (uint32_t d = th.dirBegin; d < dirEnd; ++d) {
            if (dirHot[d].matchesSize(size, scale)) {
                continue;
            }
            const int dist = dirHot[d].sizeDistance(size, scale);
            if (dist >= bestDist) {
                continue;
            }
            const std::string& relDir = dirCold[d].relativePathUtf8;
            for (const uint32_t rootIdx : liveRootIndicesScratch) {
                const std::string& root = themeRootsUtf8[rootIdx];
                candidateScratch.clear();
                candidateScratch.append(root);
                candidateScratch.push_back('/');
                candidateScratch.append(relDir);
                candidateScratch.push_back('/');
                candidateScratch.append(iconNameUtf8);
                const std::size_t baseLen = candidateScratch.size();
                bool hitThisRoot = false;
                for (const std::string_view ext : kIconExtensions) {
                    candidateScratch.resize(baseLen);
                    candidateScratch.append(ext);
                    if (pathExistsOnDisk(candidateScratch)) {
                        bestDist = dist;
                        outPath.assign(candidateScratch);
                        found = true;
                        hitThisRoot = true;
                        break;
                    }
                }
                if (hitThisRoot) {
                    break;
                }
            }
        }
        return found;
    }

    bool probeFlatDir(std::string_view dirUtf8, std::string_view iconNameUtf8, std::string& outPath)
    {
        candidateScratch.clear();
        candidateScratch.append(dirUtf8);
        candidateScratch.push_back('/');
        candidateScratch.append(iconNameUtf8);
        const std::size_t baseLen = candidateScratch.size();
        for (const std::string_view ext : kIconExtensions) {
            candidateScratch.resize(baseLen);
            candidateScratch.append(ext);
            if (pathExistsOnDisk(candidateScratch)) {
                outPath.assign(candidateScratch);
                return true;
            }
        }
        return false;
    }

    bool resolveIconPathUtf8(std::string_view iconNameUtf8, int size, int scale, QStringView themeName,
                             std::string_view extraThemeDirUtf8, std::string& outPath)
    {
        outPath.clear();
        if (iconNameUtf8.empty() || size <= 0 || scale <= 0) {
            return false;
        }
        if (containsUnsafeUtf8IconName(iconNameUtf8) || containsUnsafeUtf8IconDir(extraThemeDirUtf8)) {
            return false;
        }

        // Flat override directory (SNI IconThemePath) takes priority over themed walk.
        if (!extraThemeDirUtf8.empty() && probeFlatDir(extraThemeDirUtf8, iconNameUtf8, outPath)) {
            return true;
        }

        // Themed depth-first inheritance walk over the pre-flattened handle slice.
        const IconThemeHandle rootHandle = ensureThemeLoaded(themeName);
        if (rootHandle.isValid()) {
            const detail::ThemeHot& th = themeHot[rootHandle.index];
            const uint32_t chainEnd = th.chainBegin + th.chainCount;
            for (uint32_t c = th.chainBegin; c < chainEnd; ++c) {
                const IconThemeHandle h = chainHandles[c];
                if (isAlive(h) && probeTheme(h, iconNameUtf8, size, scale, outPath)) {
                    return true;
                }
            }
        }

        // Unthemed fallback icons directly under each search root (/usr/share/pixmaps, etc.).
        for (const std::string& root : searchPathsUtf8) {
            if (probeFlatDir(root, iconNameUtf8, outPath)) {
                return true;
            }
        }
        return false;
    }
};

IconThemeStore::IconThemeStore()
    : d(std::make_unique<Private>())
{
}

IconThemeStore::~IconThemeStore() = default;
IconThemeStore::IconThemeStore(IconThemeStore&&) noexcept = default;
IconThemeStore& IconThemeStore::operator=(IconThemeStore&&) noexcept = default;

QStringList IconThemeStore::defaultXdgSearchPaths()
{
    QStringList paths;
    const QString home = QDir::homePath();
    paths.append(home + QStringLiteral("/.icons"));

    const QStringList dataDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString& dir : dataDirs) {
        paths.append(dir + QStringLiteral("/icons"));
    }
    paths.append(QStringLiteral("/usr/share/pixmaps"));

    QStringList unique;
    unique.reserve(paths.size());
    for (const QString& p : paths) {
        if (!unique.contains(p)) {
            unique.append(p);
        }
    }
    return unique;
}

bool IconThemeStore::isUnsafeIconName(QStringView name) noexcept
{
    return containsPathTraversal(name);
}

bool IconThemeStore::isUnsafeThemeName(QStringView name) noexcept
{
    return containsPathTraversal(name);
}

bool IconThemeStore::isUnsafeIconDir(QStringView dir) noexcept
{
    if (dir == QLatin1String("..")) {
        return true;
    }
    if (dir.contains(QLatin1String("/../")) || dir.startsWith(QLatin1String("../"))
        || dir.endsWith(QLatin1String("/.."))) {
        return true;
    }
    if (dir.contains(QChar(QChar::Null))) {
        return true;
    }
    return false;
}

void IconThemeStore::setSearchPaths(const QStringList& paths)
{
    d->searchPaths.clear();
    d->searchPathsUtf8.clear();
    d->searchPaths.reserve(paths.size());
    d->searchPathsUtf8.reserve(static_cast<std::size_t>(paths.size()));

    for (const QString& p : paths) {
        if (p.isEmpty() || d->searchPaths.contains(p)) {
            continue;
        }
        d->searchPaths.append(p);
        std::string utf8;
        utf8.reserve(static_cast<std::size_t>(p.size()));
        appendUtf8(utf8, p);
        d->searchPathsUtf8.push_back(std::move(utf8));
    }
    d->clearThemes();
}

QStringList IconThemeStore::searchPaths() const
{
    return d->searchPaths;
}

void IconThemeStore::clearThemes()
{
    d->clearThemes();
}

IconThemeHandle IconThemeStore::ensureThemeLoaded(QStringView themeName)
{
    return d->ensureThemeLoaded(themeName);
}

IconThemeHandle IconThemeStore::findTheme(QStringView themeName) const noexcept
{
    return d->findTheme(themeName);
}

bool IconThemeStore::isAlive(IconThemeHandle handle) const noexcept
{
    return d->isAlive(handle);
}

uint32_t IconThemeStore::themeCount() const noexcept
{
    return d->liveThemes;
}

std::span<const IconDirectoryHot> IconThemeStore::directoriesHot(IconThemeHandle handle) const noexcept
{
    if (!d->isAlive(handle)) {
        return {};
    }
    const detail::ThemeHot& th = d->themeHot[handle.index];
    if (th.dirCount == 0) {
        return {};
    }
    return std::span<const IconDirectoryHot>(d->dirHot.data() + th.dirBegin, th.dirCount);
}

std::span<const IconDirectoryCold> IconThemeStore::directoriesCold(IconThemeHandle handle) const noexcept
{
    if (!d->isAlive(handle)) {
        return {};
    }
    const detail::ThemeHot& th = d->themeHot[handle.index];
    if (th.dirCount == 0) {
        return {};
    }
    return std::span<const IconDirectoryCold>(d->dirCold.data() + th.dirBegin, th.dirCount);
}

std::span<const IconThemeHandle> IconThemeStore::inheritanceChain(IconThemeHandle handle) const noexcept
{
    if (!d->isAlive(handle)) {
        return {};
    }
    const detail::ThemeHot& th = d->themeHot[handle.index];
    if (th.chainCount == 0) {
        return {};
    }
    return std::span<const IconThemeHandle>(d->chainHandles.data() + th.chainBegin, th.chainCount);
}

QString IconThemeStore::resolveIconPath(QStringView iconName, int size, int scale, QStringView themeName,
                                        QStringView extraThemeDir)
{
    if (iconName.isEmpty() || size <= 0 || scale <= 0) {
        return {};
    }
    if (isUnsafeIconName(iconName) || isUnsafeIconDir(extraThemeDir)) {
        return {};
    }
    d->iconNameScratch.clear();
    appendUtf8(d->iconNameScratch, iconName);
    d->extraDirScratch.clear();
    if (!extraThemeDir.isEmpty()) {
        appendUtf8(d->extraDirScratch, extraThemeDir);
    }
    if (!d->resolveIconPathUtf8(d->iconNameScratch, size, scale, themeName, d->extraDirScratch, d->resultScratch)) {
        return {};
    }
    return QString::fromUtf8(d->resultScratch.data(), static_cast<qsizetype>(d->resultScratch.size()));
}

bool IconThemeStore::resolveIconPathUtf8(std::string_view iconNameUtf8, int size, int scale, QStringView themeName,
                                         std::string_view extraThemeDirUtf8, std::string& outPath)
{
    return d->resolveIconPathUtf8(iconNameUtf8, size, scale, themeName, extraThemeDirUtf8, outPath);
}

} // namespace PhosphorServiceIconTheme
