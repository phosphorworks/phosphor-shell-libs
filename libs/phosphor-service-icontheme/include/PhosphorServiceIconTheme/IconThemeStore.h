// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceIconTheme/phosphorserviceicontheme_export.h>

#include <QString>
#include <QStringList>
#include <QStringView>

#include <climits>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace PhosphorServiceIconTheme {

/// Generational handle identifying a loaded icon theme in `IconThemeStore`.
///
/// A default-constructed handle has `generation == 0` and is invalid. Any handle
/// obtained before `IconThemeStore::clearThemes()` or `setSearchPaths()` fails
/// `isAlive()` safely instead of reading stale theme slots.
struct IconThemeHandle
{
    uint32_t index = 0;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const IconThemeHandle&) const noexcept = default;
};
static_assert(sizeof(IconThemeHandle) == 8);

/// XDG Icon Theme Specification directory matching kind.
enum class IconDirectoryType : uint8_t {
    Threshold = 0,
    Fixed = 1,
    Scalable = 2,
};

/// Hot per-directory geometry record for XDG size matching and distance scoring.
///
/// Stored contiguously across all loaded themes, separate from cold relative path
/// and context strings in `IconDirectoryCold`.
struct IconDirectoryHot
{
    int32_t size = 0;
    int32_t scale = 1;
    int32_t minSize = 0;
    int32_t maxSize = 0;
    int32_t threshold = 2;
    IconDirectoryType type = IconDirectoryType::Threshold;
    uint8_t reserved0 = 0;
    uint16_t reserved1 = 0;

    /// Return true when this directory matches @p targetSize at @p targetScale
    /// per XDG Icon Theme Specification 0.13 `DirectoryMatchesSize`.
    [[nodiscard]] constexpr bool matchesSize(int targetSize, int targetScale) const noexcept
    {
        if (size <= 0 || scale <= 0 || targetSize <= 0 || targetScale <= 0 || scale != targetScale) {
            return false;
        }
        if (type == IconDirectoryType::Fixed) {
            return size == targetSize;
        }
        if (type == IconDirectoryType::Scalable) {
            return targetSize >= minSize && targetSize <= maxSize;
        }
        const int64_t thr = threshold < 0 ? 0 : static_cast<int64_t>(threshold);
        const int64_t lo = static_cast<int64_t>(size) - thr;
        const int64_t hi = static_cast<int64_t>(size) + thr;
        const int64_t target = static_cast<int64_t>(targetSize);
        return target >= lo && target <= hi;
    }

    /// Return scaled-pixel distance per XDG Icon Theme Specification 0.13
    /// `DirectorySizeDistance`. Smaller is closer. 0 is an exact fit.
    [[nodiscard]] constexpr int sizeDistance(int targetSize, int targetScale) const noexcept
    {
        if (size <= 0 || scale <= 0 || targetSize <= 0 || targetScale <= 0) {
            return INT_MAX;
        }
        const int64_t targetScaled = static_cast<int64_t>(targetSize) * static_cast<int64_t>(targetScale);
        const int64_t dirScale = static_cast<int64_t>(scale);
        int64_t dist = 0;

        if (type == IconDirectoryType::Fixed) {
            const int64_t dirScaled = static_cast<int64_t>(size) * dirScale;
            dist = dirScaled >= targetScaled ? (dirScaled - targetScaled) : (targetScaled - dirScaled);
        } else if (type == IconDirectoryType::Scalable) {
            const int64_t clampedMin = minSize < 0 ? 0 : static_cast<int64_t>(minSize);
            const int64_t clampedMax = maxSize < clampedMin ? clampedMin : static_cast<int64_t>(maxSize);
            const int64_t minScaled = clampedMin * dirScale;
            const int64_t maxScaled = clampedMax * dirScale;
            if (targetScaled < minScaled) {
                dist = minScaled - targetScaled;
            } else if (targetScaled > maxScaled) {
                dist = targetScaled - maxScaled;
            }
        } else {
            const int64_t thr = threshold < 0 ? 0 : static_cast<int64_t>(threshold);
            const int64_t lo = static_cast<int64_t>(size) > thr ? (static_cast<int64_t>(size) - thr) : 0;
            const int64_t hi = static_cast<int64_t>(size) + thr;
            const int64_t loScaled = lo * dirScale;
            const int64_t hiScaled = hi * dirScale;
            if (targetScaled < loScaled) {
                dist = loScaled - targetScaled;
            } else if (targetScaled > hiScaled) {
                dist = targetScaled - hiScaled;
            }
        }

        if (dist < 0) {
            return 0;
        }
        if (dist > static_cast<int64_t>(INT_MAX)) {
            return INT_MAX;
        }
        return static_cast<int>(dist);
    }
};
static_assert(sizeof(IconDirectoryHot) == 24);

