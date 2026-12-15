// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for QObject-free PickerCore routines. Covers stack-allocated
// ARGB32 color quantization, image suffix matching, resolution parsing,
// palette token validation, content-hash stripping, and zero heap allocations.

#include "../src/pickercore.h"

#include <QColor>
#include <QImage>
#include <QTest>

#include <array>
#include <atomic>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

namespace PickerCore = PhosphorShellPicker::PickerCore;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_PICKER_CORE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_PICKER_CORE_ASAN 1
#else
#define PHOSPHOR_PICKER_CORE_ASAN 0
#endif
#else
#define PHOSPHOR_PICKER_CORE_ASAN 0
#endif

namespace {

#if !PHOSPHOR_PICKER_CORE_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_PICKER_CORE_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
        std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_PICKER_CORE_ASAN
        std::atomic_signal_fence(std::memory_order_seq_cst);
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const noexcept
    {
#if !PHOSPHOR_PICKER_CORE_ASAN
        std::atomic_signal_fence(std::memory_order_seq_cst);
        return t_allocCount;
#else
        return 0;
#endif
    }
};

} // namespace

#if !PHOSPHOR_PICKER_CORE_ASAN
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

class TestPickerCore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void quantizesChromaticAndMonochromeBuffers()
    {
        // Chromatic pixels dominate over a dark neutral background.
        QImage chromatic(16, 16, QImage::Format_ARGB32);
        chromatic.fill(QColor(10, 10, 10, 255));
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) {
                chromatic.setPixel(x, y, qRgba(220, 60, 60, 255));
            }
            for (int x = 8; x < 16; ++x) {
                chromatic.setPixel(x, y, qRgba(60, 180, 220, 255));
            }
        }
        const auto colors = PickerCore::quantizeArgb32(chromatic.constBits(), chromatic.width(), chromatic.height(),
                                                       static_cast<int>(chromatic.bytesPerLine()));
        // Both chromatic clusters rank ahead of the dark neutral background and fill the remaining slots.
        const bool matchesExpectedPair = (colors[0] == 0xffdc3c3cu && colors[1] == 0xff3cb4dcu)
            || (colors[0] == 0xff3cb4dcu && colors[1] == 0xffdc3c3cu);
        QVERIFY(matchesExpectedPair);
        QVERIFY(colors[0] != colors[1]);
        QCOMPARE(colors[2], colors[0]);
        QCOMPARE(colors[3], colors[0]);

        // Near-duplicate clusters in distinct histogram buckets within RGB Manhattan distance < 64 collapse.
        QImage nearDup(8, 8, QImage::Format_ARGB32);
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 4; ++x) {
                nearDup.setPixel(x, y, qRgba(200, 40, 40, 255));
            }
            for (int x = 4; x < 8; ++x) {
                nearDup.setPixel(x, y, qRgba(230, 40, 40, 255));
            }
        }
        const auto collapsed = PickerCore::quantizeArgb32(nearDup.constBits(), nearDup.width(), nearDup.height(),
                                                          static_cast<int>(nearDup.bytesPerLine()));
        QCOMPARE(collapsed[0], 0xffe62828u);
        QCOMPARE(collapsed[1], collapsed[0]);
        QCOMPARE(collapsed[2], collapsed[0]);
        QCOMPARE(collapsed[3], collapsed[0]);

        // Alpha 127 is skipped while alpha 128 participates in quantization.
        QImage alphaEdge(4, 2, QImage::Format_ARGB32);
        for (int x = 0; x < 4; ++x) {
            alphaEdge.setPixel(x, 0, qRgba(220, 40, 40, 127));
            alphaEdge.setPixel(x, 1, qRgba(40, 180, 220, 128));
        }
        const auto alphaColors = PickerCore::quantizeArgb32(
            alphaEdge.constBits(), alphaEdge.width(), alphaEdge.height(), static_cast<int>(alphaEdge.bytesPerLine()));
        QCOMPARE(alphaColors[0], 0xff28b4dcu);
        QCOMPARE(alphaColors[1], 0xff28b4dcu);

        // Unaligned base pointer and odd padded row stride decode without misaligned loads.
        constexpr int kStrideWidth = 4;
        constexpr int kStrideHeight = 2;
        constexpr int kOddStride = kStrideWidth * 4 + 3;
        std::vector<uint8_t> unalignedBuf(static_cast<std::size_t>(1 + kStrideHeight * kOddStride), 0xaa);
        uint8_t* const unalignedStart = unalignedBuf.data() + 1;
        const uint32_t teal = 0xff20c0a0u;
        for (int y = 0; y < kStrideHeight; ++y) {
            uint8_t* row = unalignedStart + static_cast<std::size_t>(y * kOddStride);
            for (int x = 0; x < kStrideWidth; ++x) {
                std::memcpy(row + static_cast<std::size_t>(x * 4), &teal, sizeof(teal));
            }
        }
        const auto unalignedColors =
            PickerCore::quantizeArgb32(unalignedStart, kStrideWidth, kStrideHeight, kOddStride);
        QCOMPARE(unalignedColors[0], teal);
        QCOMPARE(unalignedColors[1], teal);
        QCOMPARE(unalignedColors[2], teal);
        QCOMPARE(unalignedColors[3], teal);

        // Monochrome fallback preserves grays when no chromatic pixels exist.
        QImage mono(8, 8, QImage::Format_ARGB32);
        mono.fill(QColor(140, 140, 140, 255));
        const auto monoColors = PickerCore::quantizeArgb32(mono.constBits(), mono.width(), mono.height(),
                                                           static_cast<int>(mono.bytesPerLine()));
        QCOMPARE(monoColors[0], 0xff8c8c8cu);
        QCOMPARE(monoColors[3], 0xff8c8c8cu);

        // Fully transparent image falls back to #888888.
        QImage transparent(8, 8, QImage::Format_ARGB32);
        transparent.fill(QColor(255, 0, 0, 0));
        const auto fallback =
            PickerCore::quantizeArgb32(transparent.constBits(), transparent.width(), transparent.height(),
                                       static_cast<int>(transparent.bytesPerLine()));
        QCOMPARE(fallback[0], 0xff888888u);
        QCOMPARE(fallback[3], 0xff888888u);

        // Invalid dimensions, short strides, and int-overflow widths fall back safely without reading data.
        const auto invalid = PickerCore::quantizeArgb32(nullptr, 0, 0, 0);
        QCOMPARE(invalid[0], 0xff888888u);
        const std::array<uint8_t, 4> tinyBuf{0, 0, 0, 0};
        const auto shortStride = PickerCore::quantizeArgb32(tinyBuf.data(), 4, 1, 8);
        QCOMPARE(shortStride[0], 0xff888888u);
        const auto overflowWidth = PickerCore::quantizeArgb32(tinyBuf.data(), INT_MAX / 2, 1, 16);
        QCOMPARE(overflowWidth[0], 0xff888888u);
    }

    void classifiesImageFileNamesAndResolutions()
    {
        QVERIFY(PickerCore::isImageFileName(u"wall.png"));
        QVERIFY(PickerCore::isImageFileName(u"/dir/sub/PHOTO.JPG"));
        QVERIFY(PickerCore::isImageFileName(u"archive.tar.webp"));
        QVERIFY(PickerCore::isImageFileName(u"art.svg"));
        QVERIFY(!PickerCore::isImageFileName(u"notes.txt"));
        QVERIFY(!PickerCore::isImageFileName(u"dir.png/noext"));
        QVERIFY(!PickerCore::isImageFileName(u"trailing."));
        QVERIFY(!PickerCore::isImageFileName(u""));

        QCOMPARE(PickerCore::parseResolutionArea(u"3840x2160"), int64_t{3840} * 2160);
        QCOMPARE(PickerCore::parseResolutionArea(u"prefix_1920x1080_dark"), int64_t{1920} * 1080);
        QCOMPARE(PickerCore::parseResolutionArea(u"unnamed"), int64_t{0});
        QCOMPARE(PickerCore::parseResolutionArea(u"1920x"), int64_t{0});
        QCOMPARE(PickerCore::parseResolutionArea(u"99999999999999999999x2"), int64_t{0});
        QCOMPARE(PickerCore::parseResolutionArea(u"4000000000x4000000000"), int64_t{0});
    }

    void validatesTokenNamesAndStripsHashPrefix()
    {
        QVERIFY(PickerCore::isValidPaletteTokenName(u"surface"));
        QVERIFY(PickerCore::isValidPaletteTokenName(u"brand_stop_0"));
        QVERIFY(PickerCore::isValidPaletteTokenName(QString(64, QLatin1Char('a'))));
        QVERIFY(!PickerCore::isValidPaletteTokenName(u""));
        QVERIFY(!PickerCore::isValidPaletteTokenName(QString(65, QLatin1Char('a'))));
        QVERIFY(!PickerCore::isValidPaletteTokenName(u"Surface"));
        QVERIFY(!PickerCore::isValidPaletteTokenName(u"0surface"));
        QVERIFY(!PickerCore::isValidPaletteTokenName(u"surface-dim"));

        QCOMPARE(PickerCore::stripContentHashPrefix(u"0123456789ab-sunrise"), u"sunrise");
        QCOMPARE(PickerCore::stripContentHashPrefix(u"0123456789AB-sunrise"), u"0123456789AB-sunrise");
        QCOMPARE(PickerCore::stripContentHashPrefix(u"short-name"), u"short-name");
    }

    void coreRoutinesPerformZeroHeapAllocations()
    {
        // Verify global operator new interposition fires on a vector reservation.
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
#if !PHOSPHOR_PICKER_CORE_ASAN
        QVERIFY(baselineAllocs >= std::size_t{1});
#else
        Q_UNUSED(baselineAllocs)
#endif

        QImage img(64, 64, QImage::Format_ARGB32);
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                img.setPixel(x, y, qRgba((x * 4) & 0xff, (y * 4) & 0xff, ((x + y) * 2) & 0xff, 255));
            }
        }

        std::size_t steadyAllocs = 0;
        uint64_t sink = 0;
        {
            AllocCounter steady;
            for (int i = 0; i < 100; ++i) {
                const auto colors = PickerCore::quantizeArgb32(img.constBits(), img.width(), img.height(),
                                                               static_cast<int>(img.bytesPerLine()));
                sink += colors[0];
                sink += PickerCore::isImageFileName(u"3840x2160.PNG") ? 1u : 0u;
                sink += static_cast<uint64_t>(PickerCore::parseResolutionArea(u"3840x2160"));
                sink += PickerCore::isValidPaletteTokenName(u"surface_container_high") ? 2u : 0u;
                sink += static_cast<uint64_t>(PickerCore::stripContentHashPrefix(u"abcdef012345-view").size());
            }
            steadyAllocs = steady.count();
        }
        QVERIFY(sink != 0u);
#if !PHOSPHOR_PICKER_CORE_ASAN
        QCOMPARE(steadyAllocs, std::size_t{0});
#else
        Q_UNUSED(steadyAllocs)
#endif
    }
};

QTEST_GUILESS_MAIN(TestPickerCore)
#include "test_pickercore.moc"
