// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "XdgIconLookup.h"

#include <QDir>
#include <QFile>
#include <QIcon>
#include <QMutexLocker>
#include <QStringList>

#include <algorithm>
#include <array>
#include <charconv>
#include <climits>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <unordered_set>

#include <sys/stat.h>
#include <unistd.h>

namespace {

constexpr std::size_t kMaxIndexBytes = 1u << 20; // 1 MiB
constexpr std::size_t kMaxLineBytes = 1u << 16; // 64 KiB
constexpr int kMaxIconDim = 65536;
constexpr int kMaxIconScale = 16;

// Prefer vector formats when both vector and raster exist in the same bucket
// so icons render crisply at arbitrary fractional device pixel ratios.
constexpr std::array<std::string_view, 4> kIconExtensions = {
    ".svg",
    ".svgz",
    ".png",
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

[[nodiscard]] std::optional<int> parseBoundedInt(std::string_view sv, int minVal, int maxVal) noexcept
{
    sv = trimAscii(sv);
    if (sv.empty()) {
        return std::nullopt;
    }
    int value = 0;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), value);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return std::nullopt;
    }
    if (value < minVal) {
        return std::nullopt;
    }
    return std::min(value, maxVal);
}

[[nodiscard]] bool isSuspiciousGroup(std::string_view group) noexcept
{
    if (group.empty() || group.front() == '/' || group == ".") {
        return true;
    }
    return group.find("..") != std::string_view::npos || group.find('\\') != std::string_view::npos
        || group.find('\0') != std::string_view::npos;
}

