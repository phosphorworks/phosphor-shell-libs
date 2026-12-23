// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for phosphor-theme hot paths: TemplateEngine rendering,
// ShellPalette derivation, AppearanceStore validation and preset queries,
// and PaletteStore token lookup and defaults reset.

#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorTheme/PaletteStore.h>
#include <PhosphorTheme/ShellPalette.h>
#include <PhosphorTheme/TemplateEngine.h>

#include <QColor>
#include <QString>
#include <QTest>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <chrono>

using PhosphorTheme::AppearanceStore;
using PhosphorTheme::PaletteStore;
using PhosphorTheme::ShellPalette;
using PhosphorTheme::TemplateEngine;

class TestThemeBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        m_palette = PaletteStore::defaultPalette();
        m_palette.insert(QStringLiteral("scrim"), QColor::fromRgba(qRgba(5, 9, 22, 180)));

        // Realistic multi-section stylesheet template with ~40 placeholders across all formats.
        m_template = QStringLiteral(
            ":root {\n"
            "  --bg: {{background}};\n"
            "  --on-bg: {{on_background.hex}};\n"
            "  --surface: {{surface}};\n"
            "  --surface-dim: {{surface_dim.hexa}};\n"
            "  --surface-bright: {{surface_bright}};\n"
            "  --surface-low: {{surface_container_low}};\n"
            "  --surface-med: {{surface_container}};\n"
            "  --surface-high: {{surface_container_high}};\n"
            "  --surface-highest: {{surface_container_highest}};\n"
            "  --on-surface: {{on_surface}};\n"
            "  --on-surface-var: {{on_surface_variant}};\n"
            "  --primary: {{primary}};\n"
            "  --primary-rgb: {{primary.rgb}};\n"
            "  --primary-rgba: {{primary.rgba}};\n"
            "  --primary-r: {{primary.r}}; --primary-g: {{primary.g}}; --primary-b: {{primary.b}};\n"
            "  --on-primary: {{on_primary}};\n"
            "  --primary-container: {{primary_container}};\n"
            "  --secondary: {{secondary}};\n"
            "  --secondary-rgb: {{secondary.rgb}};\n"
            "  --tertiary: {{tertiary}};\n"
            "  --tertiary-rgb: {{tertiary.rgb}};\n"
            "  --error: {{error}};\n"
            "  --error-rgba: {{error.rgba}};\n"
            "  --outline: {{outline}};\n"
            "  --outline-var: {{outline_variant}};\n"
            "  --scrim-alpha: {{scrim.alpha}};\n"
            "  --scrim-rgba: {{scrim.rgba}};\n"
            "  --scrim-hexa: {{scrim.hexa}};\n"
            "  --success: {{success}};\n"
            "  --warning: {{warning}};\n"
            "  --info: {{info}};\n"
            "  --stop-0: {{brand_stop_0}}; --stop-1: {{brand_stop_1}};\n"
            "  --stop-2: {{brand_stop_2}}; --stop-3: {{brand_stop_3}};\n"
            "  --stop-0-rgb: {{brand_stop_0.rgb}}; --stop-1-rgb: {{brand_stop_1.rgb}};\n"
            "  --stop-2-rgb: {{brand_stop_2.rgb}}; --stop-3-rgb: {{brand_stop_3.rgb}};\n"
            "}\n");

        m_fullSettings = AppearanceStore::defaults();
        QVariantMap libColors;
        for (auto it = m_palette.constBegin(); it != m_palette.constEnd(); ++it) {
            libColors.insert(it.key(), it.value().value<QColor>().name(QColor::HexRgb));
        }
        m_fullSettings.insert(QStringLiteral("palette"), QStringLiteral("library"));
        m_fullSettings.insert(QStringLiteral("libraryPaletteName"), QStringLiteral("Phosphor"));
        m_fullSettings.insert(QStringLiteral("libraryPalette"), libColors);
        m_fullSettings.insert(QStringLiteral("statsGpuId"), QStringLiteral("pci-0000:01:00.0"));
        m_fullSettings.insert(QStringLiteral("trayOrder"),
                              QVariantList{QStringLiteral("id:Nextcloud"), QStringLiteral("id:Steam")});
        m_fullSettings.insert(QStringLiteral("trayVisibility"),
                              QVariantMap{{QStringLiteral("id:Nextcloud"), QStringLiteral("pinned")},
                                          {QStringLiteral("id:Steam"), QStringLiteral("auto")}});

        m_wallpaperDark = AppearanceStore::defaults();
        m_wallpaperDark.insert(QStringLiteral("palette"), QStringLiteral("wallpaper"));
        m_wallpaperDark.insert(QStringLiteral("material"), QStringLiteral("glass"));
        m_wallpaperDark.insert(QStringLiteral("wallpaperColors"),
                               QVariantList{QStringLiteral("#3b82f6"), QStringLiteral("#a855f7"),
                                            QStringLiteral("#22d3ee"), QStringLiteral("#f43f5e")});

        m_wallpaperLight = m_wallpaperDark;
        m_wallpaperLight.insert(QStringLiteral("colorMode"), QStringLiteral("light"));
    }

    void templateEngineRender()
    {
        const QString warm = TemplateEngine::render(m_template, m_palette);
        QVERIFY(!warm.contains(QStringLiteral("{{")));

        constexpr int kOps = 200;
        auto run = [&]() {
            qsizetype total = 0;
            for (int i = 0; i < kOps; ++i) {
                total += TemplateEngine::render(m_template, m_palette).size();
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
            qInfo("[bench] templateEngineRender (%d ops): %lld us", kOps, us);
        }

        qsizetype total = 0;
        QBENCHMARK {
            total = run();
        }
        QVERIFY(total > 0);
    }

    void shellPaletteFromSettings()
    {
        const QVariantMap defaults = AppearanceStore::defaults();
        QCOMPARE(ShellPalette::fromSettings(m_fullSettings).stops.size(), qsizetype{4});
        constexpr int kOps = 200;
        auto run = [&]() {
            int acc = 0;
            for (int i = 0; i < kOps; ++i) {
                const ShellPalette a = ShellPalette::fromSettings(defaults);
                const ShellPalette b = ShellPalette::fromSettings(m_wallpaperDark);
                const ShellPalette c = ShellPalette::fromSettings(m_wallpaperLight);
                const ShellPalette d = ShellPalette::fromSettings(m_fullSettings);
                acc += a.surface.red() + b.text.green() + c.muted.blue() + d.stops.first().red();
            }
            return acc;
        };

        QVERIFY(run() != 0);

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const int acc = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QVERIFY(acc != 0);
            qInfo("[bench] shellPaletteFromSettings (%d ops): %lld us", kOps, us);
        }

        int acc = 0;
        QBENCHMARK {
            acc = run();
        }
        QVERIFY(acc != 0);
    }

    void appearanceStoreValidate()
    {
        QVariantMap out;
        QVERIFY(AppearanceStore::validate(m_fullSettings, out));

        constexpr int kOps = 200;
        auto run = [&]() {
            int ok = 0;
            for (int i = 0; i < kOps; ++i) {
                QVariantMap validated;
                ok += AppearanceStore::validate(m_fullSettings, validated) ? 1 : 0;
            }
            return ok;
        };

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const int ok = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(ok, kOps);
            qInfo("[bench] appearanceStoreValidate (%d ops): %lld us", kOps, us);
        }

        int ok = 0;
        QBENCHMARK {
            ok = run();
        }
        QCOMPARE(ok, kOps);
    }

    void appearanceStoreCurrentPresetAndDefaults()
    {
        AppearanceStore store{QString()};
        QCOMPARE(store.currentPreset(), QStringLiteral("phosphor"));

        constexpr int kOps = 500;
        auto run = [&]() {
            qsizetype acc = 0;
            for (int i = 0; i < kOps; ++i) {
                acc += store.currentPreset().size();
                acc += AppearanceStore::defaults().size();
            }
            return acc;
        };

        QVERIFY(run() > 0);

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const qsizetype acc = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QVERIFY(acc > 0);
            qInfo("[bench] appearanceStoreCurrentPresetAndDefaults (%d ops): %lld us", kOps, us);
        }

        qsizetype acc = 0;
        QBENCHMARK {
            acc = run();
        }
        QVERIFY(acc > 0);
    }

    void paletteStoreDefaultAndReset()
    {
        PaletteStore store;
        const std::array<QString, 8> lookupKeys{
            QStringLiteral("surface"),      QStringLiteral("on_surface"),   QStringLiteral("primary"),
            QStringLiteral("on_primary"),   QStringLiteral("secondary"),    QStringLiteral("tertiary"),
            QStringLiteral("brand_stop_0"), QStringLiteral("brand_stop_3"),
        };

        constexpr int kOps = 500;
        auto run = [&]() {
            int acc = 0;
            for (int i = 0; i < kOps; ++i) {
                acc += static_cast<int>(PaletteStore::defaultPalette().size());
                store.resetToDefaults();
                for (const QString& key : lookupKeys) {
                    acc += store.token(key).red();
                }
            }
            return acc;
        };

        QVERIFY(run() > 0);

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const int acc = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QVERIFY(acc > 0);
            qInfo("[bench] paletteStoreDefaultAndReset (%d ops): %lld us", kOps, us);
        }

        int acc = 0;
        QBENCHMARK {
            acc = run();
        }
        QVERIFY(acc > 0);
    }

private:
    QVariantMap m_palette;
    QString m_template;
    QVariantMap m_fullSettings;
    QVariantMap m_wallpaperDark;
    QVariantMap m_wallpaperLight;
};

QTEST_GUILESS_MAIN(TestThemeBenchmark)
#include "test_theme_benchmark.moc"