/// Cold per-directory string metadata paired by index with `IconDirectoryHot`.
struct IconDirectoryCold
{
    std::string relativePathUtf8; ///< Relative path under theme root, e.g. "32x32/apps".
    QString context; ///< Cold XDG Context value, e.g. "Applications".
};

/// QObject-free, GUI-free XDG icon theme index store and path resolver.
///
/// Parses `index.theme` files in a streaming pass over a reusable byte buffer.
/// Stores themes in a generational slot map with separate hot and cold
/// directory tables. Flattens theme inheritance chains into contiguous handle
/// slices and probes candidate paths with reusable UTF-8 scratch buffers.
///
/// Not internally synchronized. Callers that share an instance across threads
/// must guard access externally, as `IconThemeResolver` does with its mutex.
class PHOSPHORSERVICEICONTHEME_EXPORT IconThemeStore
{
public:
    IconThemeStore();
    ~IconThemeStore();

    IconThemeStore(const IconThemeStore&) = delete;
    IconThemeStore& operator=(const IconThemeStore&) = delete;
    IconThemeStore(IconThemeStore&&) noexcept;
    IconThemeStore& operator=(IconThemeStore&&) noexcept;

    /// Compute the XDG icon search paths (`~/.icons`, `$XDG_DATA_HOME/icons`,
    /// `$XDG_DATA_DIRS/icons`, `/usr/share/pixmaps`) with duplicates removed.
    [[nodiscard]] static QStringList defaultXdgSearchPaths();

    /// Reject icon names containing `/`, `\`, `..`, or NUL.
    [[nodiscard]] static bool isUnsafeIconName(QStringView name) noexcept;

    /// Reject theme names containing `/`, `\`, `..`, or NUL.
    [[nodiscard]] static bool isUnsafeThemeName(QStringView name) noexcept;

    /// Reject override directories containing `..` traversal segments or NUL.
    [[nodiscard]] static bool isUnsafeIconDir(QStringView dir) noexcept;

    /// Replace the active search paths and invalidate all cached theme indices.
    void setSearchPaths(const QStringList& paths);
    [[nodiscard]] QStringList searchPaths() const;

    /// Invalidate all loaded themes and bump slot generations.
    void clearThemes();

    /// Load and cache @p themeName (and its inheritance chain) if not already cached.
    /// Returns an invalid handle when @p themeName is empty or unsafe.
    [[nodiscard]] IconThemeHandle ensureThemeLoaded(QStringView themeName);

    /// Return the handle for an already-loaded theme, or an invalid handle if absent.
    [[nodiscard]] IconThemeHandle findTheme(QStringView themeName) const noexcept;

    /// Return true when @p handle identifies a live theme slot in this store.
    [[nodiscard]] bool isAlive(IconThemeHandle handle) const noexcept;

    /// Number of live loaded themes currently cached in this store.
    [[nodiscard]] uint32_t themeCount() const noexcept;

    /// Contiguous hot directory records belonging to @p handle.
    [[nodiscard]] std::span<const IconDirectoryHot> directoriesHot(IconThemeHandle handle) const noexcept;

    /// Contiguous cold directory records belonging to @p handle.
    [[nodiscard]] std::span<const IconDirectoryCold> directoriesCold(IconThemeHandle handle) const noexcept;

    /// Pre-flattened depth-first inheritance chain starting with @p handle itself.
    [[nodiscard]] std::span<const IconThemeHandle> inheritanceChain(IconThemeHandle handle) const noexcept;

    /// Resolve an icon file path on disk per XDG Icon Theme Specification 0.13.
    ///
    /// Probes @p extraThemeDir as a flat directory first when non-empty, then walks
    /// the flattened inheritance chain of @p themeName, and finally probes unthemed
    /// roots in `searchPaths()`. Returns an empty string on invalid inputs or miss.
    [[nodiscard]] QString resolveIconPath(QStringView iconName, int size, int scale, QStringView themeName,
                                          QStringView extraThemeDir = {});

    /// UTF-8 variant of `resolveIconPath()` that writes the matched path into @p outPath
    /// without allocating once @p outPath and internal scratch buffers have capacity.
    /// Returns true when a matching file exists on disk.
    [[nodiscard]] bool resolveIconPathUtf8(std::string_view iconNameUtf8, int size, int scale, QStringView themeName,
                                           std::string_view extraThemeDirUtf8, std::string& outPath);

private:
    class Private;
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceIconTheme
