// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceIconTheme/IconThemeResolver.h>
#include <PhosphorServiceIconTheme/IconThemeStore.h>

#include <QCoreApplication>
#include <QFile>
#include <QIcon>
#include <QImageReader>
#include <QLoggingCategory>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QStringView>
#include <QtEndian>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>

Q_LOGGING_CATEGORY(lcIconTheme, "phosphor.service.icontheme")

namespace PhosphorServiceIconTheme {

namespace detail {

/// Fixed-capacity FIFO cache with an L1-resident open-addressed lookup table.
///
/// Supports zero-allocation heterogeneous lookups over `(theme, name, extraDir,
/// size, scale)` without building concatenated `QString` keys.
class ResolvedImageCache
{
public:
    static constexpr uint16_t kCacheLimit = 256;
    static constexpr uint16_t kBucketCount = 512;
    static constexpr uint16_t kBucketMask = kBucketCount - 1;
    static constexpr uint16_t kEmptyBucket = 0xFFFFu;

    ResolvedImageCache()
    {
        m_buckets.fill(kEmptyBucket);
    }

    [[nodiscard]] static uint64_t hashKey(QStringView theme, QStringView name, QStringView extraDir, int size,
                                          int scale) noexcept
    {
        constexpr uint64_t kFnvOffset = 14695981039346656037ull;
        constexpr uint64_t kFnvPrime = 1099511628211ull;

        auto mixU32 = [&](uint64_t h, uint32_t v) noexcept -> uint64_t {
            h ^= v;
            h *= kFnvPrime;
            return h;
        };
        auto mixString = [&](uint64_t h, QStringView sv) noexcept -> uint64_t {
            const char16_t* data = sv.utf16();
            const qsizetype len = sv.size();
            for (qsizetype i = 0; i < len; ++i) {
                h ^= static_cast<uint64_t>(data[i]);
                h *= kFnvPrime;
            }
            // Domain separator outside UTF-16 code unit range (0..0xFFFF) so adjacent
            // string fields cannot collide across boundaries.
            h ^= 0x10000ull;
            h *= kFnvPrime;
            return h;
        };

        uint64_t h = kFnvOffset;
        h = mixString(h, theme);
        h = mixString(h, name);
        h = mixString(h, extraDir);
        h = mixU32(h, static_cast<uint32_t>(size));
        h = mixU32(h, static_cast<uint32_t>(scale));
        // Final avalanche (splitmix64).
        h ^= h >> 30;
        h *= 0xbf58476d1ce4e5b9ull;
        h ^= h >> 27;
        h *= 0x94d049bb133111ebull;
        h ^= h >> 31;
        return h;
    }

    [[nodiscard]] const QImage* find(QStringView theme, QStringView name, QStringView extraDir, int size, int scale,
                                     uint64_t hash) const noexcept
    {
        uint16_t pos = static_cast<uint16_t>(hash & kBucketMask);
        for (uint16_t probes = 0; probes < kBucketCount; ++probes) {
            const uint16_t slot = m_buckets[pos];
            if (slot == kEmptyBucket) {
                return nullptr;
            }
            const Entry& e = m_entries[slot];
            if (e.hash == hash && e.size == size && e.scale == scale && QStringView(e.name) == name
                && QStringView(e.theme) == theme && QStringView(e.extraDir) == extraDir) {
                return &e.image;
            }
            pos = static_cast<uint16_t>((pos + 1u) & kBucketMask);
        }
        return nullptr;
    }

    QImage insertOrGet(const QString& theme, const QString& name, const QString& extraDir, int size, int scale,
                       uint64_t hash, const QImage& image)
    {
        if (const QImage* existing = find(theme, name, extraDir, size, scale, hash)) {
            return *existing;
        }

        const uint16_t slot = m_ringHead;
        m_ringHead = static_cast<uint16_t>((m_ringHead + 1u) % kCacheLimit);

        if (m_entries[slot].occupied) {
            removeSlotFromBuckets(slot, m_entries[slot].hash);
        }

        Entry& e = m_entries[slot];
        e.theme = theme;
        e.name = name;
        e.extraDir = extraDir;
        e.size = size;
        e.scale = scale;
        e.hash = hash;
        e.image = image;
        e.occupied = true;

        insertSlotIntoBuckets(slot, hash);
        return image;
    }

