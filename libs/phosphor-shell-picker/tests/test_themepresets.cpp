// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// ThemePresets over fixtures/palettes: the included palettes lead, one tile per
// readable palette file follows, current.json and junk are skipped.

#include <PhosphorShellPicker/ThemePresets.h>

#include <PhosphorPaths/SuiteDirectories.h>

#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/PaletteStore.h>
#include <PhosphorTheme/ShellPalette.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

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

const QStringList kIncluded{QStringLiteral("Phosphor"), QStringLiteral("Midnight"), QStringLiteral("Ember"),
                            QStringLiteral("Paper"), QStringLiteral("Fjord")};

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
        QCOMPARE(names(presets), kIncluded + QStringList({QStringLiteral("Ember"), QStringLiteral("Flat")}));
        presets.rescan();
        QCOMPARE(changed.count(), 1);
    }

    // ctest runs this with no locale too. The order is the same there.
    void savedPalettesHaveTheOrderOfTheirNames()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString source = QDir(fixtures()).filePath(QStringLiteral("Flat.json"));
        for (const QString& name :
             {QStringLiteral("zebra"), QStringLiteral("Écran"), QStringLiteral("tone 10"), QStringLiteral("tone_2"),
              QStringLiteral("tone"), QStringLiteral("Beta"), QStringLiteral("tone 2"), QStringLiteral("alpha")}) {
            QVERIFY(QFile::copy(source, directory.filePath(name + QStringLiteral(".json"))));
        }
        ThemePresets presets;
        presets.setDirectory(directory.path());
        presets.rescan();
        QCOMPARE(names(presets),
                 kIncluded
                     + QStringList({QStringLiteral("alpha"), QStringLiteral("Beta"), QStringLiteral("Écran"),
                                    QStringLiteral("tone"), QStringLiteral("tone 2"), QStringLiteral("tone 10"),
                                    QStringLiteral("tone_2"), QStringLiteral("zebra")}));
    }

    void tokensAndSwatches()
    {
        ThemePresets presets;
        presets.setDirectory(fixtures());
        presets.rescan();
        // Wrapped shape. The fixture has the name of an included palette, which has no tokens.
        const QVariantMap wrapped = presets.tokensFor(QStringLiteral("Ember"));
        QCOMPARE(wrapped.value(QString::fromLatin1(TokenNames::Primary)).value<QColor>(),
                 QColor(QStringLiteral("#ff5522")));
        // Flat shape.
        QCOMPARE(
            presets.tokensFor(QStringLiteral("Flat")).value(QString::fromLatin1(TokenNames::Primary)).value<QColor>(),
            QColor(QStringLiteral("#22ff55")));
        QVERIFY(presets.tokensFor(QStringLiteral("Nope")).isEmpty());
    }

    // Each included palette has the colors of the design: the surface, the card and the four colors.
    void includedPalettesHaveTheirColors_data()
    {
        QTest::addColumn<QString>("id");
        QTest::addColumn<QStringList>("colors");
        const auto row = [](const char* id, const QStringList& colors) {
            QTest::newRow(id) << QString::fromLatin1(id) << colors;
        };
        row("spectrum",
            {QStringLiteral("#070f22"), QStringLiteral("#0b1730"), QStringLiteral("#22d3ee"), QStringLiteral("#3b82f6"),
             QStringLiteral("#a855f7"), QStringLiteral("#f43f5e")});
        row("midnight",
            {QStringLiteral("#141821"), QStringLiteral("#1d2330"), QStringLiteral("#22d3ee"), QStringLiteral("#3b82f6"),
             QStringLiteral("#a855f7"), QStringLiteral("#f43f5e")});
        row("ember-bright",
            {QStringLiteral("#1c1514"), QStringLiteral("#281e1c"), QStringLiteral("#f59e0b"), QStringLiteral("#f97316"),
             QStringLiteral("#ef4444"), QStringLiteral("#f43f5e")});
        row("paper",
            {QStringLiteral("#f3f5f8"), QStringLiteral("#ffffff"), QStringLiteral("#0ea5e9"), QStringLiteral("#2563eb"),
             QStringLiteral("#7c3aed"), QStringLiteral("#e11d48")});
        row("fjord",
            {QStringLiteral("#121a1e"), QStringLiteral("#1a252b"), QStringLiteral("#14b8a6"), QStringLiteral("#0ea5e9"),
             QStringLiteral("#6366f1"), QStringLiteral("#8b5cf6")});
    }
    void includedPalettesHaveTheirColors()
    {
        QFETCH(QString, id);
        QFETCH(QStringList, colors);
        ThemePresets presets;
        presets.setDirectory(QStringLiteral("/nonexistent/phosphor/palettes"));
        presets.rescan();
        const auto list = presets.presets();
        const auto entry = std::find_if(list.cbegin(), list.cend(), [&id](const QVariant& preset) {
            return preset.toMap().value(QStringLiteral("id")).toString() == id;
        });
        QVERIFY(entry != list.cend());
        QVERIFY(entry->toMap().value(QStringLiteral("builtIn")).toBool());
        QStringList shown;
        for (const QVariant& color : entry->toMap().value(QStringLiteral("swatches")).toList())
            shown.append(color.value<QColor>().name());
        QCOMPARE(shown, colors);
    }

    // The tile of a saved palette shows the surface and the card that the shell draws with it, and
    // its own four stops.
    void theTileOfASavedPaletteShowsItsColors()
    {
        const QVariantMap tokens = PhosphorTheme::PaletteStore::defaultPalette();
        const QVariantList swatches = ThemePresets::swatchesFor(tokens);
        QCOMPARE(swatches.size(), 6);
        QCOMPARE(swatches[0].value<QColor>(),
                 tokens.value(QString::fromLatin1(TokenNames::SurfaceContainerHigh)).value<QColor>());
        QCOMPARE(swatches[2].value<QColor>(),
                 tokens.value(QString::fromLatin1(TokenNames::BrandStop0)).value<QColor>());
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

    void appearanceRequiresCompleteStandardColors()
    {
        ThemePresets presets;
        presets.setDirectory(fixtures());
        presets.rescan();
        QVERIFY(presets.isCompletePalette(PhosphorTheme::PaletteStore::defaultPalette()));
        QVERIFY(!presets.isCompletePalette(presets.tokensFor(QStringLiteral("Flat"))));

        // A palette file needs the roles that the shell reads and the status
        // colors. It does not need the other Material 3 roles.
        QVariantMap core = PhosphorTheme::PaletteStore::defaultPalette();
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
        const QVariantMap full = PhosphorTheme::PaletteStore::defaultPalette();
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
        QCOMPARE(names(presets), kIncluded + QStringList(QStringLiteral("Full")));
        QCOMPARE(presets.tokensFor(QStringLiteral("Full")).size(), 61);
        QVERIFY(presets.isCompletePalette(presets.tokensFor(QStringLiteral("Full"))));
    }

    void missingDirectoryGivesTheBuiltInsOnly()
    {
        ThemePresets presets;
        presets.setDirectory(QStringLiteral("/nonexistent/phosphor/palettes"));
        presets.rescan();
        QCOMPARE(presets.count(), kIncluded.size());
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
        QCOMPARE(names(presets), kIncluded);
    }
};

QTEST_GUILESS_MAIN(TestThemePresets)
#include "test_themepresets.moc"
