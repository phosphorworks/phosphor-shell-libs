// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for QObject-free ThemeCore routines: single-pass placeholder
// scanning, zero-allocation color formatting, WCAG contrast math, settings
// validators, and zero steady-state C++ heap allocations.

#include "../src/themecore.h"

#include <QColor>
#include <QString>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <vector>

namespace ThemeCore = PhosphorTheme::ThemeCore;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_THEME_CORE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_THEME_CORE_ASAN 1
#else
#define PHOSPHOR_THEME_CORE_ASAN 0
#endif
#else
#define PHOSPHOR_THEME_CORE_ASAN 0
#endif

namespace {

#if !PHOSPHOR_THEME_CORE_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_THEME_CORE_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
        std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_THEME_CORE_ASAN
        std::atomic_signal_fence(std::memory_order_seq_cst);
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const noexcept
    {
#if !PHOSPHOR_THEME_CORE_ASAN
        std::atomic_signal_fence(std::memory_order_seq_cst);
        return t_allocCount;
#else
        return 0;
#endif
    }
};

} // namespace

#if !PHOSPHOR_THEME_CORE_ASAN
[[gnu::noinline]] void* operator new(std::size_t size)
{
    if (t_countAllocs)
        ++t_allocCount;
    if (size == 0)
        size = 1;
    void* ptr = std::malloc(size);
    if (!ptr)
        std::abort();
    return ptr;
}

[[gnu::noinline]] void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (t_countAllocs)
        ++t_allocCount;
    const std::size_t align = static_cast<std::size_t>(alignment);
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr)
        std::abort();
    return ptr;
}

[[gnu::noinline]] void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

[[gnu::noinline]] void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

[[gnu::noinline]] void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

