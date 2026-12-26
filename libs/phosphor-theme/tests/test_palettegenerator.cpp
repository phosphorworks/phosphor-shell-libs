// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/PaletteGenerator.h>
#include <PhosphorTheme/PaletteStore.h>
#include <PhosphorTheme/ShellPalette.h>
#include <PhosphorTheme/TemplateFanout.h>
#include <PhosphorTheme/WallpaperScheme.h>

#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iterator>
#include <numbers>
#include <unistd.h>
#include <utility>

using namespace PhosphorTheme;

namespace {

QImage solidImage(int w, int h, const QColor& c)
{
    QImage img(w, h, QImage::Format_RGBA8888);
    img.fill(c);
    return img;
}

QImage stripedImage(int w, int h, std::initializer_list<QColor> stripes)
{
    QImage img(w, h, QImage::Format_RGBA8888);
    QPainter painter(&img);
    const int count = static_cast<int>(stripes.size());
    const int band = std::max(1, w / count);
    int x = 0;
    for (const QColor& c : stripes) {
        painter.fillRect(x, 0, band, h, c);
        x += band;
    }
    if (x < w) {
        painter.fillRect(x, 0, w - x, h, *std::prev(stripes.end()));
    }
    return img;
}

double luminance(const QColor& c)
{
    const auto lin = [](double v) {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

double oklabChroma(const QColor& c)
{
    const auto lin = [](double v) {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    const double r = lin(c.redF());
    const double g = lin(c.greenF());
    const double b = lin(c.blueF());
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double bb = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    return std::hypot(a, bb);
}

double oklabHueDeg(const QColor& c)
{
    const auto lin = [](double v) {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    const double r = lin(c.redF());
    const double g = lin(c.greenF());
    const double b = lin(c.blueF());
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double bb = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    double deg = std::atan2(bb, a) * (180.0 / std::numbers::pi);
    if (deg < 0.0) {
        deg += 360.0;
    }
    return deg;
}

double hueDistanceDeg(double a, double b)
{
    const double d = std::fmod(std::abs(a - b), 360.0);
    return std::min(d, 360.0 - d);
}

QColor tok(const QVariantMap& map, const char* name)
{
    return map.value(QString::fromLatin1(name)).value<QColor>();
}

bool writeTextFile(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return f.write(bytes) == bytes.size();
}

} // namespace

class TestPaletteGenerator : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // -----------------------------------------------------------------------
    // 1. Seed extraction across vibrant, dark, bright, and neutral/gray images
    // -----------------------------------------------------------------------
    void extractSeed_vibrantDarkBrightAndNeutral()
    {
        bool achromatic = true;

        // Vibrant teal image.
        const QColor tealSeed = PaletteGenerator::extractSeedColor(solidImage(64, 64, QColor(0x14, 0xB8, 0xA6)),
                                                                   QStringLiteral("saturation"), &achromatic);
        QVERIFY(tealSeed.isValid());
        QVERIFY(!achromatic);
        QVERIFY(hueDistanceDeg(oklabHueDeg(tealSeed), oklabHueDeg(QColor(0x14, 0xB8, 0xA6))) < 5.0);

        // Dark navy image with subtle color.
        const QColor navySeed = PaletteGenerator::extractSeedColor(
            stripedImage(64, 64, {QColor(0x14, 0x1A, 0x2A), QColor(0x23, 0x30, 0x4A)}), QStringLiteral("saturation"),
            &achromatic);
        QVERIFY(navySeed.isValid());
        QVERIFY(!achromatic);
        QVERIFY(navySeed.blue() > navySeed.red());

        // Bright warm pastel image.
        const QColor pastelSeed = PaletteGenerator::extractSeedColor(solidImage(64, 64, QColor(0xF5, 0xC6, 0xA5)),
                                                                     QStringLiteral("saturation"), &achromatic);
        QVERIFY(pastelSeed.isValid());
        QVERIFY(!achromatic);
        QVERIFY(pastelSeed.red() > pastelSeed.blue());

        // Pure gray and near-neutral gray (with slight compression noise):
        // must produce an achromatic gray key color instead of amplifying noise.
        for (const QImage& grayImg : {
                 stripedImage(64, 64, {QColor(0x30, 0x30, 0x30), QColor(0xD0, 0xD0, 0xD0)}),
                 stripedImage(64, 64, {QColor(0x40, 0x3E, 0x3C), QColor(0xC8, 0xC4, 0xC0)}),
                 solidImage(64, 64, QColor(0x80, 0x80, 0x80)),
             }) {
            achromatic = false;
            const QColor graySeed =
                PaletteGenerator::extractSeedColor(grayImg, QStringLiteral("saturation"), &achromatic);
            QVERIFY(graySeed.isValid());
            QVERIFY(achromatic);
            QVERIFY2(oklabChroma(graySeed) < 0.002, qPrintable(graySeed.name()));
            QCOMPARE(graySeed.red(), graySeed.green());
            QCOMPARE(graySeed.green(), graySeed.blue());

            // Generated tokens must keep source_color and brand stops gray (no phantom blue).
            for (const QString& mode : {QStringLiteral("dark"), QStringLiteral("light")}) {
                const QVariantMap tokens = PaletteGenerator::generateFromImage(grayImg, mode);
                QVERIFY(!tokens.isEmpty());
                QVERIFY2(oklabChroma(tok(tokens, TokenNames::SourceColor)) < 0.002,
                         qPrintable(tok(tokens, TokenNames::SourceColor).name()));
                QVERIFY2(oklabChroma(tok(tokens, TokenNames::Primary)) < 0.002,
                         qPrintable(tok(tokens, TokenNames::Primary).name()));
                for (int i = 0; i < 4; ++i) {
                    const QColor stop = tokens.value(ShellPalette::brandStopName(i)).value<QColor>();
                    QVERIFY2(oklabChroma(stop) < 0.002, qPrintable(stop.name()));
                }
            }
        }

        // Transparent image degrades cleanly to neutral gray.
        achromatic = false;
        const QColor transparentSeed = PaletteGenerator::extractSeedColor(solidImage(32, 32, QColor(0, 0, 0, 0)),
                                                                          QStringLiteral("saturation"), &achromatic);
        QVERIFY(transparentSeed.isValid());
        QVERIFY(achromatic);

        // Null image returns invalid color and empty token map.
        QVERIFY(!PaletteGenerator::extractSeedColor(QImage()).isValid());
        QVERIFY(PaletteGenerator::generateFromImage(QImage()).isEmpty());
    }

    // -----------------------------------------------------------------------
    // 2. All 6 prefer modes produce distinct, semantically accurate picks
    // -----------------------------------------------------------------------
    void extractSeed_honorsAllPreferModes()
    {
        // Four equal-area bands with clearly distinct perceptual properties:
        //   1. Vivid magenta (#E619C8): highest chroma
        //   2. Muted olive (#7A8264): lowest non-neutral chroma
        //   3. Dark crimson (#6E141E): lowest lightness
        //   4. Bright sky-blue (#60C8FA): highest lightness & value
        //   5. Brand-adjacent blue (#3B82F6): closest to fallback
        const QImage multi = stripedImage(100, 64,
                                          {
                                              QColor(0xE6, 0x19, 0xC8),
                                              QColor(0x7A, 0x82, 0x64),
                                              QColor(0x6E, 0x14, 0x1E),
                                              QColor(0x60, 0xC8, 0xFA),
                                              QColor(0x3B, 0x82, 0xF6),
                                          });

        const QColor sat = PaletteGenerator::extractSeedColor(multi, QStringLiteral("saturation"));
        const QColor lessSat = PaletteGenerator::extractSeedColor(multi, QStringLiteral("less-saturation"));
        const QColor dark = PaletteGenerator::extractSeedColor(multi, QStringLiteral("darkness"));
        const QColor light = PaletteGenerator::extractSeedColor(multi, QStringLiteral("lightness"));
        const QColor val = PaletteGenerator::extractSeedColor(multi, QStringLiteral("value"));
        const QColor fallback = PaletteGenerator::extractSeedColor(multi, QStringLiteral("closest-to-fallback"));

        // saturation picks higher chroma than less-saturation.
        QVERIFY2(oklabChroma(sat) > oklabChroma(lessSat) + 0.08,
                 qPrintable(QStringLiteral("sat=%1 (%2) vs less=%3 (%4)")
                                .arg(sat.name())
                                .arg(oklabChroma(sat))
                                .arg(lessSat.name())
                                .arg(oklabChroma(lessSat))));

        // darkness picks lower luminance than lightness.
        QVERIFY2(luminance(dark) < luminance(light) - 0.25,
                 qPrintable(QStringLiteral("dark=%1 (%2) vs light=%3 (%4)")
                                .arg(dark.name())
                                .arg(luminance(dark))
                                .arg(light.name())
                                .arg(luminance(light))));

        // value picks a high-value color (max RGB >= 200).
        const int maxRgb = std::max({val.red(), val.green(), val.blue()});
        QVERIFY2(maxRgb >= 200, qPrintable(val.name()));

        // closest-to-fallback picks the blue near #3B82F6.
        QVERIFY2(hueDistanceDeg(oklabHueDeg(fallback), oklabHueDeg(QColor(0x3B, 0x82, 0xF6))) < 20.0,
                 qPrintable(fallback.name()));
    }

    // -----------------------------------------------------------------------
    // 3. Complete tokens, WCAG contrast & ground ordering across hues & types
    // -----------------------------------------------------------------------
    void tokenGeneration_invariantsAcrossHuesModesAndTypes()
    {
        const QList<QColor> seeds{
            QColor(0xEF, 0x44, 0x44), // red
            QColor(0xF5, 0x9E, 0x0B), // amber
            QColor(0x84, 0xCC, 0x16), // lime
            QColor(0x10, 0xB9, 0x81), // emerald
            QColor(0x06, 0xB6, 0xD4), // cyan
            QColor(0x3B, 0x82, 0xF6), // blue
            QColor(0x8B, 0x5C, 0xF6), // violet
            QColor(0xEC, 0x48, 0x99), // rose
            QColor(0x14, 0x1A, 0x26), // dark navy
            QColor(0xF8, 0xE7, 0xC0), // bright cream
            QColor(0x80, 0x80, 0x80), // pure gray
        };

        const QStringList schemeTypes{
            QStringLiteral("tonal-spot"), QStringLiteral("content"),     QStringLiteral("vibrant"),
            QStringLiteral("expressive"), QStringLiteral("neutral"),     QStringLiteral("monochrome"),
            QStringLiteral("rainbow"),    QStringLiteral("fruit-salad"),
        };

        const QVariantMap defaults = PaletteStore::defaultPalette();
        const QStringList expectedKeys = defaults.keys();
        QCOMPARE(expectedKeys.size(), 61);

        for (const QColor& seed : seeds) {
            for (const QString& type : schemeTypes) {
                const QVariantMap dark = PaletteGenerator::generateTokensFromColor(seed, QStringLiteral("dark"), type);
                const QVariantMap light =
                    PaletteGenerator::generateTokensFromColor(seed, QStringLiteral("light"), type);

                QCOMPARE(dark.size(), 61);
                QCOMPARE(light.size(), 61);
                QVERIFY(dark.size() <= MaxPaletteTokens);
                QVERIFY(light.size() <= MaxPaletteTokens);

                // Every canonical key present and valid.
                for (const QString& key : expectedKeys) {
                    QVERIFY2(dark.value(key).value<QColor>().isValid(), qPrintable(key));
                    QVERIFY2(light.value(key).value<QColor>().isValid(), qPrintable(key));
                }

                // Fixed roles are identical between dark and light modes.
                for (const char* fixedRole :
                     {TokenNames::PrimaryFixed, TokenNames::PrimaryFixedDim, TokenNames::OnPrimaryFixed,
                      TokenNames::OnPrimaryFixedVariant, TokenNames::SecondaryFixed, TokenNames::SecondaryFixedDim,
                      TokenNames::OnSecondaryFixed, TokenNames::OnSecondaryFixedVariant, TokenNames::TertiaryFixed,
                      TokenNames::TertiaryFixedDim, TokenNames::OnTertiaryFixed, TokenNames::OnTertiaryFixedVariant}) {
                    QCOMPARE(tok(dark, fixedRole), tok(light, fixedRole));
                }

                // Verify dark ground luminance ordering.
                QVERIFY(!ShellPalette::isLightGround(tok(dark, TokenNames::Background)));
                QVERIFY(luminance(tok(dark, TokenNames::SurfaceContainerLowest))
                        < luminance(tok(dark, TokenNames::SurfaceDim)));
                QVERIFY(luminance(tok(dark, TokenNames::SurfaceDim))
                        < luminance(tok(dark, TokenNames::SurfaceContainerLow)));
                QVERIFY(luminance(tok(dark, TokenNames::SurfaceContainerLow))
                        < luminance(tok(dark, TokenNames::SurfaceContainer)));
                QVERIFY(luminance(tok(dark, TokenNames::SurfaceContainer))
                        < luminance(tok(dark, TokenNames::SurfaceContainerHigh)));
                QVERIFY(luminance(tok(dark, TokenNames::SurfaceContainerHigh))
                        < luminance(tok(dark, TokenNames::SurfaceContainerHighest)));
                QVERIFY(luminance(tok(dark, TokenNames::SurfaceContainerHighest))
                        < luminance(tok(dark, TokenNames::SurfaceBright)));
                QVERIFY(luminance(tok(dark, TokenNames::SurfaceBright))
                        < luminance(tok(dark, TokenNames::SurfaceVariant)));

                // Verify light ground luminance ordering (Format 2 Phosphor order + M3 ladder).
                QVERIFY(ShellPalette::isLightGround(tok(light, TokenNames::Background)));
                QVERIFY(luminance(tok(light, TokenNames::SurfaceVariant))
                        < luminance(tok(light, TokenNames::SurfaceDim)));
                QVERIFY(luminance(tok(light, TokenNames::SurfaceDim))
                        < luminance(tok(light, TokenNames::SurfaceContainerHighest)));
                QVERIFY(luminance(tok(light, TokenNames::SurfaceContainerHighest))
                        < luminance(tok(light, TokenNames::SurfaceContainerHigh)));
                QVERIFY(luminance(tok(light, TokenNames::SurfaceContainerHigh))
                        < luminance(tok(light, TokenNames::SurfaceContainer)));
                QVERIFY(luminance(tok(light, TokenNames::SurfaceContainer))
                        < luminance(tok(light, TokenNames::SurfaceContainerLow)));
                QVERIFY(luminance(tok(light, TokenNames::SurfaceContainerLow))
                        < luminance(tok(light, TokenNames::Surface)));
                QVERIFY(luminance(tok(light, TokenNames::Surface))
                        < luminance(tok(light, TokenNames::SurfaceContainerLowest)));

                // Verify ShellPalette::fromRoles ordering in both modes.
                const ShellPalette darkShell = ShellPalette::fromRoles(dark, QStringLiteral("wallpaper"), {});
                QVERIFY(luminance(darkShell.recess) < luminance(darkShell.surface));
                QVERIFY(luminance(darkShell.surface) < luminance(darkShell.card));

                const ShellPalette lightShell = ShellPalette::fromRoles(light, QStringLiteral("wallpaper"), {});
                QVERIFY(luminance(lightShell.recess) < luminance(lightShell.surface));
                QVERIFY(luminance(lightShell.surface) < luminance(lightShell.card));

                // Verify WCAG contrast invariants in BOTH modes.
                for (const QVariantMap& tokens : {dark, light}) {
                    const std::array<QColor, 6> grounds{
                        tok(tokens, TokenNames::Background),
                        tok(tokens, TokenNames::SurfaceDim),
                        tok(tokens, TokenNames::Surface),
                        tok(tokens, TokenNames::SurfaceContainer),
                        tok(tokens, TokenNames::SurfaceContainerHigh),
                        tok(tokens, TokenNames::SurfaceContainerHighest),
                    };

                    for (const QColor& ground : grounds) {
                        // Primary text >= 7.0:1, muted text >= 4.5:1.
                        QVERIFY2(ShellPalette::contrast(tok(tokens, TokenNames::OnSurface), ground) >= 7.0,
                                 qPrintable(QStringLiteral("on_surface failed for %1 (%2)").arg(seed.name(), type)));
                        QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::OnBackground), ground) >= 7.0);
                        QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::OnSurfaceVariant), ground) >= 4.5);

                        // Accents & status roles >= 4.5:1 on every ground.
                        for (const char* role : {TokenNames::Primary, TokenNames::Secondary, TokenNames::Tertiary,
                                                 TokenNames::Error, TokenNames::ErrorBright, TokenNames::Success,
                                                 TokenNames::SuccessBright, TokenNames::Warning,
                                                 TokenNames::WarningBright, TokenNames::Info, TokenNames::InfoBright}) {
                            const double ratio = ShellPalette::contrast(tok(tokens, role), ground);
                            QVERIFY2(ratio >= 4.5,
                                     qPrintable(QStringLiteral("%1 on %2 = %3 (%4 %5)")
                                                    .arg(QLatin1String(role), ground.name())
                                                    .arg(ratio)
                                                    .arg(seed.name(), type)));
                        }

                        // Outline >= 3.0:1 UI contrast.
                        QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::Outline), ground) >= 3.0);
                    }

                    // On-accent & on-container text contrast >= 4.5:1.
                    QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::OnPrimary), tok(tokens, TokenNames::Primary))
                            >= 4.5);
                    QVERIFY(
                        ShellPalette::contrast(tok(tokens, TokenNames::OnSecondary), tok(tokens, TokenNames::Secondary))
                        >= 4.5);
                    QVERIFY(
                        ShellPalette::contrast(tok(tokens, TokenNames::OnTertiary), tok(tokens, TokenNames::Tertiary))
                        >= 4.5);
                    QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::OnPrimaryContainer),
                                                   tok(tokens, TokenNames::PrimaryContainer))
                            >= 4.5);
                    QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::OnSecondaryContainer),
                                                   tok(tokens, TokenNames::SecondaryContainer))
                            >= 4.5);
                    QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::OnTertiaryContainer),
                                                   tok(tokens, TokenNames::TertiaryContainer))
                            >= 4.5);
                    QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::OnError), tok(tokens, TokenNames::Error))
                            >= 4.5);
                    QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::OnErrorContainer),
                                                   tok(tokens, TokenNames::ErrorContainer))
                            >= 4.5);
                    QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::InverseOnSurface),
                                                   tok(tokens, TokenNames::InverseSurface))
                            >= 7.0);
                    QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::InversePrimary),
                                                   tok(tokens, TokenNames::InverseSurface))
                            >= 4.5);
                }

                // Dark grounds carry subtle wallpaper tint for chromatic tonal-spot/vibrant.
                if (oklabChroma(seed) > 0.05
                    && (type == QLatin1String("tonal-spot") || type == QLatin1String("vibrant"))) {
                    QVERIFY2(oklabChroma(tok(dark, TokenNames::SurfaceContainerHigh)) > 0.005,
                             qPrintable(QStringLiteral("dark ground lost tint for %1 (%2)").arg(seed.name(), type)));
                }
                // A gray scheme has a gray key color and a gray last stop, also for a colored seed.
                if (type == QLatin1String("monochrome") || type == QLatin1String("neutral")) {
                    for (const QVariantMap& tokens : {dark, light}) {
                        QVERIFY(oklabChroma(tok(tokens, TokenNames::SourceColor)) < 0.002);
                        QVERIFY(oklabChroma(tok(tokens, TokenNames::BrandStop3)) < 0.002);
                        for (const auto ground : {TokenNames::SurfaceContainerLow, TokenNames::SurfaceContainer,
                                                  TokenNames::SurfaceContainerHigh})
                            QVERIFY(ShellPalette::contrast(tok(tokens, TokenNames::BrandStop3), tok(tokens, ground))
                                    >= 4.5);
                        // The accents of a neutral scheme keep a trace of the hue.
                        if (type == QLatin1String("neutral") && oklabChroma(seed) > 0.05)
                            QVERIFY(oklabChroma(tok(tokens, TokenNames::Primary)) > 0.01);
                    }
                }
                // Monochrome grounds & accents are strictly achromatic.
                if (type == QLatin1String("monochrome")) {
                    QVERIFY(oklabChroma(tok(dark, TokenNames::SurfaceContainerHigh)) < 0.002);
                    QVERIFY(oklabChroma(tok(dark, TokenNames::Primary)) < 0.002);
                    QVERIFY(oklabChroma(tok(dark, TokenNames::SourceColor)) < 0.002);
                }
            }
        }
    }

    // -----------------------------------------------------------------------
    // 4. Async run(QString), run(QUrl), cancel(), rapid re-run, error paths
    // -----------------------------------------------------------------------
    void asyncRun_emitsSchemeAndPaletteReady()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString imgPath = dir.filePath(QStringLiteral("wall.png"));
        QVERIFY(solidImage(256, 256, QColor(0x22, 0x8B, 0xE6)).save(imgPath));

        PaletteGenerator gen;
        gen.setMode(QStringLiteral("light"));
        QSignalSpy runSpy(&gen, &PaletteGenerator::runningChanged);
        QSignalSpy schemeSpy(&gen, &PaletteGenerator::schemeReady);
        QSignalSpy paletteSpy(&gen, &PaletteGenerator::paletteReady);
        QSignalSpy failSpy(&gen, &PaletteGenerator::failed);

        gen.run(QUrl::fromLocalFile(imgPath));
        QVERIFY(gen.isRunning());
        QTRY_COMPARE(paletteSpy.count(), 1);
        QCOMPARE(schemeSpy.count(), 1);
        QCOMPARE(failSpy.count(), 0);
        QVERIFY(!gen.isRunning());
        QCOMPARE(runSpy.count(), 2);

        const QVariantMap modes = schemeSpy.first().at(0).toMap();
        QCOMPARE(schemeSpy.first().at(1).toString(), imgPath);
        QCOMPARE(paletteSpy.first().at(1).toString(), imgPath);
        QCOMPARE(modes.value(QStringLiteral("dark")).toMap().size(), 61);
        QCOMPARE(modes.value(QStringLiteral("light")).toMap().size(), 61);
        QCOMPARE(paletteSpy.first().at(0).toMap(), modes.value(QStringLiteral("light")).toMap());

        // Applies cleanly into PaletteStore.
        PaletteStore store;
        store.applyTokens(paletteSpy.first().at(0).toMap());
        QCOMPARE(store.palette().size(), 61);
        QVERIFY(ShellPalette::isLightGround(store.token(QString::fromLatin1(TokenNames::Background))));
    }

    void asyncRun_decodesSvgWallpapers()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString svgPath = dir.filePath(QStringLiteral("horizon.svg"));
        QVERIFY(writeTextFile(svgPath,
                              "<svg xmlns='http://www.w3.org/2000/svg' width='1600' height='900'>"
                              "<rect width='1600' height='900' fill='#2d6a4f'/></svg>"));

        PaletteGenerator gen;
        QSignalSpy paletteSpy(&gen, &PaletteGenerator::paletteReady);
        QSignalSpy failSpy(&gen, &PaletteGenerator::failed);
        gen.run(svgPath);
        QTRY_COMPARE(paletteSpy.count(), 1);
        QCOMPARE(failSpy.count(), 0);
        QCOMPARE(paletteSpy.first().at(0).toMap().size(), 61);
    }

    void asyncRun_rejectsInvalidInputsAndCorruptFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString corrupt = dir.filePath(QStringLiteral("broken.png"));
        QVERIFY(writeTextFile(corrupt, "not a valid png payload"));

        PaletteGenerator gen;
        QSignalSpy failSpy(&gen, &PaletteGenerator::failed);
        QSignalSpy runSpy(&gen, &PaletteGenerator::runningChanged);

        // Non-local URL.
        gen.run(QUrl(QStringLiteral("https://example.invalid/wall.png")));
        QCOMPARE(failSpy.count(), 1);
        QCOMPARE(runSpy.count(), 0);

        // Missing file.
        gen.run(dir.filePath(QStringLiteral("does-not-exist.png")));
        QCOMPARE(failSpy.count(), 2);
        QCOMPARE(runSpy.count(), 0);

        // Invalid type.
        const QString validImg = dir.filePath(QStringLiteral("ok.png"));
        QVERIFY(solidImage(32, 32, QColor(0x3B, 0x82, 0xF6)).save(validImg));
        gen.setType(QStringLiteral("not-a-scheme"));
        gen.run(validImg);
        QCOMPARE(failSpy.count(), 3);
        QCOMPARE(runSpy.count(), 0);
        gen.setType(QString());

        // Invalid mode.
        gen.setMode(QStringLiteral("sepia"));
        gen.run(validImg);
        QCOMPARE(failSpy.count(), 4);
        QCOMPARE(runSpy.count(), 0);
        gen.setMode(QStringLiteral("dark"));

        // Corrupt image file fails asynchronously and resets running cleanly.
        gen.run(corrupt);
        QTRY_COMPARE(failSpy.count(), 5);
        QVERIFY(!gen.isRunning());
    }

    void asyncRun_cancelAndRapidRerunOnlyLandsLatest()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString redPath = dir.filePath(QStringLiteral("red.png"));
        const QString greenPath = dir.filePath(QStringLiteral("green.png"));
        const QString bluePath = dir.filePath(QStringLiteral("blue.png"));
        QVERIFY(solidImage(128, 128, QColor(0xDC, 0x26, 0x26)).save(redPath));
        QVERIFY(solidImage(128, 128, QColor(0x16, 0xA3, 0x4A)).save(greenPath));
        QVERIFY(solidImage(128, 128, QColor(0x25, 0x63, 0xEB)).save(bluePath));

        PaletteGenerator gen;
        QSignalSpy paletteSpy(&gen, &PaletteGenerator::paletteReady);

        // Cancel stops delivery cleanly.
        gen.run(redPath);
        gen.cancel();
        QVERIFY(!gen.isRunning());
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QCOMPARE(paletteSpy.count(), 0);

        // Rapid re-run: only the final request (blue) may land.
        gen.run(redPath);
        gen.run(greenPath);
        gen.run(bluePath);
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QCOMPARE(paletteSpy.count(), 1);
        QCOMPARE(paletteSpy.first().at(1).toString(), bluePath);
        QVERIFY(!gen.isRunning());
    }

    void extractSeed_handlesExtremeAspectRatios()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QImage wide = solidImage(512, 1, QColor(0x14, 0xB8, 0xA6));
        const QImage tall = solidImage(1, 512, QColor(0xE1, 0x1D, 0x48));

        for (const QImage& strip : {wide, tall}) {
            bool achromatic = true;
            const QColor seed = PaletteGenerator::extractSeedColor(strip, QStringLiteral("saturation"), &achromatic);
            QVERIFY(seed.isValid());
            QVERIFY(!achromatic);

            const QVariantMap modes = PaletteGenerator::generateModesFromImage(strip);
            QCOMPARE(modes.value(QStringLiteral("dark")).toMap().size(), 61);
            QCOMPARE(modes.value(QStringLiteral("light")).toMap().size(), 61);
        }

        // Verify disk decode via QImageReader::setScaledSize also clamps to >= 1 px.
        const QString widePath = dir.filePath(QStringLiteral("wide.png"));
        const QString tallPath = dir.filePath(QStringLiteral("tall.png"));
        QVERIFY(wide.save(widePath));
        QVERIFY(tall.save(tallPath));

        PaletteGenerator gen;
        QSignalSpy paletteSpy(&gen, &PaletteGenerator::paletteReady);
        QSignalSpy failSpy(&gen, &PaletteGenerator::failed);

        gen.run(widePath);
        QTRY_COMPARE(paletteSpy.count(), 1);
        gen.run(tallPath);
        QTRY_COMPARE(paletteSpy.count(), 2);
        QCOMPARE(failSpy.count(), 0);
    }

    void asyncRun_reentrantCancelOrRerunInSchemeReadyBlocksStalePaletteReady()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString firstPath = dir.filePath(QStringLiteral("first.png"));
        const QString secondPath = dir.filePath(QStringLiteral("second.png"));
        QVERIFY(solidImage(64, 64, QColor(0xDC, 0x26, 0x26)).save(firstPath));
        QVERIFY(solidImage(64, 64, QColor(0x25, 0x63, 0xEB)).save(secondPath));

        // Re-entrant cancel() inside schemeReady blocks paletteReady for that run.
        {
            PaletteGenerator gen;
            QSignalSpy schemeSpy(&gen, &PaletteGenerator::schemeReady);
            QSignalSpy paletteSpy(&gen, &PaletteGenerator::paletteReady);
            connect(&gen, &PaletteGenerator::schemeReady, this, [&gen]() {
                gen.cancel();
            });
            gen.run(firstPath);
            QTRY_COMPARE(schemeSpy.count(), 1);
            QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
            QCoreApplication::processEvents();
            QCOMPARE(paletteSpy.count(), 0);
        }

        // Re-entrant run(secondPath) inside schemeReady suppresses firstPath's paletteReady.
        {
            PaletteGenerator gen;
            QSignalSpy paletteSpy(&gen, &PaletteGenerator::paletteReady);
            bool retriggered = false;
            connect(&gen, &PaletteGenerator::schemeReady, this, [&](const QVariantMap&, const QString& wp) {
                if (!retriggered && wp == firstPath) {
                    retriggered = true;
                    gen.run(secondPath);
                }
            });
            gen.run(firstPath);
            QTRY_COMPARE(paletteSpy.count(), 1);
            QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
            QCoreApplication::processEvents();
            QCOMPARE(paletteSpy.count(), 1);
            QCOMPARE(paletteSpy.first().at(1).toString(), secondPath);
            QVERIFY(retriggered);
        }
    }

    void asyncRun_syncValidationFailureCancelsInflightRun()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString validPath = dir.filePath(QStringLiteral("valid.png"));
        QVERIFY(solidImage(256, 256, QColor(0x10, 0xB9, 0x81)).save(validPath));

        PaletteGenerator gen;
        QSignalSpy paletteSpy(&gen, &PaletteGenerator::paletteReady);
        QSignalSpy failSpy(&gen, &PaletteGenerator::failed);

        // Missing file cancels the in-flight run cleanly.
        gen.run(validPath);
        QVERIFY(gen.isRunning());
        gen.run(dir.filePath(QStringLiteral("missing.png")));
        QVERIFY(!gen.isRunning());
        QCOMPARE(failSpy.count(), 1);
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QCOMPARE(paletteSpy.count(), 0);

        // Non-local URL also cancels an in-flight run cleanly.
        gen.run(validPath);
        QVERIFY(gen.isRunning());
        gen.run(QUrl(QStringLiteral("https://example.invalid/wall.png")));
        QVERIFY(!gen.isRunning());
        QCOMPARE(failSpy.count(), 2);
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QCOMPARE(paletteSpy.count(), 0);
    }

    void destroyingGeneratorInFlightIsSafe()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString imgPath = dir.filePath(QStringLiteral("large.png"));
        QVERIFY(solidImage(512, 512, QColor(0x93, 0x33, 0xEA)).save(imgPath));

        bool signalFired = false;
        {
            PaletteGenerator gen;
            connect(&gen, &PaletteGenerator::paletteReady, this, [&] {
                signalFired = true;
            });
            connect(&gen, &PaletteGenerator::failed, this, [&] {
                signalFired = true;
            });
            gen.run(imgPath);
        }
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QVERIFY(!signalFired);
    }

    void setters_onlyEmitOnChange()
    {
        PaletteGenerator gen;
        QSignalSpy modeSpy(&gen, &PaletteGenerator::modeChanged);
        QSignalSpy preferSpy(&gen, &PaletteGenerator::preferChanged);
        QSignalSpy typeSpy(&gen, &PaletteGenerator::typeChanged);

        gen.setMode(QStringLiteral("dark"));
        gen.setPrefer(QStringLiteral("saturation"));
        gen.setType(QString());
        QCOMPARE(modeSpy.count(), 0);
        QCOMPARE(preferSpy.count(), 0);
        QCOMPARE(typeSpy.count(), 0);

        gen.setMode(QStringLiteral("light"));
        gen.setPrefer(QStringLiteral("darkness"));
        gen.setType(QStringLiteral("vibrant"));
        QCOMPARE(modeSpy.count(), 1);
        QCOMPARE(preferSpy.count(), 1);
        QCOMPARE(typeSpy.count(), 1);
    }

    // -----------------------------------------------------------------------
    // 5. DoD performance & bounded scratchpad verification
    // -----------------------------------------------------------------------
    void dodQuantizer_isFastOn128x128VariedImage()
    {
        // Build a varied 128x128 gradient + color-block image exercising the
        // full Wu 3D cube and multi-cluster variance splitting.
        QImage varied(128, 128, QImage::Format_RGBA8888);
        for (int y = 0; y < 128; ++y) {
            uint8_t* row = varied.scanLine(y);
            for (int x = 0; x < 128; ++x) {
                row[x * 4 + 0] = static_cast<uint8_t>((x * 2) & 0xFF);
                row[x * 4 + 1] = static_cast<uint8_t>((y * 2) & 0xFF);
                row[x * 4 + 2] = static_cast<uint8_t>(((x + y) * 3) & 0xFF);
                row[x * 4 + 3] = 255u;
            }
        }

        // Warm once, then time 10 full extractions.
        const QVariantMap warm = PaletteGenerator::generateFromImage(varied, QStringLiteral("dark"));
        QCOMPARE(warm.size(), 61);

        constexpr int kIterations = 10;
        const auto t0 = std::chrono::steady_clock::now();
        QColor firstSeed;
        for (int i = 0; i < kIterations; ++i) {
            const QColor seed = PaletteGenerator::extractSeedColor(varied);
            QVERIFY(seed.isValid());
            if (i == 0) {
                firstSeed = seed;
            } else {
                QCOMPARE(seed, firstSeed);
            }
        }
        const auto elapsedMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        qInfo("[bench] PaletteGenerator::extractSeedColor 128x128 (%d runs): %lld ms", kIterations,
              static_cast<long long>(elapsedMs));
    }

    // -----------------------------------------------------------------------
    // 6. TemplateFanout rendering, atomic writes, and safety checks
    // -----------------------------------------------------------------------
    void templateFanout_missingManifestIsNoOp()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QVariantMap tokens = PaletteStore::defaultPalette();

        const FanoutResult missing = TemplateFanout::run(tokens, dir.filePath(QStringLiteral("absent.json")));
        QVERIFY(missing.ok());
        QCOMPARE(missing.rendered, 0);
        QCOMPARE(missing.skipped, 0);
        QCOMPARE(missing.failed, 0);

        const FanoutResult emptyPath = TemplateFanout::run(tokens, QString());
        QVERIFY(emptyPath.ok());
        QCOMPARE(emptyPath.rendered, 0);
    }

    void templateFanout_rendersMultipleTemplatesAtomicallyAndRespectsEnabled()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString manifestDir = dir.filePath(QStringLiteral("config"));
        const QString gtkTpl = manifestDir + QStringLiteral("/gtk.css.template");
        const QString termTpl = manifestDir + QStringLiteral("/term.conf.template");
        const QString disabledTpl = manifestDir + QStringLiteral("/disabled.template");

        QVERIFY(writeTextFile(gtkTpl, "@define-color accent {{primary}};\n@define-color bg {{background}};\n"));
        QVERIFY(writeTextFile(termTpl, "foreground {{on_surface}}\nrgb {{primary.rgb}}\n"));
        QVERIFY(writeTextFile(disabledTpl, "should not render {{primary}}\n"));

        const QString gtkOut = dir.filePath(QStringLiteral("out/gtk-4.0/phosphor.css"));
        const QString termOut = dir.filePath(QStringLiteral("out/term/colors.conf"));
        const QString disabledOut = dir.filePath(QStringLiteral("out/disabled.conf"));

        const QJsonObject manifest{
            {QStringLiteral("templates"),
             QJsonArray{
                 // Relative input path resolved against manifest directory.
                 QJsonObject{{QStringLiteral("input"), QStringLiteral("gtk.css.template")},
                             {QStringLiteral("output"), gtkOut},
                             {QStringLiteral("enabled"), true}},
                 // Absolute input path, default enabled = true.
                 QJsonObject{{QStringLiteral("input"), termTpl}, {QStringLiteral("output"), termOut}},
                 // Explicitly disabled entry is skipped.
                 QJsonObject{{QStringLiteral("input"), disabledTpl},
                             {QStringLiteral("output"), disabledOut},
                             {QStringLiteral("enabled"), false}},
             }},
        };

        const QString manifestPath = manifestDir + QStringLiteral("/templates.json");
        QVERIFY(writeTextFile(manifestPath, QJsonDocument(manifest).toJson()));

        const QVariantMap tokens =
            PaletteGenerator::generateTokensFromColor(QColor(0x3B, 0x82, 0xF6), QStringLiteral("dark"));
        const FanoutResult res = TemplateFanout::run(tokens, manifestPath);
        QVERIFY2(res.ok(), qPrintable(res.errors.join(QStringLiteral("; "))));
        QCOMPARE(res.rendered, 2);
        QCOMPARE(res.skipped, 1);
        QCOMPARE(res.failed, 0);

        QFile fGtk(gtkOut);
        QVERIFY(fGtk.open(QIODevice::ReadOnly));
        const QString gtkText = QString::fromUtf8(fGtk.readAll());
        QVERIFY(gtkText.contains(tok(tokens, TokenNames::Primary).name(QColor::HexRgb).toUpper()));
        QVERIFY(gtkText.contains(tok(tokens, TokenNames::Background).name(QColor::HexRgb).toUpper()));

        QFile fTerm(termOut);
        QVERIFY(fTerm.open(QIODevice::ReadOnly));
        const QString termText = QString::fromUtf8(fTerm.readAll());
        QVERIFY(termText.contains(tok(tokens, TokenNames::OnSurface).name(QColor::HexRgb).toUpper()));
        QVERIFY(!termText.contains(QStringLiteral("{{")));

        QVERIFY(!QFileInfo::exists(disabledOut));
    }

    void templateFanout_rejectsMalformedOversizedTraversalAndSymlinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QVariantMap tokens = PaletteStore::defaultPalette();

        // 1. Malformed JSON manifest.
        const QString badJson = dir.filePath(QStringLiteral("bad.json"));
        QVERIFY(writeTextFile(badJson, "{ not valid json"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("no valid JSON")));
        const FanoutResult badRes = TemplateFanout::run(tokens, badJson);
        QVERIFY(!badRes.ok());
        QCOMPARE(badRes.failed, 1);
        QCOMPARE(badRes.errors.size(), 1);

        // 2. Oversized manifest (> 64 KiB).
        const QString bigJson = dir.filePath(QStringLiteral("big.json"));
        QByteArray oversized(TemplateFanout::MaxManifestBytes + 64, ' ');
        oversized.prepend("{\"templates\":[]}");
        QVERIFY(writeTextFile(bigJson, oversized));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("more than 64 KiB")));
        const FanoutResult bigRes = TemplateFanout::run(tokens, bigJson);
        QVERIFY(!bigRes.ok());
        QCOMPARE(bigRes.failed, 1);

        // 3. Symlink manifest.
        const QString realManifest = dir.filePath(QStringLiteral("real.json"));
        QVERIFY(writeTextFile(realManifest, R"({"templates":[]})"));
        const QString linkManifest = dir.filePath(QStringLiteral("link.json"));
        QVERIFY(::symlink(QFile::encodeName(realManifest).constData(), QFile::encodeName(linkManifest).constData())
                == 0);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("must not be a symbolic link")));
        const FanoutResult linkRes = TemplateFanout::run(tokens, linkManifest);
        QVERIFY(!linkRes.ok());
        QCOMPARE(linkRes.failed, 1);

        // The reasons are for the user, and only the log names the manifest.
        QCOMPARE(bigRes.errors, QStringList{QStringLiteral("the file has more than 64 KiB")});
        QCOMPARE(linkRes.errors, QStringList{QStringLiteral("the file must not be a symbolic link")});
        QVERIFY(!badRes.errors.at(0).contains(badJson));

        // 4. Relative output, `..` traversal, symlink output file, and symlink output directory.
        const QString tpl = dir.filePath(QStringLiteral("safe.template"));
        QVERIFY(writeTextFile(tpl, "{{primary}}\n"));

        const QString victim = dir.filePath(QStringLiteral("victim.txt"));
        QVERIFY(writeTextFile(victim, "ORIGINAL"));
        const QString symOut = dir.filePath(QStringLiteral("sym_out.txt"));
        QVERIFY(::symlink(QFile::encodeName(victim).constData(), QFile::encodeName(symOut).constData()) == 0);

        const QString realDir = dir.filePath(QStringLiteral("real_dir"));
        QVERIFY(QDir().mkpath(realDir));
        const QString symDir = dir.filePath(QStringLiteral("sym_dir"));
        QVERIFY(::symlink(QFile::encodeName(realDir).constData(), QFile::encodeName(symDir).constData()) == 0);

        const QJsonObject hostile{
            {QStringLiteral("templates"),
             QJsonArray{
                 QJsonObject{{QStringLiteral("input"), tpl},
                             {QStringLiteral("output"), QStringLiteral("relative.css")}},
                 QJsonObject{{QStringLiteral("input"), QStringLiteral("../escape.template")},
                             {QStringLiteral("output"), dir.filePath(QStringLiteral("ok1.css"))}},
                 QJsonObject{{QStringLiteral("input"), tpl},
                             {QStringLiteral("output"), dir.filePath(QStringLiteral("sub/../escape.css"))}},
                 QJsonObject{{QStringLiteral("input"), tpl}, {QStringLiteral("output"), symOut}},
                 QJsonObject{{QStringLiteral("input"), tpl},
                             {QStringLiteral("output"), QString(symDir + QStringLiteral("/nested.css"))}},
             }},
        };
        const QString hostileManifest = dir.filePath(QStringLiteral("hostile.json"));
        QVERIFY(writeTextFile(hostileManifest, QJsonDocument(hostile).toJson()));

        for (int i = 0; i < 5; ++i) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("in template %1").arg(i + 1)));
        }
        const FanoutResult res = TemplateFanout::run(tokens, hostileManifest);
        QVERIFY(!res.ok());
        QCOMPARE(res.rendered, 0);
        QCOMPARE(res.failed, 5);
        QCOMPARE(res.errors.size(), 5);
        QCOMPARE(res.errors.at(0),
                 QStringLiteral("in template 1, output must be an absolute path, or start with \"~/\""));
        QCOMPARE(res.errors.at(1),
                 QStringLiteral("in template 2, input must be a path without \"..\" and without a backslash"));

        // Victim file and symlinked directory were never written.
        QFile fVictim(victim);
        QVERIFY(fVictim.open(QIODevice::ReadOnly));
        QCOMPARE(fVictim.readAll(), QByteArray("ORIGINAL"));
        QVERIFY(!QFileInfo::exists(realDir + QStringLiteral("/nested.css")));
    }

    void templateFanout_tellsTheReasonOfEachMistake_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<QString>("reason");
        QTest::newRow("no list") << QByteArray(R"({"templates": {}})") << QStringLiteral("templates must be a list");
        QTest::newRow("no object") << QByteArray(R"({"templates": [1]})")
                                   << QStringLiteral("template 1 must be an object");
        QTest::newRow("enabled") << QByteArray(R"({"templates": [{"enabled": 1}]})")
                                 << QStringLiteral("in template 1, enabled must be true or false");
        QTest::newRow("input") << QByteArray(R"({"templates": [{"output": "/a"}]})")
                               << QStringLiteral("in template 1, input must be text");
        QTest::newRow("output") << QByteArray(R"({"templates": [{"input": "a"}]})")
                                << QStringLiteral("in template 1, output must be text");
        QTest::newRow("root") << QByteArray("[]") << QStringLiteral("the file must hold an object");
    }

    void templateFanout_tellsTheReasonOfEachMistake()
    {
        QFETCH(const QByteArray, text);
        QFETCH(const QString, reason);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("templates.json"));
        QVERIFY(writeTextFile(path, text));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QRegularExpression::escape(reason)));
        QCOMPARE(TemplateFanout::run(PaletteStore::defaultPalette(), path).errors, QStringList{reason});
    }

    void templateFanout_rendersAManifestThatTheHostRead()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(writeTextFile(dir.filePath(QStringLiteral("a.template")), "{{primary}}"));
        const QString output = dir.filePath(QStringLiteral("a.out"));
        const QJsonObject good{{QStringLiteral("input"), QStringLiteral("a.template")},
                               {QStringLiteral("output"), output}};
        const QJsonObject manifest{{QStringLiteral("templates"), QJsonArray{good}}};
        const FanoutResult res = TemplateFanout::run(PaletteStore::defaultPalette(), manifest, QDir(dir.path()));
        QVERIFY2(res.ok(), qPrintable(res.errors.join(QStringLiteral("; "))));
        QCOMPARE(res.rendered, 1);
        QVERIFY(QFileInfo::exists(output));

        QCOMPARE(TemplateFanout::manifestMistake(manifest), QString());
        QCOMPARE(TemplateFanout::manifestMistake({}), QStringLiteral("templates must be a list"));
        QJsonArray many;
        for (int i = 0; i <= TemplateFanout::MaxEntries; ++i) {
            many.append(good);
        }
        QCOMPARE(TemplateFanout::manifestMistake({{QStringLiteral("templates"), many}}),
                 QStringLiteral("templates must have at most 64 entries"));
    }

    void templateFanout_rejectsSymlinkGrandparentUnderXdgConfigHome()
    {
        QTemporaryDir fakeHome;
        QTemporaryDir fakeTemp;
        QTemporaryDir fakeXdg;
        QTemporaryDir outsideTarget;
        QVERIFY(fakeHome.isValid());
        QVERIFY(fakeTemp.isValid());
        QVERIFY(fakeXdg.isValid());
        QVERIFY(outsideTarget.isValid());

        const auto saveEnv = [](const char* name) {
            return std::pair<bool, QByteArray>{qEnvironmentVariableIsSet(name), qgetenv(name)};
        };
        const auto restoreEnv = [](const char* name, const std::pair<bool, QByteArray>& prev) {
            if (prev.first) {
                qputenv(name, prev.second);
            } else {
                qunsetenv(name);
            }
        };

        const auto oldHome = saveEnv("HOME");
        const auto oldTemp = saveEnv("TMPDIR");
        const auto oldXdg = saveEnv("XDG_CONFIG_HOME");
        const auto restoreAll = qScopeGuard([&] {
            restoreEnv("HOME", oldHome);
            restoreEnv("TMPDIR", oldTemp);
            restoreEnv("XDG_CONFIG_HOME", oldXdg);
        });

        qputenv("HOME", QFile::encodeName(fakeHome.path()));
        qputenv("TMPDIR", QFile::encodeName(fakeTemp.path()));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(fakeXdg.path()));

        const QString configRoot =
            QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation));
        const QString homeRoot = QDir::cleanPath(QDir::homePath());
        const QString tempRoot = QDir::cleanPath(QDir::tempPath());
        QCOMPARE(configRoot, QDir::cleanPath(fakeXdg.path()));
        QVERIFY(!configRoot.startsWith(homeRoot + u'/'));
        QVERIFY(!configRoot.startsWith(tempRoot + u'/'));

        const QString realSub = outsideTarget.filePath(QStringLiteral("sub"));
        QVERIFY(QDir().mkpath(realSub));

        const QString linkGrandparent = fakeXdg.filePath(QStringLiteral("link_gp"));
        QVERIFY(::symlink(QFile::encodeName(outsideTarget.path()).constData(),
                          QFile::encodeName(linkGrandparent).constData())
                == 0);

        const QString tpl = fakeXdg.filePath(QStringLiteral("app.template"));
        QVERIFY(writeTextFile(tpl, "{{primary}}\n"));
        const QString escapedOut = linkGrandparent + QStringLiteral("/sub/escaped.css");
        const QString manifestPath = fakeXdg.filePath(QStringLiteral("templates.json"));
        const QJsonObject manifest{
            {QStringLiteral("templates"),
             QJsonArray{QJsonObject{{QStringLiteral("input"), tpl}, {QStringLiteral("output"), escapedOut}}}}};
        QVERIFY(writeTextFile(manifestPath, QJsonDocument(manifest).toJson()));

        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("the folder .* must not be a symbolic link")));
        const FanoutResult res = TemplateFanout::run(PaletteStore::defaultPalette(), manifestPath);
        QVERIFY(!res.ok());
        QCOMPARE(res.rendered, 0);
        QCOMPARE(res.failed, 1);
        QVERIFY(!QFileInfo::exists(realSub + QStringLiteral("/escaped.css")));
    }
};

QTEST_GUILESS_MAIN(TestPaletteGenerator)
#include "test_palettegenerator.moc"