[[nodiscard]] bool dirExists(const std::string& pathUtf8) noexcept
{
    struct stat st{};
    return ::stat(pathUtf8.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

[[nodiscard]] bool readableRegularFileExists(const std::string& pathUtf8) noexcept
{
    struct stat st{};
    return ::stat(pathUtf8.c_str(), &st) == 0 && S_ISREG(st.st_mode) && ::access(pathUtf8.c_str(), R_OK) == 0;
}

void splitCsv(std::string_view raw, std::vector<std::string_view>& out)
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

bool readFileBounded(const std::string& pathUtf8, std::string& out)
{
    out.clear();
    if (!readableRegularFileExists(pathUtf8)) {
        return false;
    }
    QFile file(QString::fromUtf8(pathUtf8.data(), static_cast<qsizetype>(pathUtf8.size())));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const qint64 declaredSize = file.size();
    if (declaredSize > static_cast<qint64>(kMaxIndexBytes)) {
        return false;
    }
    if (declaredSize > 0) {
        out.reserve(static_cast<std::size_t>(declaredSize));
    }
    char buf[8192];
    while (true) {
        const qint64 n = file.read(buf, sizeof(buf));
        if (n < 0) {
            out.clear();
            return false;
        }
        if (n == 0) {
            break;
        }
        if (out.size() + static_cast<std::size_t>(n) > kMaxIndexBytes) {
            out.clear();
            return false;
        }
        out.append(buf, static_cast<std::size_t>(n));
    }
    return true;
}

template<typename Fn>
void forEachIniLine(std::string_view content, Fn&& fn)
{
    std::size_t pos = 0;
    const std::size_t total = content.size();
    while (pos < total) {
        const std::size_t nl = content.find('\n', pos);
        const std::size_t end = (nl == std::string_view::npos) ? total : nl;
        const std::size_t len = std::min(end - pos, kMaxLineBytes);
        const std::string_view line = trimAscii(content.substr(pos, len));
        if (!line.empty() && line.front() != '#' && line.front() != ';') {
            fn(line);
        }
        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }
}

void appendUniqueUtf8Dir(std::vector<std::string>& list, const QString& dir)
{
    if (dir.isEmpty()) {
        return;
    }
    QString cleaned = dir;
    while (cleaned.size() > 1 && cleaned.endsWith(QLatin1Char('/'))) {
        cleaned.chop(1);
    }
    const std::string utf8 = cleaned.toUtf8().toStdString();
    if (std::find(list.begin(), list.end(), utf8) == list.end()) {
        list.push_back(utf8);
    }
}

} // namespace

bool XdgIconLookup::DirEntry::matchesSize(int targetSize, int targetScale) const noexcept
{
    if (scale != targetScale) {
        return false;
    }
    const int64_t target = static_cast<int64_t>(targetSize);
    switch (type) {
    case DirType::Fixed:
        return size == targetSize;
    case DirType::Scalable:
        return minSize <= targetSize && targetSize <= maxSize;
    case DirType::Threshold: {
        const int64_t lo = static_cast<int64_t>(size) - static_cast<int64_t>(threshold);
        const int64_t hi = static_cast<int64_t>(size) + static_cast<int64_t>(threshold);
        return lo <= target && target <= hi;
    }
    }
    return false;
}

int XdgIconLookup::DirEntry::sizeDistance(int targetSize, int targetScale) const noexcept
{
    const int64_t scaledTarget = static_cast<int64_t>(targetSize) * static_cast<int64_t>(targetScale);
    const int64_t scaledSize = static_cast<int64_t>(size) * static_cast<int64_t>(scale);
    int64_t dist = 0;

    switch (type) {
    case DirType::Fixed:
        dist = std::abs(scaledSize - scaledTarget);
        break;
    case DirType::Scalable: {
        const int64_t scaledMin = static_cast<int64_t>(minSize) * static_cast<int64_t>(scale);
        const int64_t scaledMax = static_cast<int64_t>(maxSize) * static_cast<int64_t>(scale);
        if (scaledTarget < scaledMin) {
            dist = scaledMin - scaledTarget;
        } else if (scaledTarget > scaledMax) {
            dist = scaledTarget - scaledMax;
        }
        break;
    }
    case DirType::Threshold: {
        const int64_t lo = static_cast<int64_t>(size) - static_cast<int64_t>(threshold);
        const int64_t hi = static_cast<int64_t>(size) + static_cast<int64_t>(threshold);
        const int64_t scaledMin = lo * static_cast<int64_t>(scale);
        const int64_t scaledMax = hi * static_cast<int64_t>(scale);
        if (scaledTarget < scaledMin) {
            dist = scaledMin - scaledTarget;
        } else if (scaledTarget > scaledMax) {
            dist = scaledTarget - scaledMax;
        }
        break;
    }
    }
    return static_cast<int>(std::min<int64_t>(dist, INT_MAX));
}

XdgIconLookup& XdgIconLookup::instance()
{
    static XdgIconLookup s_instance;
    return s_instance;
}

bool XdgIconLookup::isSafeIconName(QStringView name) noexcept
{
    if (name.isEmpty() || name == u".") {
        return false;
    }
    return !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\')) && !name.contains(u"..")
        && !name.contains(QChar(QChar::Null));
}

bool XdgIconLookup::isSymbolicIconName(QStringView nameOrPath) noexcept
{
    if (nameOrPath.isEmpty()) {
        return false;
    }
    if (const qsizetype q = nameOrPath.indexOf(QLatin1Char('?')); q >= 0) {
        nameOrPath = nameOrPath.left(q);
    }
    if (const qsizetype h = nameOrPath.indexOf(QLatin1Char('#')); h >= 0) {
        nameOrPath = nameOrPath.left(h);
    }
    if (const qsizetype slash = nameOrPath.lastIndexOf(QLatin1Char('/')); slash >= 0) {
        nameOrPath = nameOrPath.mid(slash + 1);
    }
    constexpr std::array<QStringView, 4> kExts = {
        u".svgz",
        u".svg",
        u".png",
        u".xpm",
    };
    for (const QStringView ext : kExts) {
        if (nameOrPath.endsWith(ext, Qt::CaseInsensitive)) {
            nameOrPath = nameOrPath.left(nameOrPath.size() - ext.size());
            break;
        }
    }
    return nameOrPath.endsWith(u"-symbolic", Qt::CaseInsensitive);
}

void XdgIconLookup::clearCache()
{
    QMutexLocker locker(&m_mutex);
    m_themes.clear();
    m_themeChain.clear();
    m_chainBuilt = false;
    for (CacheEntry& entry : m_pathCache) {
        entry = CacheEntry{};
    }
    m_cacheNextSlot = 0;
    m_initialized = false;
}

void XdgIconLookup::refreshEnvironmentLocked()
{
    const QString dataHome = qEnvironmentVariable("XDG_DATA_HOME");
    const QString dataDirs = qEnvironmentVariable("XDG_DATA_DIRS");
    const QString home = qEnvironmentVariable("HOME");
    const QString activeTheme = QIcon::themeName();
    const QString fallbackTheme = QIcon::fallbackThemeName();

    if (m_initialized && dataHome == m_envDataHome && dataDirs == m_envDataDirs && home == m_envHome
        && activeTheme == m_activeTheme && fallbackTheme == m_fallbackTheme) {
        return;
    }

    m_envDataHome = dataHome;
    m_envDataDirs = dataDirs;
    m_envHome = home;
    m_activeTheme = activeTheme;
    m_fallbackTheme = fallbackTheme;
    m_initialized = true;

    m_themes.clear();
    m_themeChain.clear();
    m_chainBuilt = false;
    for (CacheEntry& entry : m_pathCache) {
        entry = CacheEntry{};
    }
    m_cacheNextSlot = 0;

    m_iconSearchDirsUtf8.clear();
    m_pixmapSearchDirsUtf8.clear();

    // Per XDG Base Directory Spec, ignore relative paths in XDG_DATA_HOME and XDG_DATA_DIRS.
    const QString absoluteHome = QDir::isAbsolutePath(home) ? home : QString();
    const QString resolvedDataHome = QDir::isAbsolutePath(dataHome)
        ? dataHome
        : (!absoluteHome.isEmpty() ? absoluteHome + QStringLiteral("/.local/share") : QString());
    if (!resolvedDataHome.isEmpty()) {
        appendUniqueUtf8Dir(m_iconSearchDirsUtf8, resolvedDataHome + QStringLiteral("/icons"));
        appendUniqueUtf8Dir(m_pixmapSearchDirsUtf8, resolvedDataHome + QStringLiteral("/pixmaps"));
    }
    if (!absoluteHome.isEmpty()) {
        appendUniqueUtf8Dir(m_iconSearchDirsUtf8, absoluteHome + QStringLiteral("/.icons"));
    }

    QStringList absoluteDataDirs;
    if (!dataDirs.isEmpty()) {
        const QStringList splitDirs = dataDirs.split(QLatin1Char(':'), Qt::SkipEmptyParts);
        for (const QString& dir : splitDirs) {
            if (QDir::isAbsolutePath(dir)) {
                absoluteDataDirs.push_back(dir);
            }
        }
    }
    if (absoluteDataDirs.isEmpty()) {
        absoluteDataDirs = {QStringLiteral("/usr/local/share"), QStringLiteral("/usr/share")};
    }
    for (const QString& dir : absoluteDataDirs) {
        appendUniqueUtf8Dir(m_iconSearchDirsUtf8, dir + QStringLiteral("/icons"));
        appendUniqueUtf8Dir(m_pixmapSearchDirsUtf8, dir + QStringLiteral("/pixmaps"));
    }
}

const XdgIconLookup::ThemeData& XdgIconLookup::ensureThemeParsedLocked(const QString& themeName)
{
    if (const auto it = m_themes.find(themeName); it != m_themes.end()) {
        return it->second;
    }

    ThemeData data;
    if (!isSafeIconName(themeName)) {
        return m_themes.emplace(themeName, std::move(data)).first->second;
    }

    const std::string themeNameUtf8 = themeName.toUtf8().toStdString();
    bool foundHeader = false;
    std::string fileBuf;
    std::unordered_set<std::string> seenDirKeys;

    for (const std::string& searchRoot : m_iconSearchDirsUtf8) {
        std::string themeRoot = searchRoot + '/' + themeNameUtf8;
        if (dirExists(themeRoot)) {
            data.rootsUtf8.push_back(themeRoot);
        }

        const std::string indexPath = themeRoot + "/index.theme";
        if (!readFileBounded(indexPath, fileBuf)) {
            continue;
        }

        const std::string_view content(fileBuf);
        std::vector<std::string_view> allowed;
        std::string_view currentGroup;
        std::string_view inheritsRaw;
        bool sawHeader = false;

        forEachIniLine(content, [&](std::string_view line) {
            if (line.front() == '[' && line.back() == ']') {
                currentGroup = line.substr(1, line.size() - 2);
                if (currentGroup == "Icon Theme") {
                    sawHeader = true;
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
                splitCsv(value, allowed);
            }
        });

        if (sawHeader && !foundHeader) {
            foundHeader = true;
            if (!inheritsRaw.empty()) {
                std::vector<std::string_view> parents;
                splitCsv(inheritsRaw, parents);
                for (const std::string_view p : parents) {
                    data.inherits.push_back(QString::fromUtf8(p.data(), static_cast<qsizetype>(p.size())));
                }
            }
        }

        if (allowed.empty()) {
            continue;
        }

        struct ParsedDir
        {
            std::string_view group;
            std::size_t order = 0;
            DirEntry entry;
            bool hasSize = false;
            bool hasMin = false;
            bool hasMax = false;
            bool seen = false;
        };

        std::vector<ParsedDir> parsed;
        parsed.reserve(allowed.size());
        std::unordered_set<std::string_view> seenAllowed;
        seenAllowed.reserve(allowed.size());
        for (std::size_t i = 0; i < allowed.size(); ++i) {
            const std::string_view g = allowed[i];
            if (!isSuspiciousGroup(g) && seenAllowed.insert(g).second) {
                ParsedDir pd;
                pd.group = g;
                pd.order = i;
                parsed.push_back(pd);
            }
        }
        if (parsed.empty()) {
            continue;
        }

        // Sort by group name for binary search during section parsing, then
        // restore Directories= order before appending to data.dirs.
        std::sort(parsed.begin(), parsed.end(), [](const ParsedDir& a, const ParsedDir& b) {
            return a.group < b.group;
        });

        currentGroup = {};
        ParsedDir* active = nullptr;
        forEachIniLine(content, [&](std::string_view line) {
            if (line.front() == '[' && line.back() == ']') {
                currentGroup = line.substr(1, line.size() - 2);
                if (currentGroup == "Icon Theme") {
                    active = nullptr;
                    return;
                }
                const auto it = std::lower_bound(parsed.begin(), parsed.end(), currentGroup,
                                                 [](const ParsedDir& d, std::string_view target) {
                                                     return d.group < target;
                                                 });
                if (it != parsed.end() && it->group == currentGroup) {
                    active = &(*it);
                    active->seen = true;
                } else {
                    active = nullptr;
                }
                return;
            }
            if (!active) {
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
                if (const auto v = parseBoundedInt(value, 1, kMaxIconDim)) {
                    active->entry.size = *v;
                    active->hasSize = true;
                }
            } else if (key == "Scale") {
                if (const auto v = parseBoundedInt(value, 1, kMaxIconScale)) {
                    active->entry.scale = *v;
                }
            } else if (key == "MinSize") {
                if (const auto v = parseBoundedInt(value, 1, kMaxIconDim)) {
                    active->entry.minSize = *v;
                    active->hasMin = true;
                }
            } else if (key == "MaxSize") {
                if (const auto v = parseBoundedInt(value, 1, kMaxIconDim)) {
                    active->entry.maxSize = *v;
                    active->hasMax = true;
                }
            } else if (key == "Threshold") {
                if (const auto v = parseBoundedInt(value, 0, kMaxIconDim)) {
                    active->entry.threshold = *v;
                }
            } else if (key == "Type") {
                if (value == "Fixed") {
                    active->entry.type = DirType::Fixed;
                } else if (value == "Scalable") {
                    active->entry.type = DirType::Scalable;
                } else {
                    active->entry.type = DirType::Threshold;
                }
            }
        });

        std::sort(parsed.begin(), parsed.end(), [](const ParsedDir& a, const ParsedDir& b) {
            return a.order < b.order;
        });

        for (ParsedDir& pd : parsed) {
            if (!pd.seen || !pd.hasSize || pd.entry.size <= 0) {
                continue;
            }
            if (!pd.hasMin) {
                pd.entry.minSize = pd.entry.size;
            }
            if (!pd.hasMax) {
                pd.entry.maxSize = pd.entry.size;
            }
            if (pd.entry.minSize > pd.entry.maxSize) {
                std::swap(pd.entry.minSize, pd.entry.maxSize);
            }
            pd.entry.relativePathUtf8.assign(pd.group.data(), pd.group.size());
            if (seenDirKeys.insert(pd.entry.relativePathUtf8).second) {
                data.dirs.push_back(std::move(pd.entry));
            }
        }
    }

    // Support minimal theme directories (such as custom overrides or tests) that
    // place icons under standard XDG subdirectories without a local index.theme.
    if (!data.rootsUtf8.empty() && data.dirs.empty()) {
        constexpr std::array<std::string_view, 7> kContexts = {
            "apps", "actions", "status", "devices", "places", "mimetypes", "categories",
        };
        for (const std::string_view ctx : kContexts) {
            DirEntry scalable;
            scalable.relativePathUtf8 = std::string("scalable/") + std::string(ctx);
            scalable.size = 48;
            scalable.minSize = 8;
            scalable.maxSize = 512;
            scalable.type = DirType::Scalable;
            data.dirs.push_back(std::move(scalable));

            DirEntry symbolic;
            symbolic.relativePathUtf8 = std::string("symbolic/") + std::string(ctx);
            symbolic.size = 16;
            symbolic.minSize = 8;
            symbolic.maxSize = 512;
            symbolic.type = DirType::Scalable;
            data.dirs.push_back(std::move(symbolic));
        }

        constexpr std::array<int, 8> kSizes = {256, 128, 64, 48, 32, 24, 22, 16};
        for (const int sz : kSizes) {
            const std::string prefix = std::to_string(sz) + 'x' + std::to_string(sz) + '/';
            for (const std::string_view ctx : kContexts) {
                DirEntry fixed;
                fixed.relativePathUtf8 = prefix + std::string(ctx);
                fixed.size = sz;
                fixed.minSize = sz;
                fixed.maxSize = sz;
                fixed.type = DirType::Threshold;
                data.dirs.push_back(std::move(fixed));
            }
        }
    }

    return m_themes.emplace(themeName, std::move(data)).first->second;
}

void XdgIconLookup::ensureThemeChainLocked()
{
    if (m_chainBuilt) {
        return;
    }
    m_chainBuilt = true;
    m_themeChain.clear();

    std::vector<QString> seedThemes;
    if (!m_activeTheme.isEmpty()) {
        seedThemes.push_back(m_activeTheme);
    }
    if (!m_fallbackTheme.isEmpty()) {
        seedThemes.push_back(m_fallbackTheme);
    }
    seedThemes.push_back(QStringLiteral("hicolor"));
    seedThemes.push_back(QStringLiteral("Adwaita"));
    seedThemes.push_back(QStringLiteral("breeze"));
    seedThemes.push_back(QStringLiteral("breeze-dark"));

    std::unordered_set<QString> visited;
    for (const QString& root : seedThemes) {
        if (visited.size() >= kMaxThemes) {
            break;
        }
        if (!isSafeIconName(root) || visited.contains(root)) {
            continue;
        }
        std::vector<QString> stack;
        stack.push_back(root);
        while (!stack.empty() && visited.size() < kMaxThemes) {
            const QString current = std::move(stack.back());
            stack.pop_back();
            if (!isSafeIconName(current) || !visited.insert(current).second) {
                continue;
            }
            const ThemeData& td = ensureThemeParsedLocked(current);
            if (!td.rootsUtf8.empty() && !td.dirs.empty()) {
                m_themeChain.push_back(current);
            }
            // Push parents in reverse order so the first declared parent is visited first.
            const std::vector<QString> parents = td.inherits;
            for (auto it = parents.rbegin(); it != parents.rend(); ++it) {
                if (!visited.contains(*it)) {
                    stack.push_back(*it);
                }
            }
        }
    }
}

QString XdgIconLookup::probeThemeLocked(const ThemeData& theme, const std::string& iconNameUtf8, int logicalSize,
                                        int scale) const
{
    if (theme.rootsUtf8.empty() || theme.dirs.empty()) {
        return {};
    }

    std::string candidate;
    candidate.reserve(256);

    // Pass 1: exact size matches.
    for (const DirEntry& dir : theme.dirs) {
        if (!dir.matchesSize(logicalSize, scale)) {
            continue;
        }
        for (const std::string& root : theme.rootsUtf8) {
            candidate.clear();
            candidate.append(root);
            candidate.push_back('/');
            candidate.append(dir.relativePathUtf8);
            candidate.push_back('/');
            candidate.append(iconNameUtf8);
            const std::size_t baseLen = candidate.size();
            for (const std::string_view ext : kIconExtensions) {
                candidate.resize(baseLen);
                candidate.append(ext);
                if (readableRegularFileExists(candidate)) {
                    return QString::fromUtf8(candidate.data(), static_cast<qsizetype>(candidate.size()));
                }
            }
        }
    }

    // Pass 2: closest size bucket by XDG distance.
    int bestDist = INT_MAX;
    std::string bestPath;
    for (const DirEntry& dir : theme.dirs) {
        if (dir.matchesSize(logicalSize, scale)) {
            continue;
        }
        const int dist = dir.sizeDistance(logicalSize, scale);
        if (dist >= bestDist) {
            continue;
        }
        for (const std::string& root : theme.rootsUtf8) {
            candidate.clear();
            candidate.append(root);
            candidate.push_back('/');
            candidate.append(dir.relativePathUtf8);
            candidate.push_back('/');
            candidate.append(iconNameUtf8);
            const std::size_t baseLen = candidate.size();
            bool hit = false;
            for (const std::string_view ext : kIconExtensions) {
                candidate.resize(baseLen);
                candidate.append(ext);
                if (readableRegularFileExists(candidate)) {
                    bestDist = dist;
                    bestPath = candidate;
                    hit = true;
                    break;
                }
            }
            if (hit) {
                break;
            }
        }
    }

    if (!bestPath.empty()) {
        return QString::fromUtf8(bestPath.data(), static_cast<qsizetype>(bestPath.size()));
    }
    return {};
}

QString XdgIconLookup::probePixmapsLocked(const std::string& iconNameUtf8) const
{
    std::string candidate;
    candidate.reserve(256);

    for (const std::string& dir : m_pixmapSearchDirsUtf8) {
        if (!dirExists(dir)) {
            continue;
        }
        candidate.clear();
        candidate.append(dir);
        candidate.push_back('/');
        candidate.append(iconNameUtf8);
        const std::size_t baseLen = candidate.size();
        for (const std::string_view ext : kIconExtensions) {
            candidate.resize(baseLen);
            candidate.append(ext);
            if (readableRegularFileExists(candidate)) {
                return QString::fromUtf8(candidate.data(), static_cast<qsizetype>(candidate.size()));
            }
        }
    }
    return {};
}

const XdgIconLookup::CacheEntry* XdgIconLookup::findCacheLocked(const QString& iconName, int logicalSize,
                                                                int scale) const noexcept
{
    for (const CacheEntry& entry : m_pathCache) {
        if (entry.occupied && entry.size == logicalSize && entry.scale == scale && entry.name == iconName) {
            return &entry;
        }
    }
    return nullptr;
}

void XdgIconLookup::insertCacheLocked(const QString& iconName, int logicalSize, int scale, const QString& resolvedPath)
{
    CacheEntry& slot = m_pathCache[m_cacheNextSlot];
    m_cacheNextSlot = (m_cacheNextSlot + 1) % kPathCacheCapacity;
    slot.name = iconName;
    slot.size = logicalSize;
    slot.scale = scale;
    slot.resolvedPath = resolvedPath;
    slot.occupied = true;
}

QString XdgIconLookup::resolveIconPath(const QString& iconName, int logicalSize, int scale)
{
    if (!isSafeIconName(iconName) || logicalSize <= 0 || scale <= 0) {
        return {};
    }

    QMutexLocker locker(&m_mutex);
    refreshEnvironmentLocked();

    if (const CacheEntry* cached = findCacheLocked(iconName, logicalSize, scale)) {
        return cached->resolvedPath;
    }

    ensureThemeChainLocked();
    const std::string iconNameUtf8 = iconName.toUtf8().toStdString();

    QString resolved;
    for (const QString& themeName : m_themeChain) {
        const auto it = m_themes.find(themeName);
        if (it == m_themes.end()) {
            continue;
        }
        resolved = probeThemeLocked(it->second, iconNameUtf8, logicalSize, scale);
        if (!resolved.isEmpty()) {
            break;
        }
    }

    if (resolved.isEmpty()) {
        resolved = probePixmapsLocked(iconNameUtf8);
    }

    insertCacheLocked(iconName, logicalSize, scale, resolved);
    return resolved;
}