    void clear()
    {
        for (Entry& e : m_entries) {
            if (e.occupied) {
                e = Entry{};
            }
        }
        m_buckets.fill(kEmptyBucket);
        m_ringHead = 0;
    }

private:
    struct Entry
    {
        QString theme;
        QString name;
        QString extraDir;
        int size = 0;
        int scale = 0;
        uint64_t hash = 0;
        QImage image;
        bool occupied = false;
    };

    void insertSlotIntoBuckets(uint16_t slot, uint64_t hash) noexcept
    {
        uint16_t pos = static_cast<uint16_t>(hash & kBucketMask);
        for (uint16_t probes = 0; probes < kBucketCount; ++probes) {
            if (m_buckets[pos] == kEmptyBucket) {
                m_buckets[pos] = slot;
                return;
            }
            pos = static_cast<uint16_t>((pos + 1u) & kBucketMask);
        }
    }

    void removeSlotFromBuckets(uint16_t targetSlot, uint64_t hash) noexcept
    {
        uint16_t pos = static_cast<uint16_t>(hash & kBucketMask);
        for (uint16_t probes = 0; probes < kBucketCount; ++probes) {
            const uint16_t slot = m_buckets[pos];
            if (slot == kEmptyBucket) {
                return;
            }
            if (slot == targetSlot) {
                // Backward-shift deletion preserves linear probing invariants with no tombstones.
                uint16_t hole = pos;
                uint16_t curr = static_cast<uint16_t>((pos + 1u) & kBucketMask);
                while (m_buckets[curr] != kEmptyBucket) {
                    const uint16_t currSlot = m_buckets[curr];
                    const uint16_t home = static_cast<uint16_t>(m_entries[currSlot].hash & kBucketMask);
                    const uint16_t distHole = static_cast<uint16_t>((hole - home) & kBucketMask);
                    const uint16_t distCurr = static_cast<uint16_t>((curr - home) & kBucketMask);
                    if (distHole < distCurr) {
                        m_buckets[hole] = currSlot;
                        hole = curr;
                    }
                    curr = static_cast<uint16_t>((curr + 1u) & kBucketMask);
                }
                m_buckets[hole] = kEmptyBucket;
                return;
            }
            pos = static_cast<uint16_t>((pos + 1u) & kBucketMask);
        }
    }

    std::array<Entry, kCacheLimit> m_entries{};
    std::array<uint16_t, kBucketCount> m_buckets{};
    uint16_t m_ringHead = 0;
};

} // namespace detail

namespace {

[[nodiscard]] QString detectPlatformThemeName()
{
    QString name = QIcon::themeName();
    if (name.isEmpty()) {
        name = QStringLiteral("hicolor");
    }
    return name;
}

} // namespace

class IconThemeResolver::Private
{
public:
    Private()
    {
        store.setSearchPaths(IconThemeStore::defaultXdgSearchPaths());
    }

