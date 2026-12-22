// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// ThemePresets over fixtures/palettes: Dark and Light lead, one tile per
// readable palette file follows, current.json and junk are skipped.

#include <PhosphorShellPicker/ThemePresets.h>

#include <PhosphorPaths/SuiteDirectories.h>

#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/ShellPalette.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using PhosphorShellPicker::ThemePresets;
using PhosphorTheme::TokenNames;

namespace {

QString fixtures()
{
    return QDir(QStringLiteral(PHOSPHOR_PICKER_FIXTURES)).filePath(QStringLiteral("palettes"));
}

QStringList names(const ThemePresets& presets)
{
    QStringList list;
    for (const QVariant& entry : presets.presets()) {
        list.append(entry.toMap().value(QStringLiteral("name")).toString());
    }
    return list;
}

} // namespace

class TestThemePresets : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The presets sit in the app's data folder, which a process names before
    // anything reads a path.
    void initTestCase()
    {
        PhosphorPaths::setAppDirectoryName(QStringLiteral("phosphorshellpicker-test"));
    }

    void builtInsLeadThenFilesByName()
    {
        ThemePresets presets;
        presets.setDirectory(fixtures());
        QSignalSpy changed(&presets, &ThemePresets::presetsChanged);
        presets.rescan();
        QCOMPARE(changed.count(), 1);
        QCOMPARE(names(presets),
                 (QStringList{QStringLiteral("Dark"), QStringLiteral("Light"), QStringLiteral("Ember"),
                              QStringLiteral("Flat")}));
        presets.rescan();
        QCOMPARE(changed.count(), 1);
    }

    void tokensAndSwatches()
    {
        ThemePresets presets;
        presets.setDirectory(fixtures());
        presets.rescan();
        // Wrapped shape.
        QCOMPARE(
            presets.tokensFor(QStringLiteral("Ember")).value(QString::fromLatin1(TokenNames::Primary)).value<QColor>(),
            QColor(QStringLiteral("#ff5522")));
        // Flat shape.
        QCOMPARE(
            presets.tokensFor(QStringLiteral("Flat")).value(QString::fromLatin1(TokenNames::Primary)).value<QColor>(),
            QColor(QStringLiteral("#22ff55")));
        QVERIFY(presets.tokensFor(QStringLiteral("Nope")).isEmpty());

        const QVariantList swatches = ThemePresets::swatchesFor(ThemePresets::lightPalette());
        QCOMPARE(swatches.size(), 5);
        QCOMPARE(swatches[2].value<QColor>(), QColor(QStringLiteral("#3B82F6")));
    }

    void lightPaletteCarriesNoBrandStops()
    {
        const QVariantMap light = ThemePresets::lightPalette();
        QVERIFY(!light.contains(QString::fromLatin1(TokenNames::BrandStop0)));
        QVERIFY(light.contains(QString::fromLatin1(TokenNames::Background)));
        // The dark palette is the store's own.
        QVERIFY(ThemePresets::darkPalette().contains(QString::fromLatin1(TokenNames::BrandStop0)));
    }

    // The light grounds of the preset in format 2: the desktop surface_dim,
    // the sidebar surface_container_high, the window surface_container, the
    // card surface and the field surface_container_highest.
    void lightPaletteHasTheGroundsOfFormatTwo()
    {
        const QVariantMap light = ThemePresets::lightPalette();
        const auto hex = [&light](const char* role) {
            return light.value(QString::fromLatin1(role)).value<QColor>().name();
        };
        QCOMPARE(hex(TokenNames::SurfaceDim), QStringLiteral("#cbd5f0"));
        QCOMPARE(hex(TokenNames::SurfaceContainerHigh), QStringLiteral("#dce4f8"));
        QCOMPARE(hex(TokenNames::SurfaceContainer), QStringLiteral("#eef3ff"));
        QCOMPARE(hex(TokenNames::Surface), QStringLiteral("#ffffff"));
        QCOMPARE(hex(TokenNames::SurfaceContainerHighest), QStringLiteral("#e8eeff"));
        QCOMPARE(hex(TokenNames::SurfaceVariant), QStringLiteral("#cbd5f0"));
    }

    // Each ground in front is lighter: desktop, sidebar, window, card.
    void lightPaletteKeepsTheGroundOrder()
    {
        const QVariantMap light = ThemePresets::lightPalette();
        const auto lum = [&light](const char* role) {
            return PhosphorTheme::ShellPalette::contrast(light.value(QString::fromLatin1(role)).value<QColor>(),
                                                         QColor(Qt::black));
        };
        QVERIFY(lum(TokenNames::SurfaceDim) < lum(TokenNames::SurfaceContainerHigh));
        QVERIFY(lum(TokenNames::SurfaceContainerHigh) < lum(TokenNames::SurfaceContainer));
        QVERIFY(lum(TokenNames::SurfaceContainer) < lum(TokenNames::Surface));
    }

    // Appearance shows the error, the success and the warning of a palette as they are, and a
    // status color is text: 4.5 to 1 on the window and the card.
    void lightPaletteStatusColorsAreReadable()
    {
        const QVariantMap light = ThemePresets::lightPalette();
        const QColor window = light.value(QString::fromLatin1(TokenNames::SurfaceContainer)).value<QColor>();
        const QColor card = light.value(QString::fromLatin1(TokenNames::Surface)).value<QColor>();
        for (const char* role : {TokenNames::Error, TokenNames::Success, TokenNames::Warning}) {
            const QColor color = light.value(QString::fromLatin1(role)).value<QColor>();
            for (const QColor& ground : {window, card})
                QVERIFY2(PhosphorTheme::ShellPalette::contrast(color, ground) >= 4.5,
                         qPrintable(QStringLiteral("%1 on %2: %3")
                                        .arg(QLatin1String(role), ground.name())
                                        .arg(PhosphorTheme::ShellPalette::contrast(color, ground))));
        }
    }

    // A palette file without a "format" of 2 or more has the light grounds of
    // format 1: each moves to the role that the theme reads for it now. A dark
    // file and a file of format 2 stay as they are.
    void aPaletteFileOfFormatOneMovesItsLightGrounds()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QJsonObject light{{QStringLiteral("background"), QStringLiteral("#ece6da")},
                                {QStringLiteral("surface"), QStringLiteral("#f5f1e8")},
                                {QStringLiteral("surface_container_low"), QStringLiteral("#f1ece1")},
                                {QStringLiteral("surface_container_lowest"), QStringLiteral("#fcfaf7")},
                                {QStringLiteral("surface_container"), QStringLiteral("#ebe7de")},
                                {QStringLiteral("surface_dim"), QStringLiteral("#ede9e0")},
                                {QStringLiteral("surface_variant"), QStringLiteral("#d9d4cb")},
                                {QStringLiteral("on_surface"), QStringLiteral("#2b2118")},
                                {QStringLiteral("primary"), QStringLiteral("#8a5a2b")}};
        const auto write = [&dir](const QString& name, const QJsonObject& root) {
            QFile file(dir.filePath(name));
            if (file.open(QIODevice::WriteOnly))
                file.write(QJsonDocument(root).toJson());
            return dir.filePath(name);
        };
        const auto hex = [](const QVariantMap& tokens, const char* role) {
            return tokens.value(QString::fromLatin1(role)).value<QColor>().name();
        };
        for (const QJsonObject& root :
             {light, QJsonObject{{QStringLiteral("tokens"), light}},
              QJsonObject{{QStringLiteral("format"), 1}, {QStringLiteral("tokens"), light}}}) {
            const QVariantMap tokens = ThemePresets::readPaletteFile(write(QStringLiteral("old.json"), root));
            QCOMPARE(hex(tokens, "surface_dim"), QStringLiteral("#ede9e0"));
            QCOMPARE(hex(tokens, "surface_container_high"), QStringLiteral("#f1ece1"));
            QCOMPARE(hex(tokens, "surface_container"), QStringLiteral("#f5f1e8"));
            QCOMPARE(hex(tokens, "surface"), QStringLiteral("#fcfaf7"));
            QCOMPARE(hex(tokens, "surface_container_highest"), QStringLiteral("#ebe7de"));
            QCOMPARE(hex(tokens, "surface_variant"), QStringLiteral("#d9d4cb"));
        }
        const QVariantMap current = ThemePresets::readPaletteFile(write(
            QStringLiteral("new.json"), QJsonObject{{QStringLiteral("format"), 2}, {QStringLiteral("tokens"), light}}));
        QCOMPARE(hex(current, "surface"), QStringLiteral("#f5f1e8"));
        QCOMPARE(hex(current, "surface_container"), QStringLiteral("#ebe7de"));
        const QJsonObject dark{{QStringLiteral("surface"), QStringLiteral("#181c20")},
                               {QStringLiteral("surface_container"), QStringLiteral("#1c2024")},
                               {QStringLiteral("primary"), QStringLiteral("#8ab4f8")}};
        const QVariantMap darkTokens = ThemePresets::readPaletteFile(write(QStringLiteral("dark.json"), dark));
        QCOMPARE(darkTokens.size(), 3);
        QCOMPARE(hex(darkTokens, "surface"), QStringLiteral("#181c20"));
    }

    void builtInsSetEveryMaterialRole()
    {
        // A built-in preset that left a role out kept the value of the
        // palette before it, and the result mixed two schemes.
        const QVariantMap dark = ThemePresets::darkPalette();
        const QVariantMap light = ThemePresets::lightPalette();
        for (const char* name : TokenNames::MaterialRoles) {
            const QString role = QString::fromLatin1(name);
            QVERIFY2(dark.value(role).value<QColor>().isValid(), name);
            QVERIFY2(light.value(role).value<QColor>().isValid(), name);
        }
        QVERIFY(dark.size() <= PhosphorTheme::MaxPaletteTokens);
        QVERIFY(light.size() <= PhosphorTheme::MaxPaletteTokens);
    }

    void appearanceRequiresCompleteStandardColors()
    {
        ThemePresets presets;
        presets.setDirectory(fixtures());
        presets.rescan();
        QVERIFY(presets.isCompletePalette(ThemePresets::darkPalette()));
        QVERIFY(presets.isCompletePalette(ThemePresets::lightPalette()));
        QVERIFY(!presets.isCompletePalette(presets.tokensFor(QStringLiteral("Ember"))));

        // A palette file needs the roles that the shell reads and the status
        // colors. It does not need the other Material 3 roles.
        QVariantMap core = ThemePresets::lightPalette();
        for (const char* optional :
             {TokenNames::OnBackground, TokenNames::SurfaceDim, TokenNames::SurfaceContainerHighest,
              TokenNames::InversePrimary, TokenNames::PrimaryFixed, TokenNames::Scrim, TokenNames::SourceColor}) {
            QVERIFY(core.remove(QString::fromLatin1(optional)) == 1);
        }
        QVERIFY(presets.isCompletePalette(core));
        QVERIFY(core.remove(QString::fromLatin1(TokenNames::Warning)) == 1);
        QVERIFY(!presets.isCompletePalette(core));
    }

    void fileWithTheFullTokenSetIsOffered()
    {
        // 61 tokens: the 50 roles, the 7 status colors and the 4 brand stops.
        const QVariantMap full = ThemePresets::darkPalette();
        QCOMPARE(full.size(), 61);
        QJsonObject tokens;
        for (auto it = full.cbegin(); it != full.cend(); ++it) {
            tokens.insert(it.key(), it.value().value<QColor>().name(QColor::HexRgb));
        }
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QFile file(QDir(directory.path()).filePath(QStringLiteral("Full.json")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(QJsonDocument(QJsonObject{{QStringLiteral("tokens"), tokens}}).toJson()) > 0);
        file.close();

        ThemePresets presets;
        presets.setDirectory(directory.path());
        presets.rescan();
        QCOMPARE(names(presets),
                 (QStringList{QStringLiteral("Dark"), QStringLiteral("Light"), QStringLiteral("Full")}));
        QCOMPARE(presets.tokensFor(QStringLiteral("Full")).size(), 61);
        QVERIFY(presets.isCompletePalette(presets.tokensFor(QStringLiteral("Full"))));
    }

    void missingDirectoryGivesTheBuiltInsOnly()
    {
        ThemePresets presets;
        presets.setDirectory(QStringLiteral("/nonexistent/phosphor/palettes"));
        presets.rescan();
        QCOMPARE(presets.count(), 2);
    }

    void incompletePaletteIsNotOffered()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QFile file(QDir(directory.path()).filePath(QStringLiteral("Incomplete.json")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(R"({"primary":"#22ff55"})") > 0);
        file.close();

        ThemePresets presets;
        presets.setDirectory(directory.path());
        presets.rescan();
        QCOMPARE(names(presets), (QStringList{QStringLiteral("Dark"), QStringLiteral("Light")}));
    }
};

QTEST_GUILESS_MAIN(TestThemePresets)
#include "test_themepresets.moc"
