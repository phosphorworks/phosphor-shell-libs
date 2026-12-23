// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QMutex>
#include <QString>
#include <QStringView>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// Freedesktop XDG Icon Theme Specification (0.13) file lookup.
// Searches active and fallback icon themes plus pixmaps directories without a
// platform icon theme. Call on the GUI thread because it reads QIcon theme names.
class XdgIconLookup
{
public:
    static XdgIconLookup& instance();

    // Resolves an XDG icon name (e.g. "audio-volume-high-symbolic", "firefox")
    // to an absolute file path on disk, or an empty QString if not found.
    [[nodiscard]] QString resolveIconPath(const QString& iconName, int logicalSize, int scale = 1);

    // Invalidates all parsed theme indices and cached lookup paths.
    void clearCache();

    // Rejects empty names, ".", or names containing path separators, "..", or NUL.
    [[nodiscard]] static bool isSafeIconName(QStringView name) noexcept;

    // Returns true when an icon name or file/URL path ends with "-symbolic"
    // (ignoring query/fragment and standard icon file extensions).
    [[nodiscard]] static bool isSymbolicIconName(QStringView nameOrPath) noexcept;

private:
    enum class DirType : uint8_t {
        Fixed,
        Scalable,
        Threshold,
    };

    struct DirEntry
    {
        std::string relativePathUtf8;
        int size = 0;
        int scale = 1;
        int minSize = 0;
        int maxSize = 0;
        int threshold = 2;
        DirType type = DirType::Threshold;

        [[nodiscard]] bool matchesSize(int targetSize, int targetScale) const noexcept;
        /// How much larger (or smaller, when negative) than the target the closest size of this directory is.
        [[nodiscard]] int sizeDelta(int targetSize, int targetScale) const noexcept;
    };

    struct ThemeData
    {
        std::vector<std::string> rootsUtf8;
        std::vector<DirEntry> dirs;
        std::vector<QString> inherits;
    };

    struct CacheEntry
    {
        QString name;
        int size = 0;
        int scale = 0;
        QString resolvedPath;
        bool occupied = false;
    };

    static constexpr std::size_t kPathCacheCapacity = 512;
    static constexpr std::size_t kMaxThemes = 64;

    XdgIconLookup() = default;

    void refreshEnvironmentLocked();
    const ThemeData& ensureThemeParsedLocked(const QString& themeName);
    void ensureThemeChainLocked();
    [[nodiscard]] QString probeThemeLocked(const ThemeData& theme, const std::string& iconNameUtf8, int logicalSize,
                                           int scale) const;
    [[nodiscard]] QString probePixmapsLocked(const std::string& iconNameUtf8) const;
    [[nodiscard]] const CacheEntry* findCacheLocked(const QString& iconName, int logicalSize, int scale) const noexcept;
    void insertCacheLocked(const QString& iconName, int logicalSize, int scale, const QString& resolvedPath);

    mutable QMutex m_mutex;

    // Environment snapshot for automatic invalidation when XDG dirs or theme change.
    QString m_envDataHome;
    QString m_envDataDirs;
    QString m_envHome;
    QString m_activeTheme;
    QString m_fallbackTheme;
    bool m_initialized = false;

    std::vector<std::string> m_iconSearchDirsUtf8;
    std::vector<std::string> m_pixmapSearchDirsUtf8;
    std::unordered_map<QString, ThemeData> m_themes;
    std::vector<QString> m_themeChain;
    bool m_chainBuilt = false;

    std::array<CacheEntry, kPathCacheCapacity> m_pathCache{};
    std::size_t m_cacheNextSlot = 0;
};