    mutable QMutex mutex;
    QString configuredTheme; ///< Empty means autodetect via QIcon::themeName().
    mutable IconThemeStore store;
    mutable detail::ResolvedImageCache resolvedCache;
    uint64_t cacheEpoch = 0;
};

IconThemeResolver* IconThemeResolver::instance()
{
    // Parent to QCoreApplication so teardown runs before atexit() and before Qt tears
    // down its meta-object system.
    static IconThemeResolver* s_instance = new IconThemeResolver(QCoreApplication::instance());
    return s_instance;
}

IconThemeResolver::IconThemeResolver(QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
}

IconThemeResolver::~IconThemeResolver() = default;

void IconThemeResolver::setThemeName(const QString& themeName)
{
    if (!themeName.isEmpty() && IconThemeStore::isUnsafeThemeName(themeName)) {
        qCWarning(lcIconTheme) << "rejected unsafe theme name:" << themeName;
        return;
    }
    QMutexLocker locker(&d->mutex);
    if (d->configuredTheme == themeName) {
        return;
    }
    d->configuredTheme = themeName;
    ++d->cacheEpoch;
    d->resolvedCache.clear();
    // Refresh the XDG search paths on every theme switch so runtime changes to
    // XDG_DATA_HOME / XDG_DATA_DIRS take effect.
    d->store.setSearchPaths(IconThemeStore::defaultXdgSearchPaths());
    locker.unlock();
    Q_EMIT themeChanged();
}

QString IconThemeResolver::themeName() const
{
    QMutexLocker locker(&d->mutex);
    return d->configuredTheme.isEmpty() ? detectPlatformThemeName() : d->configuredTheme;
}

QImage IconThemeResolver::iconForName(const QString& name, int size, int scale, const QString& extraThemeDir) const
{
    if (name.isEmpty() || size <= 0 || scale <= 0) {
        return {};
    }

    if (IconThemeStore::isUnsafeIconName(name) || IconThemeStore::isUnsafeIconDir(extraThemeDir)) {
        qCWarning(lcIconTheme) << "rejected unsafe icon lookup name=" << name << " extraThemeDir=" << extraThemeDir;
        return {};
    }

    // Phase 1: check the zero-allocation cache and resolve the on-disk path under the lock.
    QString themeSnapshot;
    QString path;
    uint64_t keyHash = 0;
    uint64_t epoch = 0;
    const int targetScale =
        static_cast<int>(std::min<int64_t>(static_cast<int64_t>(size) * static_cast<int64_t>(scale), INT_MAX));
    {
        QMutexLocker locker(&d->mutex);

        QString detectedTheme;
        QStringView themeView;
        if (d->configuredTheme.isEmpty()) {
            detectedTheme = detectPlatformThemeName();
            themeView = detectedTheme;
        } else {
            themeView = d->configuredTheme;
        }

        keyHash = detail::ResolvedImageCache::hashKey(themeView, name, extraThemeDir, size, scale);
        if (const QImage* cached = d->resolvedCache.find(themeView, name, extraThemeDir, size, scale, keyHash)) {
            return *cached;
        }

        path = d->store.resolveIconPath(name, size, scale, themeView, extraThemeDir);
        if (path.isEmpty()) {
            return {};
        }
        epoch = d->cacheEpoch;
        themeSnapshot = d->configuredTheme.isEmpty() ? detectedTheme : d->configuredTheme;
    }

    // Phase 2: decode outside the mutex so image I/O does not block concurrent callers.
    QImageReader reader(path);
    if (path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive)) {
        reader.setScaledSize(QSize(targetScale, targetScale));
    }
    QImage img = reader.read();
    if (img.isNull()) {
        qCDebug(lcIconTheme) << "QImageReader failed for" << path << ":" << reader.errorString();
        return {};
    }

    // Phase 3: insert into the resolved cache unless a theme switch invalidated this epoch.
    {
        QMutexLocker locker(&d->mutex);
        if (d->cacheEpoch != epoch) {
            return img;
        }
        return d->resolvedCache.insertOrGet(themeSnapshot, name, extraThemeDir, size, scale, keyHash, img);
    }
}

bool IconThemeResolver::followsTextColor(const QString& name, int size, int scale, const QString& extraThemeDir) const
{
    if (name.isEmpty() || size <= 0 || scale <= 0 || IconThemeStore::isUnsafeIconName(name)
        || IconThemeStore::isUnsafeIconDir(extraThemeDir)) {
        return false;
    }
    QString path;
    {
        QMutexLocker locker(&d->mutex);
        const QString theme = d->configuredTheme.isEmpty() ? detectPlatformThemeName() : d->configuredTheme;
        path = d->store.resolveIconPath(name, size, scale, theme, extraThemeDir);
    }
    if (path.isEmpty()) {
        return false;
    }
    if (name.endsWith(QLatin1String("-symbolic"))) {
        return true;
    }
    if (!path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive)) {
        return false;
    }
    static constexpr qint64 kMaxSvgBytes = 4 * 1024 * 1024;
    QFile file(path);
    if (file.size() > kMaxSvgBytes || !file.open(QIODevice::ReadOnly)) {
        return false;
    }
    static const QRegularExpression rule(QStringLiteral(R"(\.ColorScheme-Text\s*\{[^}]*?(?<![-\w])color\s*:)"));
    return QString::fromLatin1(file.readAll()).contains(rule);
}

