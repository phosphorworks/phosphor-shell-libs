// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// WallpaperScheme: the auto choice of the scheme type, the surface tint at a
// fixed tone, and the correction of glass for the wallpaper behind it. The
// palettes are real matugen 4.2 output (tests/fixtures/matugen-roles.json: the
// grounds, text and accents of 27 palettes in both modes).

#include <PhosphorTheme/WallpaperScheme.h>

#include <QColor>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QtTest>

#include <cmath>

using namespace PhosphorTheme;

namespace {

double luminance(const QColor& c)
{
    const auto f = [](double v) {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
}

double contrast(const QColor& a, const QColor& b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// CIELAB chroma (D65).
double chroma(const QColor& c)
{
    const auto f = [](double v) {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    const double r = f(c.redF());
    const double g = f(c.greenF());
    const double b = f(c.blueF());
    const auto lab = [](double t) {
        return t > 216.0 / 24389.0 ? std::cbrt(t) : (24389.0 / 27.0 * t + 16.0) / 116.0;
    };
    const double fx = lab((0.4124564 * r + 0.3575761 * g + 0.1804375 * b) / 0.95047);
    const double fy = lab(0.2126729 * r + 0.7151522 * g + 0.0721750 * b);
    const double fz = lab((0.0193339 * r + 0.1191920 * g + 0.9503041 * b) / 1.08883);
    return std::hypot(500.0 * (fx - fy), 200.0 * (fy - fz));
}

QJsonObject palettes()
{
    QFile file(QStringLiteral(PHOSPHORTHEME_FIXTURES "/matugen-roles.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

QColor role(const QVariantMap& roles, const QString& name)
{
    const QVariant value = roles.value(name);
    return value.typeId() == QMetaType::QColor ? value.value<QColor>() : QColor(value.toString());
}

// The grounds of Phosphor.Design's Theme for a palette, from the back
// forward: desktop, sidebar, surface, card and field.
QStringList groundOrder(bool dark)
{
    return dark ? QStringList{QStringLiteral("background"), QStringLiteral("surface_container_low"),
                              QStringLiteral("surface_container"), QStringLiteral("surface_container_high"),
                              QStringLiteral("surface_container_highest")}
                : QStringList{QStringLiteral("surface_dim"), QStringLiteral("surface_container_low"),
                              QStringLiteral("surface"), QStringLiteral("surface_container_lowest")};
}

QImage filled(std::initializer_list<QColor> colors)
{
    QImage image(64, 64, QImage::Format_ARGB32);
    QPainter painter(&image);
    const int band = 64 / int(colors.size());
    int x = 0;
    for (const QColor& c : colors) {
        painter.fillRect(x, 0, band, 64, c);
        x += band;
    }
    painter.fillRect(x, 0, 64 - x, 64, *std::prev(colors.end()));
    return image;
}

} // namespace

class TestWallpaperScheme : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void measureGivesColorfulnessAndLuminance()
    {
        const auto gray = WallpaperScheme::measure(filled({QColor(0x30, 0x30, 0x30), QColor(0xd0, 0xd0, 0xd0)}));
        QCOMPARE(gray.colorfulness, 0.0);
        QVERIFY(gray.luminance > 0.3 && gray.luminance < 0.35);
        const auto white = WallpaperScheme::measure(filled({QColor(Qt::white)}));
        QCOMPARE(white.luminance, 1.0);
        const auto black = WallpaperScheme::measure(filled({QColor(Qt::black)}));
        QCOMPARE(black.luminance, 0.0);
        const auto vivid = WallpaperScheme::measure(filled({QColor(Qt::red), QColor(Qt::blue)}));
        QVERIFY(vivid.colorfulness > 100);
    }

    void autoChoosesTheTypeFromTheColorfulness_data()
    {
        QTest::addColumn<QImage>("image");
        QTest::addColumn<QString>("type");
        // Gray with a trace of warmth: Material's neutral scheme.
        QTest::newRow("almost gray") << filled({QColor(0x40, 0x3e, 0x3c), QColor(0xc8, 0xc4, 0xc0)})
                                     << QStringLiteral("neutral");
        // A dull brown and a dull blue: content keeps their few colors.
        QTest::newRow("muted") << filled({QColor(0x6a, 0x5a, 0x4c), QColor(0x50, 0x58, 0x66)})
                               << QStringLiteral("content");
        QTest::newRow("colorful") << filled({QColor(0xe0, 0x40, 0x30), QColor(0x20, 0x80, 0xd0)})
                                  << QStringLiteral("tonal-spot");
    }

    void autoChoosesTheTypeFromTheColorfulness()
    {
        QFETCH(QImage, image);
        QFETCH(QString, type);
        const double colorfulness = WallpaperScheme::measure(image).colorfulness;
        QCOMPARE(WallpaperScheme::resolveType(QStringLiteral("auto"), colorfulness), type);
        // A type that the user chose wins over the picture.
        QCOMPARE(WallpaperScheme::resolveType(QStringLiteral("vibrant"), colorfulness), QStringLiteral("vibrant"));
        QCOMPARE(WallpaperScheme::resolveType(QStringLiteral("monochrome"), colorfulness),
                 QStringLiteral("monochrome"));
    }

    void autoThresholds()
    {
        QCOMPARE(WallpaperScheme::resolveType(QStringLiteral("auto"), 14.9), QStringLiteral("neutral"));
        QCOMPARE(WallpaperScheme::resolveType(QStringLiteral("auto"), 15.0), QStringLiteral("content"));
        QCOMPARE(WallpaperScheme::resolveType(QStringLiteral("auto"), 32.9), QStringLiteral("content"));
        QCOMPARE(WallpaperScheme::resolveType(QStringLiteral("auto"), 33.0), QStringLiteral("tonal-spot"));
        QVERIFY(WallpaperScheme::types().first() == QStringLiteral("auto"));
        // fidelity gives the output of content, so the setting does not offer it.
        QVERIFY(!WallpaperScheme::types().contains(QStringLiteral("fidelity")));
    }

    // Each level scales the chroma of a ground and keeps its tone, so every
    // contrast and the order of the grounds stay as matugen made them.
    void tintKeepsTheToneOfEveryGround_data()
    {
        QTest::addColumn<QString>("palette");
        QTest::addColumn<QString>("mode");
        const QJsonObject all = palettes();
        QVERIFY(all.size() >= 27);
        for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
            for (const auto& mode : {QStringLiteral("dark"), QStringLiteral("light")}) {
                QTest::addRow("%s %s", qPrintable(it.key()), qPrintable(mode)) << it.key() << mode;
            }
        }
    }

    void tintKeepsTheToneOfEveryGround()
    {
        QFETCH(QString, palette);
        QFETCH(QString, mode);
        const QVariantMap roles = palettes().value(palette).toObject().value(mode).toObject().toVariantMap();
        const bool dark = mode == QLatin1String("dark");
        QHash<QString, double> previousChroma;
        for (const QString& level : WallpaperScheme::tintLevels()) {
            const QVariantMap tinted = WallpaperScheme::tintGrounds(roles, level);
            for (const QString& name : WallpaperScheme::groundRoles()) {
                const QColor before = role(roles, name);
                const QColor after = role(tinted, name);
                QVERIFY2(std::abs(luminance(after) - luminance(before)) <= 0.0025 + 0.01 * luminance(before),
                         qPrintable(QStringLiteral("%1 %2: %3 -> %4").arg(level, name, before.name(), after.name())));
                const double c = chroma(after);
                if (level == QLatin1String("off")) {
                    QVERIFY2(c < 1.5, qPrintable(QStringLiteral("%1: %2").arg(name, after.name())));
                } else if (level == QLatin1String("low")) {
                    QCOMPARE(after, before);
                } else {
                    // More tint at each level, up to the edge of sRGB.
                    QVERIFY2(c >= previousChroma.value(name) - 0.75,
                             qPrintable(QStringLiteral("%1 %2: %3").arg(level, name, after.name())));
                }
                previousChroma[name] = c;
            }
            // The order of the grounds and the text contrast hold at each level.
            const QStringList order = groundOrder(dark);
            for (qsizetype i = 1; i < order.size(); ++i) {
                QVERIFY2(luminance(role(tinted, order[i])) >= luminance(role(tinted, order[i - 1])) - 0.002,
                         qPrintable(QStringLiteral("%1: %2 before %3").arg(level, order[i - 1], order[i])));
            }
            for (const QString& name : order) {
                QVERIFY(contrast(role(tinted, QStringLiteral("on_surface")), role(tinted, name)) >= 4.5);
                QVERIFY(contrast(role(tinted, QStringLiteral("on_surface_variant")), role(tinted, name)) >= 4.5);
            }
        }
    }

    void mediumTintIsVisibleOnAToneOfMaterial()
    {
        // The dark surface_container of the teal tonal-spot palette.
        const QColor ground(QStringLiteral("#1b2022"));
        const QColor medium = WallpaperScheme::tint(ground, QStringLiteral("medium"));
        const QColor high = WallpaperScheme::tint(ground, QStringLiteral("high"));
        QVERIFY(chroma(medium) > 1.9 * chroma(ground));
        QVERIFY(chroma(high) > 1.4 * chroma(medium));
        // The hue stays: still a cool, blue-green gray.
        QVERIFY(medium.blue() > medium.red() && high.blue() > high.red());
        // An unknown level and a gray change nothing.
        QCOMPARE(WallpaperScheme::tint(ground, QStringLiteral("loud")), ground);
        QCOMPARE(WallpaperScheme::tint(QColor(0x20, 0x20, 0x20), QStringLiteral("high")), QColor(0x20, 0x20, 0x20));
    }

    // Glass over a white and over a black wallpaper shows the lightness of the
    // opaque surface, so text keeps its contrast.
    void glassKeepsTheContrastOfTheText_data()
    {
        QTest::addColumn<QColor>("surface");
        QTest::addColumn<QColor>("text");
        QTest::addColumn<double>("opacity");
        QTest::addColumn<double>("backdrop");
        const QList<std::pair<QColor, QColor>> pairs{
            {QColor(QStringLiteral("#1b2022")), QColor(QStringLiteral("#dee3e6"))},
            {QColor(QStringLiteral("#101d32")), QColor(QStringLiteral("#e8eef9"))},
            {QColor(QStringLiteral("#f5fafc")), QColor(QStringLiteral("#171d1e"))},
            {QColor(QStringLiteral("#eef2fa")), QColor(QStringLiteral("#172740"))},
        };
        for (const auto& [surface, text] : pairs) {
            for (const double opacity : {0.93, 0.96}) {
                for (const double backdrop : {0.002, 0.2, 0.95}) {
                    QTest::addRow("%s %.2f %.3f", qPrintable(surface.name()), opacity, backdrop)
                        << surface << text << opacity << backdrop;
                }
            }
        }
    }

    void glassKeepsTheContrastOfTheText()
    {
        QFETCH(QColor, surface);
        QFETCH(QColor, text);
        QFETCH(double, opacity);
        QFETCH(double, backdrop);
        const auto gamma = [](double v) {
            return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
        };
        const double w = gamma(backdrop);
        const auto shown = [w](const QColor& glass) {
            const double a = glass.alphaF();
            return QColor::fromRgbF(float(a * glass.redF() + (1 - a) * w), float(a * glass.greenF() + (1 - a) * w),
                                    float(a * glass.blueF() + (1 - a) * w));
        };
        const QColor glass = WallpaperScheme::glassSurface(surface, opacity, backdrop);
        QVERIFY(glass.alphaF() >= float(opacity) - 0.001f);
        const double opaque = contrast(text, surface);
        QVERIFY2(std::abs(contrast(text, shown(glass)) - opaque) / opaque < 0.02,
                 qPrintable(QStringLiteral("%1 vs %2").arg(contrast(text, shown(glass))).arg(opaque)));

        // Without a known backdrop, or opaque, nothing moves.
        QColor plain = surface;
        plain.setAlphaF(float(opacity));
        QCOMPARE(WallpaperScheme::glassSurface(surface, opacity, -1), plain);
        QCOMPARE(WallpaperScheme::glassSurface(surface, 1, backdrop), surface);
        // No opacity is no surface: the color with alpha 0.
        for (const double none : {0.0, -0.5}) {
            const QColor clear = WallpaperScheme::glassSurface(surface, none, backdrop);
            QCOMPARE(clear.alpha(), 0);
            QCOMPARE(clear.rgb(), surface.rgb());
        }
    }

    void backdropLuminanceIsOfTheShownWallpaper()
    {
        QVariantMap settings{
            {QStringLiteral("wallpapers"),
             QVariantMap{{QString(), QVariantMap{{QStringLiteral("path"), QStringLiteral("/w/a.png")}}}}},
            {QStringLiteral("wallpaperTraits"),
             QVariantMap{{QStringLiteral("path"), QStringLiteral("/w/a.png")}, {QStringLiteral("luminance"), 0.4}}},
        };
        QCOMPARE(WallpaperScheme::primaryWallpaper(settings), QStringLiteral("/w/a.png"));
        QCOMPARE(WallpaperScheme::backdropLuminance(settings), 0.4);
        // Traits of another wallpaper are not known for this one.
        settings[QStringLiteral("wallpapers")] =
            QVariantMap{{QStringLiteral("DP-1"), QVariantMap{{QStringLiteral("path"), QStringLiteral("/w/b.png")}}}};
        QCOMPARE(WallpaperScheme::primaryWallpaper(settings), QStringLiteral("/w/b.png"));
        QCOMPARE(WallpaperScheme::backdropLuminance(settings), -1.0);
        settings.remove(QStringLiteral("wallpapers"));
        QCOMPARE(WallpaperScheme::backdropLuminance(settings), -1.0);
    }
};

QTEST_GUILESS_MAIN(TestWallpaperScheme)
#include "test_wallpaperscheme.moc"