[[gnu::noinline]] void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestThemeCore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void scansPlaceholdersWithRegexParity()
    {
        ThemeCore::PlaceholderSpan span;

        // Triple brace: skips leading '{' and matches inner placeholder.
        QVERIFY(ThemeCore::findNextPlaceholder(u"{{{primary}}}", 0, span));
        QCOMPARE(span.start, qsizetype{1});
        QCOMPARE(span.end, qsizetype{12});
        QCOMPARE(span.name, u"primary");
        QVERIFY(span.field.isEmpty());

        // Broken prefix followed by valid placeholder must advance by 1, not skip over the valid match.
        QVERIFY(ThemeCore::findNextPlaceholder(u"{{foo {{bar . rgba }}", 0, span));
        QCOMPARE(span.start, qsizetype{6});
        QCOMPARE(span.end, qsizetype{21});
        QCOMPARE(span.name, u"bar");
        QCOMPARE(span.field, u"rgba");

        // ASCII whitespace inside braces and around dot.
        QVERIFY(ThemeCore::findNextPlaceholder(u"{{\t_x1\n.\r\nhex\f}}", 0, span));
        QCOMPARE(span.name, u"_x1");
        QCOMPARE(span.field, u"hex");

        // Malformed placeholders are rejected.
        QVERIFY(!ThemeCore::findNextPlaceholder(u"{{}}", 0, span));
        QVERIFY(!ThemeCore::findNextPlaceholder(u"{{0bad}}", 0, span));
        QVERIFY(!ThemeCore::findNextPlaceholder(u"{{primary.}}", 0, span));
        QVERIFY(!ThemeCore::findNextPlaceholder(u"{{primary.123}}", 0, span));
        QVERIFY(!ThemeCore::findNextPlaceholder(u"{{primary}", 0, span));
        QVERIFY(!ThemeCore::findNextPlaceholder(u"{{a}}", 5, span));
        QVERIFY(!ThemeCore::findNextPlaceholder(u"{{a}}", -1, span));

        // Minimum valid placeholder length (5 chars).
        QVERIFY(ThemeCore::findNextPlaceholder(u"{{a}}", 0, span));
        QCOMPARE(span.start, qsizetype{0});
        QCOMPARE(span.end, qsizetype{5});
        QCOMPARE(span.name, u"a");
    }

    void formatsAllColorFieldsMatchingQt()
    {
        char16_t buf[48];
        const QColor c = QColor::fromRgba(qRgba(59, 130, 246, 128));
        const uint32_t argb = static_cast<uint32_t>(c.rgba());
        const float af = c.alphaF();

        auto fmt = [&](ThemeCore::ColorField f) {
            const qsizetype n = ThemeCore::formatColorField(argb, af, f, buf);
            return QStringView(buf, n).toString();
        };

        QCOMPARE(fmt(ThemeCore::ColorField::Hex), c.name(QColor::HexRgb).toUpper());
        QCOMPARE(fmt(ThemeCore::ColorField::Hexa), c.name(QColor::HexArgb).toUpper());
        QCOMPARE(fmt(ThemeCore::ColorField::Red), QStringLiteral("59"));
        QCOMPARE(fmt(ThemeCore::ColorField::Green), QStringLiteral("130"));
        QCOMPARE(fmt(ThemeCore::ColorField::Blue), QStringLiteral("246"));
        QCOMPARE(fmt(ThemeCore::ColorField::Alpha), QString::number(af, 'f', 3));
        QCOMPARE(fmt(ThemeCore::ColorField::Rgb), QStringLiteral("59, 130, 246"));
        QCOMPARE(fmt(ThemeCore::ColorField::Rgba), QStringLiteral("59, 130, 246, 0.502"));
        QCOMPARE(fmt(ThemeCore::ColorField::Unknown), c.name(QColor::HexRgb).toUpper());

        // Single-digit channels exercise the 1-digit integer formatting branch.
        const uint32_t lowArgb = static_cast<uint32_t>(qRgba(5, 0, 9, 255));
        QCOMPARE(
            QStringView(buf, ThemeCore::formatColorField(lowArgb, 1.0f, ThemeCore::ColorField::Red, buf)).toString(),
            QStringLiteral("5"));
        QCOMPARE(
            QStringView(buf, ThemeCore::formatColorField(lowArgb, 1.0f, ThemeCore::ColorField::Green, buf)).toString(),
            QStringLiteral("0"));
        QCOMPARE(
            QStringView(buf, ThemeCore::formatColorField(lowArgb, 1.0f, ThemeCore::ColorField::Blue, buf)).toString(),
            QStringLiteral("9"));
        QCOMPARE(
            QStringView(buf, ThemeCore::formatColorField(lowArgb, 1.0f, ThemeCore::ColorField::Rgb, buf)).toString(),
            QStringLiteral("5, 0, 9"));

        // Verify exact alpha formatting parity with QString::number(..., 'f', 3) across all 256 alpha values.
        for (int a = 0; a <= 255; ++a) {
            const QColor sample = QColor::fromRgba(qRgba(10, 20, 30, a));
            const qsizetype n = ThemeCore::formatColorField(static_cast<uint32_t>(sample.rgba()), sample.alphaF(),
                                                            ThemeCore::ColorField::Alpha, buf);
            QCOMPARE(QStringView(buf, n).toString(), QString::number(sample.alphaF(), 'f', 3));
        }

        QCOMPARE(ThemeCore::parseColorField(u""), ThemeCore::ColorField::Hex);
        QCOMPARE(ThemeCore::parseColorField(u"hex"), ThemeCore::ColorField::Hex);
        QCOMPARE(ThemeCore::parseColorField(u"hexa"), ThemeCore::ColorField::Hexa);
        QCOMPARE(ThemeCore::parseColorField(u"r"), ThemeCore::ColorField::Red);
        QCOMPARE(ThemeCore::parseColorField(u"red"), ThemeCore::ColorField::Red);
        QCOMPARE(ThemeCore::parseColorField(u"g"), ThemeCore::ColorField::Green);
        QCOMPARE(ThemeCore::parseColorField(u"green"), ThemeCore::ColorField::Green);
        QCOMPARE(ThemeCore::parseColorField(u"b"), ThemeCore::ColorField::Blue);
        QCOMPARE(ThemeCore::parseColorField(u"blue"), ThemeCore::ColorField::Blue);
        QCOMPARE(ThemeCore::parseColorField(u"a"), ThemeCore::ColorField::Alpha);
        QCOMPARE(ThemeCore::parseColorField(u"alpha"), ThemeCore::ColorField::Alpha);
        QCOMPARE(ThemeCore::parseColorField(u"rgb"), ThemeCore::ColorField::Rgb);
        QCOMPARE(ThemeCore::parseColorField(u"rgba"), ThemeCore::ColorField::Rgba);
        QCOMPARE(ThemeCore::parseColorField(u"hax"), ThemeCore::ColorField::Unknown);
    }

    void computesReadableContrastOnDarkAndLightBackgrounds()
    {
        const double darkBg[3] = {
            ThemeCore::srgbLuminance(0.05, 0.08, 0.14),
            ThemeCore::srgbLuminance(0.10, 0.14, 0.22),
            ThemeCore::srgbLuminance(0.03, 0.05, 0.10),
        };
        const ThemeCore::RgbF onDark = ThemeCore::readableOnBackgrounds(0.6, 0.7, 0.4, darkBg, false);
        const double darkFgLum = ThemeCore::srgbLuminance(onDark.r, onDark.g, onDark.b);
        for (const double bg : darkBg) {
            QVERIFY((std::max(darkFgLum, bg) + 0.05) / (std::min(darkFgLum, bg) + 0.05) >= 4.5);
        }

        const double lightBg[3] = {
            ThemeCore::srgbLuminance(0.95, 0.96, 0.98),
            ThemeCore::srgbLuminance(0.88, 0.90, 0.94),
            ThemeCore::srgbLuminance(0.91, 0.93, 0.96),
        };
        const ThemeCore::RgbF onLight = ThemeCore::readableOnBackgrounds(0.6, 0.7, 0.6, lightBg, true);
        const double lightFgLum = ThemeCore::srgbLuminance(onLight.r, onLight.g, onLight.b);
        for (const double bg : lightBg) {
            QVERIFY((std::max(lightFgLum, bg) + 0.05) / (std::min(lightFgLum, bg) + 0.05) >= 4.5);
        }

        // Unsatisfiable mixed backgrounds fall back to pure black (light) or pure white (dark).
        const double impossibleBg[3] = {0.0, 0.5, 1.0};
        const ThemeCore::RgbF fallbackLight = ThemeCore::readableOnBackgrounds(0.5, 0.5, 0.5, impossibleBg, true);
        QCOMPARE(fallbackLight.r, 0.0);
        QCOMPARE(fallbackLight.g, 0.0);
        QCOMPARE(fallbackLight.b, 0.0);
        const ThemeCore::RgbF fallbackDark = ThemeCore::readableOnBackgrounds(0.5, 0.5, 0.5, impossibleBg, false);
        QCOMPARE(fallbackDark.r, 1.0);
        QCOMPARE(fallbackDark.g, 1.0);
        QCOMPARE(fallbackDark.b, 1.0);

        // Achromatic inputs (zero saturation or negative hue) produce neutral gray.
        const ThemeCore::RgbF zeroSat = ThemeCore::hslToRgb(0.4, 0.0, 0.35);
        QCOMPARE(zeroSat.r, 0.35);
        QCOMPARE(zeroSat.g, 0.35);
        QCOMPARE(zeroSat.b, 0.35);
        const ThemeCore::RgbF negHue = ThemeCore::hslToRgb(-1.0, 0.8, 0.65);
        QCOMPARE(negHue.r, 0.65);
        QCOMPARE(negHue.g, 0.65);
        QCOMPARE(negHue.b, 0.65);
    }

    void validatesSchemaTokensWithoutAllocating()
    {
        QVERIFY(ThemeCore::isValidPaletteTokenName(u"primary"));
        QVERIFY(ThemeCore::isValidPaletteTokenName(u"brand_stop_0"));
        QVERIFY(ThemeCore::isValidPaletteTokenName(QString(64, u'a')));
        QVERIFY(!ThemeCore::isValidPaletteTokenName(u""));
        QVERIFY(!ThemeCore::isValidPaletteTokenName(QString(65, u'a')));
        QVERIFY(!ThemeCore::isValidPaletteTokenName(u"Primary"));
        QVERIFY(!ThemeCore::isValidPaletteTokenName(u"0primary"));
        QVERIFY(!ThemeCore::isValidPaletteTokenName(u"bad-key"));

        QVERIFY(ThemeCore::isValidGpuId(u""));
        QVERIFY(ThemeCore::isValidGpuId(u"pci-0000:01:00.0_renderD128"));
        QVERIFY(ThemeCore::isValidGpuId(QString(80, u'a')));
        QVERIFY(!ThemeCore::isValidGpuId(QString(81, u'a')));
        QVERIFY(!ThemeCore::isValidGpuId(u"gpu/0"));

        QVERIFY(ThemeCore::isValidBarWidgetId(u"clock"));
        QVERIFY(ThemeCore::isValidBarWidgetId(u"0widget.name_1-a"));
        QVERIFY(ThemeCore::isValidBarWidgetId(QString(80, u'a')));
        QVERIFY(!ThemeCore::isValidBarWidgetId(u""));
        QVERIFY(!ThemeCore::isValidBarWidgetId(QString(81, u'a')));
        QVERIFY(!ThemeCore::isValidBarWidgetId(u"-leading"));
        QVERIFY(!ThemeCore::isValidBarWidgetId(u"bad id"));

        // Non-BMP emoji surrogate pair and accented text pass. Control chars and >512 fail.
        QVERIFY(ThemeCore::isValidTrayPreferenceKey(u"fallback:m\u00FAsica \U0001F3B5|/StatusNotifierItem"));
        QVERIFY(ThemeCore::isValidTrayPreferenceKey(QString(512, u'x')));
        QVERIFY(!ThemeCore::isValidTrayPreferenceKey(u""));
        QVERIFY(!ThemeCore::isValidTrayPreferenceKey(QString(513, u'x')));
        QVERIFY(!ThemeCore::isValidTrayPreferenceKey(u"id:bad\napp"));
        QVERIFY(!ThemeCore::isValidTrayPreferenceKey(u"id:bad\tapp"));

        QVERIFY(ThemeCore::isPrintableLimited(u"Noto Sans", 80));
        QVERIFY(!ThemeCore::isPrintableLimited(u"bad\nfont", 80));
        QVERIFY(!ThemeCore::isPrintableLimited(QString(81, u'a'), 80));
    }

    void coreRoutinesPerformZeroHeapAllocations()
    {
#if PHOSPHOR_THEME_CORE_ASAN
        QSKIP("Global operator new interposition is disabled under ASan");
#endif
        // Positive baseline: confirm global operator new interposition fires on a vector reservation.
        std::size_t baselineAllocs = 0;
        const void* volatile probeEscape = nullptr;
        {
            std::vector<uint32_t> probe;
            AllocCounter baseline;
            probe.reserve(64);
            probeEscape = probe.data();
            baselineAllocs = baseline.count();
        }
        QVERIFY(probeEscape != nullptr);
        QVERIFY(baselineAllocs >= std::size_t{1});

        const QString sample = QStringLiteral("color: {{primary.rgba}}; border: {{surface_container_high.hexa}};");
        const double bgLum[3] = {0.02, 0.05, 0.01};
        char16_t buf[48];
        std::size_t steadyAllocs = 0;
        uint64_t sink = 0;
        {
            AllocCounter steady;
            for (int i = 0; i < 200; ++i) {
                ThemeCore::PlaceholderSpan span;
                qsizetype pos = 0;
                while (ThemeCore::findNextPlaceholder(sample, pos, span)) {
                    const ThemeCore::ColorField field = ThemeCore::parseColorField(span.field);
                    sink += static_cast<uint64_t>(ThemeCore::formatColorField(0x803B82F6u, 0.502f, field, buf));
                    pos = span.end;
                }
                const ThemeCore::RgbF rgb = ThemeCore::readableOnBackgrounds(0.6, 0.65, 0.5, bgLum, false);
                sink += static_cast<uint64_t>(rgb.r * 100.0);
                sink += ThemeCore::isValidPaletteTokenName(u"surface_container_high") ? 1u : 0u;
                sink += ThemeCore::isValidGpuId(u"pci-0000:01:00.0") ? 1u : 0u;
                sink += ThemeCore::isValidBarWidgetId(u"placementmap") ? 1u : 0u;
                sink += ThemeCore::isValidTrayPreferenceKey(u"id:Nextcloud") ? 1u : 0u;
                sink += ThemeCore::isPrintableLimited(u"Noto Sans", 80) ? 1u : 0u;
            }
            steadyAllocs = steady.count();
        }
        QVERIFY(sink > 0u);
        QCOMPARE(steadyAllocs, std::size_t{0});
    }
};

QTEST_GUILESS_MAIN(TestThemeCore)
#include "test_themecore.moc"