QImage IconThemeResolver::decodePixmaps(const QList<QPair<QSize, QByteArray>>& pixmaps, int size)
{
    if (pixmaps.isEmpty()) {
        return {};
    }

    // Pick the pixmap closest to size from above using 64-bit arithmetic to avoid
    // signed overflow on adversarial wire dimensions.
    qsizetype bestIdx = 0;
    int64_t bestScore = 0;
    bool hasBest = false;
    const int64_t targetSize = static_cast<int64_t>(size);
    for (qsizetype i = 0; i < pixmaps.size(); ++i) {
        const QSize& dimSize = pixmaps[i].first;
        const int64_t dim = static_cast<int64_t>(std::max(dimSize.width(), dimSize.height()));
        const int64_t score = (dim >= targetSize) ? (dim - targetSize) : ((targetSize - dim) + 1000);
        if (!hasBest || score < bestScore) {
            bestScore = score;
            bestIdx = i;
            hasBest = true;
        }
    }

    const auto& [pxSize, bytes] = pixmaps.at(bestIdx);
    static constexpr int kMaxIconDim = 4096;
    const int width = pxSize.width();
    const int height = pxSize.height();
    if (width <= 0 || height <= 0 || width > kMaxIconDim || height > kMaxIconDim) {
        return {};
    }
    const qint64 expected = static_cast<qint64>(width) * static_cast<qint64>(height) * 4;
    if (bytes.size() < expected) {
        return {};
    }

    QImage img(width, height, QImage::Format_ARGB32);
    if (img.isNull()) {
        return {};
    }

    // Source bytes from QByteArray are not guaranteed 4-byte aligned; use the
    // unaligned-safe qFromBigEndian<quint32>(const void*) overload.
    const auto* src = reinterpret_cast<const unsigned char*>(bytes.constData());
    const qsizetype rowBytes = static_cast<qsizetype>(width) * 4;
    if (img.bytesPerLine() == rowBytes) {
        auto* dst = reinterpret_cast<quint32*>(img.bits());
        const qsizetype pixelCount = static_cast<qsizetype>(width) * static_cast<qsizetype>(height);
        for (qsizetype i = 0; i < pixelCount; ++i) {
            dst[i] = qFromBigEndian<quint32>(src + i * 4);
        }
    } else {
        unsigned char* dstBase = img.bits();
        const qsizetype stride = img.bytesPerLine();
        for (int y = 0; y < height; ++y) {
            auto* dstRow = reinterpret_cast<quint32*>(dstBase + static_cast<qsizetype>(y) * stride);
            const unsigned char* srcRow = src + static_cast<qsizetype>(y) * rowBytes;
            for (int x = 0; x < width; ++x) {
                dstRow[x] = qFromBigEndian<quint32>(srcRow + static_cast<qsizetype>(x) * 4);
            }
        }
    }
    return img;
}

bool IconThemeResolver::isMask(const QImage& image)
{
    if (image.isNull()) {
        return false;
    }
    // The edge of a shape has a low alpha, where the color is not exact.
    constexpr int kMinAlpha = 64;
    constexpr int kMaxSpread = 24;
    const QImage pixels = image.convertToFormat(QImage::Format_ARGB32);
    int darkest = 255;
    int lightest = 0;
    bool visible = false;
    for (int y = 0; y < pixels.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            const QRgb pixel = line[x];
            if (qAlpha(pixel) < kMinAlpha) {
                continue;
            }
            const auto [low, high] = std::minmax({qRed(pixel), qGreen(pixel), qBlue(pixel)});
            darkest = std::min(darkest, low);
            lightest = std::max(lightest, high);
            if (lightest - darkest > kMaxSpread) {
                return false;
            }
            visible = true;
        }
    }
    return visible;
}

} // namespace PhosphorServiceIconTheme
