// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for KeyboardState in phosphor-shell-lock. Measures CPU time and
// verifies zero C++ operator new heap allocations across modifier updates and
// layout/Caps Lock readouts.

#include "keyboardstate.h"

#include <QByteArray>
#include <QString>
#include <QTest>

#include <xkbcommon/xkbcommon.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <utility>

using PhosphorShellLock::KeyboardState;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_LOCK_BENCH_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_LOCK_BENCH_ASAN 1
#else
#define PHOSPHOR_LOCK_BENCH_ASAN 0
#endif
#else
#define PHOSPHOR_LOCK_BENCH_ASAN 0
#endif

struct BenchKeymap
{
    QByteArray text;
    uint32_t capsMask = 0;
};

namespace {

#if !PHOSPHOR_LOCK_BENCH_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
thread_local std::size_t t_allocBytes = 0;
#endif

struct AllocScope
{
    AllocScope()
    {
#if !PHOSPHOR_LOCK_BENCH_ASAN
        t_allocCount = 0;
        t_allocBytes = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocScope()
    {
#if !PHOSPHOR_LOCK_BENCH_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const noexcept
    {
#if !PHOSPHOR_LOCK_BENCH_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
    [[nodiscard]] std::size_t bytes() const noexcept
    {
#if !PHOSPHOR_LOCK_BENCH_ASAN
        return t_allocBytes;
#else
        return 0;
#endif
    }
};

BenchKeymap compileBenchKeymap()
{
    BenchKeymap result;
    xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_ENVIRONMENT_NAMES);
    const xkb_rule_names names{"evdev", "pc105", "us,de", "", ""};
    xkb_keymap* keymap = context ? xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS) : nullptr;
    if (keymap) {
        char* text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
        result.text = QByteArray(text);
        std::free(text);
        const xkb_mod_index_t idx = xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_CAPS);
        if (idx != XKB_MOD_INVALID && idx < 32) {
            result.capsMask = 1u << idx;
        }
        xkb_keymap_unref(keymap);
    }
    xkb_context_unref(context);
    return result;
}

} // namespace

#if !PHOSPHOR_LOCK_BENCH_ASAN
void* operator new(std::size_t size)
{
    if (t_countAllocs) {
        ++t_allocCount;
        t_allocBytes += size;
    }
    if (size == 0)
        size = 1;
    void* ptr = std::malloc(size);
    if (!ptr)
        std::abort();
    return ptr;
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (t_countAllocs) {
        ++t_allocCount;
        t_allocBytes += size;
    }
    const std::size_t align = static_cast<std::size_t>(alignment);
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr)
        std::abort();
    return ptr;
}

void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestLockKeyboardBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        m_keymap = compileBenchKeymap();
        if (m_keymap.text.isEmpty() || m_keymap.capsMask == 0) {
            QSKIP("no xkb data with Caps Lock modifier to compile a keymap from");
        }
    }

    void modifierUpdateAndReadout()
    {
        KeyboardState state;
        bool loaded = false;
        std::size_t loadAllocCount = 0;
        {
            AllocScope loadAllocs;
            loaded = state.setKeymap(m_keymap.text);
            loadAllocCount = loadAllocs.count();
        }
        QVERIFY(loaded);
#if !PHOSPHOR_LOCK_BENCH_ASAN
        QVERIFY(loadAllocCount >= std::size_t{1});
#else
        Q_UNUSED(loadAllocCount)
#endif

        constexpr int kOps = 10000;
        const auto runBatch = [&]() {
            qsizetype totalLen = 0;
            int capsHits = 0;
            for (int i = 0; i < kOps; ++i) {
                const uint32_t locked = (i & 1) ? m_keymap.capsMask : 0u;
                const uint32_t group = static_cast<uint32_t>((i >> 1) & 1);
                state.updateModifiers(0, 0, locked, group);
                totalLen += state.layoutName().size();
                capsHits += state.capsLock() ? 1 : 0;
            }
            return std::pair{totalLen, capsHits};
        };

        // Warm up before timing.
        const auto [warmLen, warmCaps] = runBatch();
        QVERIFY(warmLen > 0);
        QCOMPARE(warmCaps, kOps / 2);

        static bool logged = false;
        if (!logged) {
            logged = true;
            std::size_t allocCount = 0;
            std::size_t allocBytes = 0;
            long long us = 0;
            qsizetype len = 0;
            int caps = 0;
            {
                AllocScope allocs;
                const auto t0 = std::chrono::steady_clock::now();
                const auto res = runBatch();
                us = static_cast<long long>(
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0)
                        .count());
                len = res.first;
                caps = res.second;
                allocCount = allocs.count();
                allocBytes = allocs.bytes();
            }
            QVERIFY(len > 0);
            QCOMPARE(caps, kOps / 2);
#if !PHOSPHOR_LOCK_BENCH_ASAN
            qInfo("[bench] modifierUpdateAndReadout (%d ops): %lld us, %zu allocs, %zu bytes", kOps, us, allocCount,
                  allocBytes);
            QCOMPARE(allocCount, std::size_t{0});
#else
            Q_UNUSED(allocCount)
            Q_UNUSED(allocBytes)
            qInfo("[bench] modifierUpdateAndReadout (%d ops): %lld us, allocs n/a (ASan)", kOps, us);
#endif
        }

        qsizetype totalLen = 0;
        int capsHits = 0;
        QBENCHMARK {
            const auto [len, caps] = runBatch();
            totalLen = len;
            capsHits = caps;
        }
        QVERIFY(totalLen > 0);
        QCOMPARE(capsHits, kOps / 2);
    }

private:
    BenchKeymap m_keymap;
};

QTEST_GUILESS_MAIN(TestLockKeyboardBenchmark)
#include "test_lockkeyboard_benchmark.moc"
