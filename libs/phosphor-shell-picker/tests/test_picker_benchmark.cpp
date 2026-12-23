// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for phosphor-shell-picker hot paths: wallpaper image color
// quantization, image filename classification, theme preset palette checks,
// and appearance preset listing.

#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorShellPicker/AppearanceLibrary.h>
#include <PhosphorShellPicker/ThemePresets.h>
#include <PhosphorTheme/PaletteStore.h>
#include <PhosphorShellPicker/WallpaperCandidates.h>
#include <PhosphorTheme/AppearanceStore.h>

#include <QImage>
#include <QTemporaryDir>
#include <QTest>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <chrono>

using PhosphorShellPicker::AppearanceLibrary;
using PhosphorShellPicker::ThemePresets;
using PhosphorShellPicker::WallpaperCandidates;

class TestPickerBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        PhosphorPaths::setAppDirectoryName(QStringLiteral("test-picker-bench"));
        QVERIFY(m_tempDir.isValid());
        // Create a 64x64 colorful gradient PNG so inspectImage exercises multiple quantization buckets.
        QImage img(64, 64, QImage::Format_ARGB32);
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                const int r = (x * 4) & 0xff;
                const int g = (y * 4) & 0xff;
                const int b = ((x + y) * 2) & 0xff;
                img.setPixel(x, y, qRgba(r, g, b, 255));
            }
        }
        m_imagePath = m_tempDir.filePath(QStringLiteral("gradient.png"));
        QVERIFY(img.save(m_imagePath));
        m_paletteFixture = QStringLiteral(PHOSPHOR_PICKER_FIXTURES) + QStringLiteral("/palettes/Ember.json");
    }

    void inspectImageQuantize()
    {
        const QVariantMap warm = AppearanceLibrary::inspectImage(m_imagePath);
        QCOMPARE(warm.value(QStringLiteral("colors")).toList().size(), qsizetype{4});

        constexpr int kOps = 50;
        auto run = [&]() {
            qsizetype total = 0;
            for (int i = 0; i < kOps; ++i) {
                total += AppearanceLibrary::inspectImage(m_imagePath).value(QStringLiteral("colors")).toList().size();
            }
            return total;
        };

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const qsizetype total = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(total, qsizetype{kOps * 4});
            qInfo("[bench] inspectImageQuantize (%d ops): %lld us", kOps, us);
        }

        qsizetype total = 0;
        QBENCHMARK {
            total = run();
        }
        QCOMPARE(total, qsizetype{kOps * 4});
    }

    void wallpaperIsImageFile()
    {
        const std::array<QString, 8> names{
            QStringLiteral("3840x2160.png"),  QStringLiteral("wallpaper.JPG"), QStringLiteral("photo.webp"),
            QStringLiteral("horizon.avif"),   QStringLiteral("notes.txt"),     QStringLiteral("README"),
            QStringLiteral("archive.tar.gz"), QStringLiteral("vector.svg"),
        };

        constexpr int kRounds = 2000;
        auto run = [&]() {
            int hits = 0;
            for (int r = 0; r < kRounds; ++r) {
                for (const auto& name : names) {
                    hits += WallpaperCandidates::isImageFile(name) ? 1 : 0;
                }
            }
            return hits;
        };

        QCOMPARE(run(), kRounds * 5);

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const int hits = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(hits, kRounds * 5);
            qInfo("[bench] wallpaperIsImageFile (%d ops): %lld us", kRounds * 8, us);
        }

        int hits = 0;
        QBENCHMARK {
            hits = run();
        }
        QCOMPARE(hits, kRounds * 5);
    }

    void themePresetsChecks()
    {
        ThemePresets presets;
        const QVariantMap palette = PhosphorTheme::PaletteStore::defaultPalette();
        QVERIFY(presets.isCompletePalette(palette));

        constexpr int kOps = 500;
        auto run = [&]() {
            int ok = 0;
            for (int i = 0; i < kOps; ++i) {
                const QVariantMap p = PhosphorTheme::PaletteStore::defaultPalette();
                ok += presets.isCompletePalette(p) ? 1 : 0;
                ok += static_cast<int>(ThemePresets::swatchesFor(p).size());
            }
            return ok;
        };

        QCOMPARE(run(), kOps * 7);

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const int ok = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(ok, kOps * 7);
            qInfo("[bench] themePresetsChecks (%d ops): %lld us", kOps, us);
        }

        int ok = 0;
        QBENCHMARK {
            ok = run();
        }
        QCOMPARE(ok, kOps * 7);
    }

    void themePresetsReadPaletteFile()
    {
        const QVariantMap warm = ThemePresets::readPaletteFile(m_paletteFixture);
        QVERIFY(!warm.isEmpty());

        constexpr int kOps = 200;
        auto run = [&]() {
            qsizetype total = 0;
            for (int i = 0; i < kOps; ++i) {
                total += ThemePresets::readPaletteFile(m_paletteFixture).size();
            }
            return total;
        };

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const qsizetype total = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QVERIFY(total > 0);
            qInfo("[bench] themePresetsReadPaletteFile (%d ops): %lld us", kOps, us);
        }

        qsizetype total = 0;
        QBENCHMARK {
            total = run();
        }
        QVERIFY(total > 0);
    }

    void appearancePresetsListing()
    {
        PhosphorTheme::AppearanceStore store(m_tempDir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, m_tempDir.path());

        constexpr int kOps = 200;
        auto run = [&]() {
            qsizetype total = 0;
            for (int i = 0; i < kOps; ++i) {
                total += library.presets().size();
            }
            return total;
        };

        QCOMPARE(run(), qsizetype{kOps * 3});

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const qsizetype total = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(total, qsizetype{kOps * 3});
            qInfo("[bench] appearancePresetsListing (%d ops): %lld us", kOps, us);
        }

        qsizetype total = 0;
        QBENCHMARK {
            total = run();
        }
        QCOMPARE(total, qsizetype{kOps * 3});
    }

private:
    QTemporaryDir m_tempDir;
    QString m_imagePath;
    QString m_paletteFixture;
};

QTEST_GUILESS_MAIN(TestPickerBenchmark)
#include "test_picker_benchmark.moc"
