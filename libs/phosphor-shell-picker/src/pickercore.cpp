// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "pickercore.h"

#include <QString>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>

namespace PhosphorShellPicker::PickerCore {
namespace {

struct ColorBucket
{
    uint64_t count = 0;
    uint64_t rSum = 0;
    uint64_t gSum = 0;
    uint64_t bSum = 0;
};

struct ScoredColor
{
    float score = 0.0f;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    bool chromatic = false;
};

constexpr uint32_t packArgb(uint8_t r, uint8_t g, uint8_t b) noexcept
{
    return 0xff000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

constexpr uint32_t kFallbackGray = 0xff888888u;

bool isAsciiLowerHex(char16_t ch) noexcept
{
    return (ch >= u'0' && ch <= u'9') || (ch >= u'a' && ch <= u'f');
}

} // namespace

std::array<uint32_t, 4> quantizeArgb32(const uint8_t* data, int width, int height, int bytesPerLine) noexcept
{
    if (!data || width <= 0 || height <= 0 || static_cast<int64_t>(bytesPerLine) < static_cast<int64_t>(width) * 4) {
        return {kFallbackGray, kFallbackGray, kFallbackGray, kFallbackGray};
    }

    constexpr std::size_t kBucketCount = 512;
    std::array<ColorBucket, kBucketCount> buckets{};

    for (int y = 0; y < height; ++y) {
        const uint8_t* row = data + static_cast<std::ptrdiff_t>(y) * bytesPerLine;
        for (int x = 0; x < width; ++x) {
            uint32_t px = 0;
            std::memcpy(&px, row + static_cast<std::size_t>(x) * sizeof(uint32_t), sizeof(px));
            if ((px >> 24) < 128u) {
                continue;
            }
            const uint32_t r = (px >> 16) & 0xffu;
            const uint32_t g = (px >> 8) & 0xffu;
            const uint32_t b = px & 0xffu;
            const std::size_t idx = ((r >> 5) << 6) | ((g >> 5) << 3) | (b >> 5);
            ColorBucket& bucket = buckets[idx];
            ++bucket.count;
            bucket.rSum += r;
            bucket.gSum += g;
            bucket.bSum += b;
        }
    }

    std::array<ScoredColor, kBucketCount> ranked{};
    std::size_t rankedCount = 0;
    bool hasChromatic = false;

    for (const ColorBucket& bucket : buckets) {
        if (bucket.count == 0) {
            continue;
        }
        const auto r = static_cast<uint8_t>(bucket.rSum / bucket.count);
        const auto g = static_cast<uint8_t>(bucket.gSum / bucket.count);
        const auto b = static_cast<uint8_t>(bucket.bSum / bucket.count);

        const float rf = static_cast<float>(r) / 255.0f;
        const float gf = static_cast<float>(g) / 255.0f;
        const float bf = static_cast<float>(b) / 255.0f;
        const float cmax = std::max({rf, gf, bf});
        const float cmin = std::min({rf, gf, bf});
        const float delta = cmax - cmin;
        const float lightness = 0.5f * (cmax + cmin);
        float saturation = 0.0f;
        if (delta > 0.0f) {
            const float denom = (lightness <= 0.5f) ? (cmax + cmin) : (2.0f - cmax - cmin);
            saturation = denom > 0.0f ? std::min(1.0f, delta / denom) : 0.0f;
        }

        const bool chromatic = saturation >= 0.18f && lightness >= 0.18f && lightness <= 0.85f;
        hasChromatic = hasChromatic || chromatic;
        const float score = static_cast<float>(bucket.count) * (0.05f + saturation) * std::max(0.05f, lightness);
        ranked[rankedCount++] = ScoredColor{score, r, g, b, chromatic};
    }

    // Large shadows and neutral backgrounds should not displace characteristic colors.
    if (hasChromatic) {
        std::size_t write = 0;
        for (std::size_t i = 0; i < rankedCount; ++i) {
            if (ranked[i].chromatic) {
                ranked[write++] = ranked[i];
            }
        }
        rankedCount = write;
    }

    std::sort(ranked.begin(), ranked.begin() + static_cast<std::ptrdiff_t>(rankedCount),
              [](const ScoredColor& a, const ScoredColor& b) noexcept {
                  return a.score > b.score;
              });

    std::array<uint32_t, 4> chosen{};
    std::array<uint8_t, 4> chosenR{};
    std::array<uint8_t, 4> chosenG{};
    std::array<uint8_t, 4> chosenB{};
    std::size_t chosenCount = 0;

    for (std::size_t i = 0; i < rankedCount && chosenCount < 4; ++i) {
        const ScoredColor& c = ranked[i];
        bool distinct = true;
        for (std::size_t j = 0; j < chosenCount; ++j) {
            const int dist = std::abs(static_cast<int>(c.r) - static_cast<int>(chosenR[j]))
                + std::abs(static_cast<int>(c.g) - static_cast<int>(chosenG[j]))
                + std::abs(static_cast<int>(c.b) - static_cast<int>(chosenB[j]));
            if (dist < 64) {
                distinct = false;
                break;
            }
        }
        if (distinct) {
            chosen[chosenCount] = packArgb(c.r, c.g, c.b);
            chosenR[chosenCount] = c.r;
            chosenG[chosenCount] = c.g;
            chosenB[chosenCount] = c.b;
            ++chosenCount;
        }
    }

    if (chosenCount == 0) {
        chosen[0] = kFallbackGray;
        chosenCount = 1;
    }
    while (chosenCount < 4) {
        chosen[chosenCount++] = chosen[0];
    }
    return chosen;
}

bool isImageFileName(QStringView fileName) noexcept
{
    const qsizetype slash = fileName.lastIndexOf(u'/');
    const QStringView base = (slash >= 0) ? fileName.sliced(slash + 1) : fileName;
    const qsizetype dot = base.lastIndexOf(u'.');
    if (dot < 0 || dot + 1 >= base.size()) {
        return false;
    }
    const QStringView ext = base.sliced(dot + 1);
    static constexpr std::array<QLatin1StringView, 8> kSuffixes{{
        QLatin1StringView("png"),
        QLatin1StringView("jpg"),
        QLatin1StringView("jpeg"),
        QLatin1StringView("webp"),
        QLatin1StringView("avif"),
        QLatin1StringView("jxl"),
        QLatin1StringView("bmp"),
        QLatin1StringView("svg"),
    }};
    for (const QLatin1StringView candidate : kSuffixes) {
        if (ext.compare(candidate, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

int64_t parseResolutionArea(QStringView baseName) noexcept
{
    const qsizetype n = baseName.size();
    qsizetype i = 0;
    while (i < n) {
        if (baseName[i] < u'0' || baseName[i] > u'9') {
            ++i;
            continue;
        }
        int64_t w = 0;
        bool overflow = false;
        while (i < n && baseName[i] >= u'0' && baseName[i] <= u'9') {
            const int digit = baseName[i].unicode() - u'0';
            if (w > ((std::numeric_limits<int64_t>::max)() - digit) / 10) {
                overflow = true;
            } else {
                w = w * 10 + digit;
            }
            ++i;
        }
        if (i < n && baseName[i] == u'x' && i + 1 < n && baseName[i + 1] >= u'0' && baseName[i + 1] <= u'9') {
            ++i;
            int64_t h = 0;
            while (i < n && baseName[i] >= u'0' && baseName[i] <= u'9') {
                const int digit = baseName[i].unicode() - u'0';
                if (h > ((std::numeric_limits<int64_t>::max)() - digit) / 10) {
                    overflow = true;
                } else {
                    h = h * 10 + digit;
                }
                ++i;
            }
            if (overflow || w <= 0 || h <= 0) {
                return 0;
            }
            if (w > (std::numeric_limits<int64_t>::max)() / h) {
                return 0;
            }
            return w * h;
        }
    }
    return 0;
}

bool isValidPaletteTokenName(QStringView name) noexcept
{
    if (name.isEmpty() || name.size() > 64) {
        return false;
    }
    const char16_t first = name[0].unicode();
    if (first < u'a' || first > u'z') {
        return false;
    }
    for (qsizetype i = 1; i < name.size(); ++i) {
        const char16_t ch = name[i].unicode();
        const bool ok = (ch >= u'a' && ch <= u'z') || (ch >= u'0' && ch <= u'9') || ch == u'_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

QStringView stripContentHashPrefix(QStringView baseName) noexcept
{
    if (baseName.size() < 13 || baseName[12] != u'-') {
        return baseName;
    }
    for (qsizetype i = 0; i < 12; ++i) {
        if (!isAsciiLowerHex(baseName[i].unicode())) {
            return baseName;
        }
    }
    return baseName.sliced(13);
}

} // namespace PhosphorShellPicker::PickerCore
