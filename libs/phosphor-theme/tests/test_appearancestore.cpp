// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/PaletteStore.h>
#include <PhosphorTheme/ShellPalette.h>
#include <PhosphorTheme/WallpaperScheme.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QFile>
#include <QImage>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>
using PhosphorTheme::AppearanceStore;
namespace {
// Makes a folder read-only and gives its rights back at the end of the
// scope, also when a check fails first.
class ReadOnlyFolder
{
public:
    explicit ReadOnlyFolder(QString path)
        : m_path(std::move(path))
        , m_set(QFile::setPermissions(m_path, QFileDevice::ReadOwner | QFileDevice::ExeOwner))
    {
    }
    ~ReadOnlyFolder()
    {
        restore();
    }
    ReadOnlyFolder(const ReadOnlyFolder&) = delete;
    ReadOnlyFolder& operator=(const ReadOnlyFolder&) = delete;
    bool isSet() const
    {
        return m_set;
    }
    void restore()
    {
        if (std::exchange(m_set, false))
            QFile::setPermissions(m_path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }

private:
    QString m_path;
    bool m_set;
};
// Counts the warnings of a value that takes its default: one for each read
// of a file with a bad value.
int g_badValueWarnings = 0;
QtMessageHandler g_previousHandler = nullptr;
void countBadValueWarnings(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    if (message.contains(QLatin1String("is not valid, so it takes its default")))
        ++g_badValueWarnings;
    g_previousHandler(type, context, message);
}
void writeFile(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(bytes);
}
// The six light grounds that Phosphor.Design's Theme shows for roles of a
// format: desktop, sidebar, window, card, field and track.
using Layers = std::array<QString, 6>;
QString hex(const QVariantMap& roles, std::initializer_list<const char*> names)
{
    for (const char* name : names) {
        const QVariant value = roles.value(QString::fromLatin1(name));
        const QColor color = value.typeId() == QMetaType::QColor ? value.value<QColor>() : QColor(value.toString());
        if (color.isValid())
            return color.name(QColor::HexRgb);
    }
    return {};
}
double oklabDistance(const QColor& x, const QColor& y);
// Format 2, as Phosphor.Design's Theme reads it. The track is surface_variant,
// or surface_dim when surface_variant is less than 0.025 from the field and
// surface_dim is farther from it.
Layers lightLayers(const QVariantMap& roles)
{
    const QString field = hex(roles, {"surface_container_highest", "surface_container"});
    const QString variant = hex(roles, {"surface_variant"});
    const QString dim = hex(roles, {"surface_dim"});
    const double apart = variant.isEmpty() ? 0 : oklabDistance(QColor(variant), QColor(field));
    const QString track =
        !variant.isEmpty() && !dim.isEmpty() && apart < 0.025 && oklabDistance(QColor(dim), QColor(field)) > apart
        ? dim
        : variant;
    return {hex(roles, {"surface_dim", "background"}),
            hex(roles, {"surface_container_high", "surface_container_low"}),
            hex(roles, {"surface_container", "surface", "background"}),
            hex(roles, {"surface", "surface_container_lowest"}),
            field,
            track.isEmpty() ? dim : track};
}
Layers layers(const char* desktop, const char* sidebar, const char* window, const char* card, const char* field,
              const char* track)
{
    return {QString::fromLatin1(desktop), QString::fromLatin1(sidebar), QString::fromLatin1(window),
            QString::fromLatin1(card),    QString::fromLatin1(field),   QString::fromLatin1(track)};
}
// A color in OKLab.
std::array<double, 3> oklab(const QColor& c)
{
    const auto linear = [](double v) {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    const double r = linear(c.redF()), g = linear(c.greenF()), b = linear(c.blueF());
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
            1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}
// The hue of a color in OKLab, in degrees.
double oklabHue(const QColor& c)
{
    const auto lab = oklab(c);
    return std::atan2(lab[2], lab[1]) * 180.0 / std::numbers::pi;
}
double oklabDistance(const QColor& x, const QColor& y)
{
    const auto a = oklab(x);
    const auto b = oklab(y);
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}
QString describe(const Layers& l)
{
    return QStringList(l.cbegin(), l.cend()).join(QLatin1Char(' '));
}
// A light library palette that the shell saved in format 1: a warm paper
// theme with few roles, which the shell completed.
QVariantMap paperFormat1()
{
    return {{QStringLiteral("background"), QStringLiteral("#ece6da")},
            {QStringLiteral("surface"), QStringLiteral("#f5f1e8")},
            {QStringLiteral("on_surface"), QStringLiteral("#2b2118")},
            {QStringLiteral("primary"), QStringLiteral("#8a5a2b")},
            {QStringLiteral("secondary"), QStringLiteral("#5e6b3a")},
            {QStringLiteral("tertiary"), QStringLiteral("#7a4e6e")},
            {QStringLiteral("error"), QStringLiteral("#b3261e")}};
}
// The picker preset "Light" as the shell saved it in format 1.
QVariantMap pickerLightFormat1()
{
    return {{QStringLiteral("background"), QStringLiteral("#f6f9ff")},
            {QStringLiteral("surface"), QStringLiteral("#eef3ff")},
            {QStringLiteral("surface_dim"), QStringLiteral("#cbd5f0")},
            {QStringLiteral("surface_bright"), QStringLiteral("#ffffff")},
            {QStringLiteral("surface_container_lowest"), QStringLiteral("#ffffff")},
            {QStringLiteral("surface_container_low"), QStringLiteral("#f2f6ff")},
            {QStringLiteral("surface_container"), QStringLiteral("#e8eeff")},
            {QStringLiteral("surface_container_high"), QStringLiteral("#dce5fb")},
            {QStringLiteral("surface_container_highest"), QStringLiteral("#d0daf4")},
            {QStringLiteral("surface_variant"), QStringLiteral("#cbd5f0")},
            {QStringLiteral("on_surface"), QStringLiteral("#0b1730")},
            {QStringLiteral("primary"), QStringLiteral("#3b82f6")}};
}
}
Q_DECLARE_METATYPE(Layers)
class TestAppearanceStore : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // A settings file or a preset of an earlier version can have settings
    // that no longer exist. They go without a message, and the others stay.
    void removedSettingsOfAnEarlierVersionGo()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("appearance.json"));
        const QByteArray old =
            "{\"version\":1,\"settings\":{\"radius\":20,\"surfaceEffect\":\"glass\",\"surfacePacks\":true,"
            "\"desktopStyle\":false,\"presentation\":\"stage\"}}";
        writeFile(path, old);
        AppearanceStore store(path);
        QVERIFY2(store.error().isEmpty(), qPrintable(store.error()));
        QVERIFY2(store.notice().isEmpty(), qPrintable(store.notice()));
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 20);
        for (const auto& key : {QStringLiteral("surfaceEffect"), QStringLiteral("surfacePacks"),
                                QStringLiteral("desktopStyle"), QStringLiteral("presentation")})
            QVERIFY(!store.values().contains(key));
        const QString preset = dir.filePath(QStringLiteral("preset.json"));
        writeFile(preset, old);
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QVERIFY2(store.importPreset(QUrl::fromLocalFile(preset)), qPrintable(store.error()));
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 20);
    }
    // The light mode was a material. A file or a preset of an earlier version
    // keeps its mode and its look: the bar was opaque in the light mode, and the
    // material of the dark mode comes back only where the user did not choose
    // the light mode.
    void theLightMaterialBecomesTheLightMode_data()
    {
        QTest::addColumn<QVariantMap>("old");
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("material");
        const QString material = QStringLiteral("material"), dark = QStringLiteral("darkMaterial"),
                      follow = QStringLiteral("followSystemColorScheme");
        const QString glass = QStringLiteral("glass"), solid = QStringLiteral("solid"), light = QStringLiteral("light");
        QTest::newRow("light") << QVariantMap{{material, light}} << light << solid;
        QTest::newRow("light, glass before") << QVariantMap{{material, light}, {dark, glass}} << light << solid;
        QTest::newRow("light of the system")
            << QVariantMap{{material, light}, {dark, glass}, {follow, true}} << light << glass;
        QTest::newRow("bad material") << QVariantMap{{material, QStringLiteral("glas")}, {dark, solid}}
                                      << QStringLiteral("dark") << solid;
        QTest::newRow("solid") << QVariantMap{{material, solid}, {dark, solid}} << QStringLiteral("dark") << solid;
        QTest::newRow("glass") << QVariantMap{{material, glass}, {dark, glass}} << QStringLiteral("dark") << glass;
        QTest::newRow("no material") << QVariantMap{{dark, solid}} << QStringLiteral("dark") << glass;
    }
    void theLightMaterialBecomesTheLightMode()
    {
        QFETCH(QVariantMap, old);
        QFETCH(QString, mode);
        QFETCH(QString, material);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path,
                  QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                            {QStringLiteral("settings"), QJsonObject::fromVariantMap(old)}})
                      .toJson());
        AppearanceStore store(path);
        QVERIFY2(store.error().isEmpty(), qPrintable(store.error()));
        QVERIFY2(store.notice().isEmpty(), qPrintable(store.notice()));
        QCOMPARE(store.values().value(QStringLiteral("colorMode")).toString(), mode);
        QCOMPARE(store.values().value(QStringLiteral("material")).toString(), material);
        QVERIFY(!store.values().contains(QStringLiteral("darkMaterial")));
        QCOMPARE(store.light(), mode == QLatin1String("light"));
        // The upgraded settings do not change again.
        QCOMPARE(AppearanceStore::upgrade(store.values()), store.values());
    }
    // The gap between windows is a value of the desktop, not of a look: it
    // takes each value of the compositor, and a preset keeps it.
    void theWindowGapIsNoPartOfAPreset()
    {
        AppearanceStore store{QString()};
        QCOMPARE(store.values().value(QStringLiteral("gap")).toInt(), 8);
        QVERIFY(store.setValue(QStringLiteral("gap"), 0));
        QVERIFY(!store.setValue(QStringLiteral("gap"), -1));
        QVERIFY(!store.setValue(QStringLiteral("gap"), 201));
        QVERIFY(store.setValue(QStringLiteral("gap"), 200));
        QVERIFY(store.setValue(QStringLiteral("gap"), 13));
        for (const auto& preset : {QStringLiteral("phosphor"), QStringLiteral("paper"), QStringLiteral("ember")}) {
            QVERIFY(store.applyPreset(preset));
            QCOMPARE(store.values().value(QStringLiteral("gap")).toInt(), 13);
            QCOMPARE(store.currentPreset(), preset);
        }
        QTemporaryDir dir;
        const QString preset = dir.filePath(QStringLiteral("preset.json"));
        writeFile(preset, "{\"version\":1,\"settings\":{\"radius\":20,\"gap\":22}}");
        QVERIFY2(store.importPreset(QUrl::fromLocalFile(preset)), qPrintable(store.error()));
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 20);
        QCOMPARE(store.values().value(QStringLiteral("gap")).toInt(), 13);
    }
    void libraryPaletteTakesTheFullTokenSet()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        // The built-in palette is the full set: the 50 Material 3 roles, the
        // 7 status colors and the 4 brand stops.
        const QVariantMap full = PhosphorTheme::PaletteStore::defaultPalette();
        QCOMPARE(full.size(), 61);
        QVERIFY(store.setLibraryPalette(QStringLiteral("Phosphor"), full));
        QCOMPARE(store.values().value(QStringLiteral("libraryPalette")).toMap().size(), 61);

        QVariantMap tooMany = full;
        for (int i = 0; tooMany.size() <= PhosphorTheme::MaxPaletteTokens; ++i) {
            tooMany.insert(QStringLiteral("extra_%1").arg(i), QColor(Qt::black));
        }
        const auto saved = store.values();
        QVERIFY(!store.setLibraryPalette(QStringLiteral("Phosphor"), tooMany));
        QCOMPARE(store.values(), saved);
    }
    // Text and controls keep their contrast with the default palette: 4.5 to 1
    // for the text on each ground and on a lit fill, and 3 to 1 for a mark in
    // the accent or in a stop.
    // The included palettes keep it too, and so does each accent.
    void theDefaultPaletteKeepsItsContrast_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("palette");
        QTest::addColumn<QString>("accent");
        QStringList palettes = PhosphorTheme::ShellPalette::includedPalettes();
        QCOMPARE(palettes,
                 (QStringList{QStringLiteral("midnight"), QStringLiteral("ember-bright"), QStringLiteral("paper"),
                              QStringLiteral("fjord")}));
        palettes.prepend(QStringLiteral("spectrum"));
        for (const QString& palette : std::as_const(palettes)) {
            for (const char* mode : {"dark", "light"}) {
                for (const QString& accent : PhosphorTheme::ShellPalette::accentNames())
                    QTest::addRow("%s %s %s", qPrintable(palette), mode, qPrintable(accent))
                        << QString::fromLatin1(mode) << palette << accent;
            }
        }
    }
    void theDefaultPaletteKeepsItsContrast()
    {
        QFETCH(QString, mode);
        auto settings = AppearanceStore::defaults();
        settings[QStringLiteral("colorMode")] = mode;
        QFETCH(QString, palette);
        QFETCH(QString, accent);
        settings[QStringLiteral("palette")] = palette;
        settings[QStringLiteral("accent")] = accent;
        const auto shell = PhosphorTheme::ShellPalette::fromSettings(settings);
        const auto contrast = &PhosphorTheme::ShellPalette::contrast;
        for (const QColor& ground : {shell.surface, shell.card, shell.recess}) {
            QVERIFY(contrast(shell.text, ground) >= 4.5);
            QVERIFY(contrast(shell.muted, ground) >= 4.5);
        }
        QList<QColor> marks = shell.stops;
        marks.append(shell.accent);
        for (const QColor& mark : std::as_const(marks)) {
            for (const QColor& ground : {shell.surface, shell.card})
                QVERIFY2(contrast(mark, ground) >= 3.0,
                         qPrintable(mark.name() + u' ' + QString::number(contrast(mark, ground))));
        }
        const auto roles = PhosphorTheme::ShellPalette::roles(settings);
        QVERIFY(contrast(roles.value(QStringLiteral("on_primary")).value<QColor>(), shell.accent) >= 4.5);
    }
    // The accent is one of the four colors of the palette. The focus and the four marks stay.
    void theAccentKeepsTheFocusAndTheStops_data()
    {
        QTest::addColumn<QString>("palette");
        for (const char* palette : {"spectrum", "ember", "ember-bright", "wallpaper", "library"})
            QTest::newRow(palette) << QString::fromLatin1(palette);
    }
    void theAccentKeepsTheFocusAndTheStops()
    {
        QFETCH(QString, palette);
        AppearanceStore store{QString()};
        QCOMPARE(store.values().value(QStringLiteral("accent")).toString(), QStringLiteral("blue"));
        if (palette == QLatin1String("library"))
            QVERIFY(store.setLibraryPalette(QStringLiteral("Mine"), PhosphorTheme::PaletteStore::defaultPalette()));
        else
            QVERIFY(store.setValue(QStringLiteral("palette"), palette));
        const auto before = store.roles();
        const auto palettes = store.palette();
        const auto accents = palettes.value(QStringLiteral("accents")).toList();
        QCOMPARE(accents.size(), 4);
        QCOMPARE(accents[0], before.value(QStringLiteral("primary")));
        const QStringList names = PhosphorTheme::ShellPalette::accentNames();
        for (int i = 0; i < 4; ++i) {
            QVERIFY(store.setValue(QStringLiteral("accent"), names[i]));
            const auto roles = store.roles();
            QCOMPARE(roles.value(QStringLiteral("primary")).value<QColor>(), accents[i].value<QColor>());
            QCOMPARE(store.palette().value(QStringLiteral("accent")).value<QColor>(), accents[i].value<QColor>());
            for (const auto& role :
                 {QStringLiteral("secondary"), QStringLiteral("tertiary"), QStringLiteral("brand_stop_1")})
                QCOMPARE(roles.value(role), before.value(role));
            QCOMPARE(store.palette().value(QStringLiteral("stops")), palettes.value(QStringLiteral("stops")));
            QCOMPARE(store.palette().value(QStringLiteral("accents")), QVariant(accents));
        }
        QVERIFY(!store.setValue(QStringLiteral("accent"), QStringLiteral("green")));
    }
    // The default palette with each accent has the colors of the design, and the focus stays cyan.
    void theAccentsOfTheDefaultPaletteAreTheOnesOfTheDesign()
    {
        AppearanceStore store{QString()};
        const auto names = PhosphorTheme::ShellPalette::accentNames();
        const QStringList dark{QStringLiteral("#3b82f6"), QStringLiteral("#22d3ee"), QStringLiteral("#a855f7"),
                               QStringLiteral("#f43f5e")};
        const QStringList light{QStringLiteral("#2563eb"), QStringLiteral("#0e7490"), QStringLiteral("#9333ea"),
                                QStringLiteral("#e11d48")};
        for (const bool isLight : {false, true}) {
            QVERIFY(store.setValue(QStringLiteral("colorMode"),
                                   isLight ? QStringLiteral("light") : QStringLiteral("dark")));
            for (int i = 0; i < 4; ++i) {
                QVERIFY(store.setValue(QStringLiteral("accent"), names[i]));
                QCOMPARE(store.roles().value(QStringLiteral("primary")).value<QColor>().name(),
                         (isLight ? light : dark)[i]);
                QCOMPARE(store.roles().value(QStringLiteral("secondary")).value<QColor>().name(),
                         isLight ? QStringLiteral("#0e7490") : QStringLiteral("#22d3ee"));
            }
        }
    }
    // The accents of an included palette are the ones of the design, or very near to them.
    void theAccentsOfAnIncludedPaletteStayNearTheDesign()
    {
        AppearanceStore store{QString()};
        QVERIFY(store.choosePalette(QStringLiteral("midnight")));
        const QStringList design{QStringLiteral("#3b82f6"), QStringLiteral("#22d3ee"), QStringLiteral("#a855f7"),
                                 QStringLiteral("#f43f5e")};
        const auto accents = store.palette().value(QStringLiteral("accents")).toList();
        for (int i = 0; i < 4; ++i) {
            const QColor want(design[i]), have = accents[i].value<QColor>();
            QVERIFY2(std::abs(want.lightnessF() - have.lightnessF()) < 0.05
                         && std::abs(want.hslSaturationF() - have.hslSaturationF()) < 0.03,
                     qPrintable(have.name()));
        }
        // The third and the fourth color of Ember are both red. They stay two colors.
        QVERIFY(store.choosePalette(QStringLiteral("ember-bright")));
        const auto ember = store.palette().value(QStringLiteral("accents")).toList();
        QVERIFY(std::abs(ember[2].value<QColor>().lightnessF() - QColor(QStringLiteral("#ef4444")).lightnessF())
                < 0.05);
    }
    // The text on the accent has contrast, also for a saved palette with an accent of a middle lightness.
    void theTextOnTheAccentOfASavedPaletteIsReadable()
    {
        AppearanceStore store{QString()};
        QVERIFY(store.setLibraryPalette(QStringLiteral("Mine"),
                                        {{QStringLiteral("background"), QStringLiteral("#0E1118")},
                                         {QStringLiteral("surface"), QStringLiteral("#0E1118")},
                                         {QStringLiteral("on_surface"), QStringLiteral("#E6EDFF")},
                                         {QStringLiteral("primary"), QStringLiteral("#3B82F6")},
                                         {QStringLiteral("tertiary"), QStringLiteral("#8054F0")}}));
        QVERIFY(store.setValue(QStringLiteral("accent"), QStringLiteral("purple")));
        const auto roles = store.roles();
        const auto primary = roles.value(QStringLiteral("primary")).value<QColor>();
        QVERIFY(store.contrast(roles.value(QStringLiteral("on_primary")).value<QColor>(), primary) >= 4.5);
    }
    // A preset has the accent of its palette: with another one, no preset is the current one.
    void aPresetResetsTheAccent()
    {
        AppearanceStore store{QString()};
        QVERIFY(store.applyPreset(QStringLiteral("phosphor")));
        QCOMPARE(store.currentPreset(), QStringLiteral("phosphor"));
        QVERIFY(store.setValue(QStringLiteral("accent"), QStringLiteral("rose")));
        QCOMPARE(store.currentPreset(), QStringLiteral("custom"));
        QVERIFY(store.applyPreset(QStringLiteral("phosphor")));
        QCOMPARE(store.values().value(QStringLiteral("accent")).toString(), QStringLiteral("blue"));
    }
    // A source of the palette comes back with the palette that it had.
    void aPaletteSourceKeepsItsPalette()
    {
        AppearanceStore store{QString()};
        const auto palette = [&store] {
            return store.values().value(QStringLiteral("palette")).toString();
        };
        QVERIFY(!store.choosePaletteSource(QStringLiteral("custom")));
        QCOMPARE(palette(), QStringLiteral("spectrum"));
        QVERIFY(store.choosePalette(QStringLiteral("fjord")));
        QVERIFY(store.choosePaletteSource(QStringLiteral("wallpaper")));
        QCOMPARE(palette(), QStringLiteral("wallpaper"));
        QVERIFY(store.choosePaletteSource(QStringLiteral("library")));
        QCOMPARE(palette(), QStringLiteral("fjord"));
        QVERIFY(store.setLibraryPalette(QStringLiteral("Mine"), PhosphorTheme::PaletteStore::defaultPalette()));
        QVERIFY(store.choosePalette(QStringLiteral("paper")));
        QVERIFY(store.light());
        QVERIFY(store.choosePaletteSource(QStringLiteral("custom")));
        QCOMPARE(palette(), QStringLiteral("library"));
        QCOMPARE(store.values().value(QStringLiteral("libraryPaletteName")).toString(), QStringLiteral("Mine"));
        QVERIFY(!store.light());
        QVERIFY(store.choosePaletteSource(QStringLiteral("library")));
        QCOMPARE(palette(), QStringLiteral("paper"));
        QVERIFY(store.light());
        // Each way out of an included palette remembers it.
        QVERIFY(store.choosePalette(QStringLiteral("midnight")));
        QVERIFY(store.setLibraryPalette(QStringLiteral("Mine"), PhosphorTheme::PaletteStore::defaultPalette()));
        QVERIFY(store.choosePaletteSource(QStringLiteral("library")));
        QCOMPARE(palette(), QStringLiteral("midnight"));
        QVERIFY(store.applyPreset(QStringLiteral("paper")));
        QVERIFY(store.choosePaletteSource(QStringLiteral("library")));
        QCOMPARE(palette(), QStringLiteral("midnight"));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QVERIFY(store.choosePaletteSource(QStringLiteral("library")));
        QCOMPARE(palette(), QStringLiteral("midnight"));
        // A preview that goes there and back changes nothing.
        QVERIFY(store.beginPreview());
        QVERIFY(store.choosePaletteSource(QStringLiteral("wallpaper")));
        QVERIFY(store.dirty());
        QVERIFY(store.choosePaletteSource(QStringLiteral("library")));
        QVERIFY(!store.dirty());
        store.endPreview();
        QVERIFY(!store.choosePalette(QStringLiteral("library")));
        QVERIFY(!store.choosePaletteSource(QStringLiteral("spectrum")));
    }
    // The way back from the palette of the wallpaper is stored, and keeps the color mode.
    void thePaletteBeforeTheWallpaperComesBack()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("appearance.json"));
        const auto value = [](const AppearanceStore& store, const char* key) {
            return store.values().value(QLatin1String(key));
        };
        {
            AppearanceStore store(path);
            QVERIFY(store.setLibraryPalette(QStringLiteral("Mine"), PhosphorTheme::PaletteStore::defaultPalette()));
            QVERIFY(store.setValue(QStringLiteral("followSystemColorScheme"), true));
            QVERIFY(store.choosePaletteSource(QStringLiteral("wallpaper")));
        }
        AppearanceStore store(path);
        QVERIFY(store.choosePaletteSource(QStringLiteral("previous")));
        QCOMPARE(value(store, "palette").toString(), QStringLiteral("library"));
        QVERIFY(value(store, "followSystemColorScheme").toBool());
        QVERIFY(store.choosePalette(QStringLiteral("fjord")));
        QVERIFY(store.choosePaletteSource(QStringLiteral("previous")));
        QCOMPARE(value(store, "palette").toString(), QStringLiteral("fjord"));
        QVERIFY(store.choosePaletteSource(QStringLiteral("wallpaper")));
        // A preview that goes to a palette and back to the wallpaper shows no change.
        QVERIFY(store.beginPreview());
        QVERIFY(store.setLibraryPalette(QStringLiteral("Mine"), PhosphorTheme::PaletteStore::defaultPalette()));
        QVERIFY(store.dirty());
        store.revertPreview();
        QVERIFY(store.choosePalette(QStringLiteral("midnight")));
        QVERIFY(store.dirty());
        QVERIFY(store.setValues([&store] {
            auto next = store.savedValues();
            next[QStringLiteral("palette")] = QStringLiteral("midnight");
            return next;
        }()));
        QVERIFY(store.choosePaletteSource(QStringLiteral("wallpaper")));
        QVERIFY(value(store, "includedPalette") != store.savedValues().value(QStringLiteral("includedPalette")));
        QVERIFY(!store.dirty());
        store.endPreview();
        QCOMPARE(value(store, "includedPalette").toString(), QStringLiteral("fjord"));
        // A preview of a saved palette that the user reverts leaves no trace.
        QVERIFY(store.beginPreview());
        QVERIFY(store.setLibraryPalette(QStringLiteral("Other"), PhosphorTheme::PaletteStore::defaultPalette()));
        store.revertPreview();
        QVERIFY(store.choosePaletteSource(QStringLiteral("previous")));
        QCOMPARE(value(store, "palette").toString(), QStringLiteral("fjord"));
        store.endPreview();
        // A saved palette that lost its name cannot come back, so the included one does.
        QVERIFY(store.setLibraryPalette(QStringLiteral("Mine"), PhosphorTheme::PaletteStore::defaultPalette()));
        QVERIFY(store.choosePaletteSource(QStringLiteral("wallpaper")));
        QVERIFY(store.setValue(QStringLiteral("libraryPaletteName"), QString()));
        QVERIFY(store.choosePaletteSource(QStringLiteral("previous")));
        QCOMPARE(value(store, "palette").toString(), QStringLiteral("fjord"));
    }
    // The settings that a preview does not change stay readable.
    void savedValuesAreTheOnesBeforeThePreview()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("radius"), 20));
        QCOMPARE(store.savedValues().value(QStringLiteral("radius")).toInt(), 12);
        QVERIFY(store.applyPreview());
        QCOMPARE(store.savedValues().value(QStringLiteral("radius")).toInt(), 20);
        store.endPreview();
        QCOMPARE(store.savedValues(), store.values());
    }
    // The light grounds of format 2 read one role higher. Each mixed light
    // palette moved its colors with them: each layer shows the color that it
    // showed in format 1.
    void builtInLightPalettesKeepTheirLayers_data()
    {
        QTest::addColumn<QString>("palette");
        QTest::addColumn<Layers>("format1");
        const Layers brand = layers("#e1e8f4", "#e8edf7", "#eef2fa", "#f9fafd", "#e3e8f1", "#d0d6e0");
        QTest::newRow("ember") << QStringLiteral("ember") << brand;
        // The ramp of the wallpaper colors, before matugen gives its roles.
        QTest::newRow("wallpaper") << QStringLiteral("wallpaper")
                                   << layers("#e3e6f0", "#e9ebf4", "#eef0f7", "#f9fafc", "#e4e6ed", "#d1d3db");
    }
    void builtInLightPalettesKeepTheirLayers()
    {
        QFETCH(QString, palette);
        QFETCH(Layers, format1);
        auto settings = AppearanceStore::defaults();
        settings[QStringLiteral("palette")] = palette;
        settings[QStringLiteral("colorMode")] = QStringLiteral("light");
        const QVariantMap roles = PhosphorTheme::ShellPalette::roles(settings);
        const Layers now = lightLayers(roles);
        QVERIFY2(now == format1, qPrintable(describe(now)));
        // The shell reads the same window, card and desktop.
        const auto shell = PhosphorTheme::ShellPalette::fromRoles(roles, palette, QStringLiteral("glass"));
        QCOMPARE(shell.surface.name(), format1[2]);
        QCOMPARE(shell.card.name(), format1[3]);
        QCOMPARE(shell.recess.name(), format1[0]);
    }

    // A library palette that the shell saved in format 1 loads as format 2,
    // and each layer keeps its color. A dark palette stays as it is.
    void aFormatOneLibraryPaletteKeepsItsLayers_data()
    {
        QTest::addColumn<QVariantMap>("tokens");
        QTest::addColumn<Layers>("format1");
        QTest::addColumn<QVariantMap>("text1");
        const auto text = [](const char* surface, const char* variant, const char* outline, const char* onPrimary) {
            return QVariantMap{{QStringLiteral("on_surface"), QString::fromLatin1(surface)},
                               {QStringLiteral("on_surface_variant"), QString::fromLatin1(variant)},
                               {QStringLiteral("outline"), QString::fromLatin1(outline)},
                               {QStringLiteral("on_primary"), QString::fromLatin1(onPrimary)}};
        };
        QTest::newRow("paper") << paperFormat1()
                               << layers("#ede9e0", "#f1ece1", "#f5f1e8", "#fcfaf7", "#ebe7de", "#d9d4cb")
                               << text("#2b2118", "#685f56", "#908980", "#f5f1e8");
        QTest::newRow("picker light") << pickerLightFormat1()
                                      << layers("#cbd5f0", "#f2f6ff", "#eef3ff", "#ffffff", "#e8eeff", "#cbd5f0")
                                      << text("#0b1730", "#4f596e", "#7d8598", "#0b1730");
        // The light roles of matugen (teal, tonal spot) that a palette file or a
        // look of format 1 held: the field was surface_container (tone 94), the
        // track surface_variant (90).
        const QVariantMap matugen{{QStringLiteral("background"), QStringLiteral("#f5fafc")},
                                  {QStringLiteral("surface"), QStringLiteral("#f5fafc")},
                                  {QStringLiteral("surface_dim"), QStringLiteral("#d5dbdd")},
                                  {QStringLiteral("surface_bright"), QStringLiteral("#f5fafc")},
                                  {QStringLiteral("surface_container_lowest"), QStringLiteral("#ffffff")},
                                  {QStringLiteral("surface_container_low"), QStringLiteral("#eff4f7")},
                                  {QStringLiteral("surface_container"), QStringLiteral("#e9eff1")},
                                  {QStringLiteral("surface_container_high"), QStringLiteral("#e3e9eb")},
                                  {QStringLiteral("surface_container_highest"), QStringLiteral("#dee3e5")},
                                  {QStringLiteral("surface_variant"), QStringLiteral("#dbe4e7")},
                                  {QStringLiteral("on_surface"), QStringLiteral("#171d1e")},
                                  {QStringLiteral("on_surface_variant"), QStringLiteral("#3f484b")},
                                  {QStringLiteral("outline"), QStringLiteral("#6f797b")},
                                  {QStringLiteral("primary"), QStringLiteral("#00687b")},
                                  {QStringLiteral("on_primary"), QStringLiteral("#ffffff")}};
        QTest::newRow("matugen") << matugen << layers("#d5dbdd", "#eff4f7", "#f5fafc", "#ffffff", "#e9eff1", "#dbe4e7")
                                 << text("#171d1e", "#3f484b", "#6f797b", "#ffffff");
        // Text that fails 4.5:1: format 1 made a readable text, and the outline
        // and the text on the primary came from it.
        QTest::newRow("faint text") << QVariantMap{{QStringLiteral("surface"), QStringLiteral("#f4f1ec")},
                                                   {QStringLiteral("primary"), QStringLiteral("#ff6633")},
                                                   {QStringLiteral("on_surface"), QStringLiteral("#c0b8b0")}}
                                    << layers("#f2efea", "#f4f1ec", "#f4f1ec", "#fbfaf8", "#f1eee9", "#ede9e4")
                                    << text("#6c6156", "#6d6155", "#b0a9a1", "#f4f1ec");
    }
    void aFormatOneLibraryPaletteKeepsItsLayers()
    {
        QFETCH(QVariantMap, tokens);
        QFETCH(Layers, format1);
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const QJsonObject settings{{QStringLiteral("palette"), QStringLiteral("library")},
                                   {QStringLiteral("material"), QStringLiteral("light")},
                                   {QStringLiteral("libraryPaletteName"), QStringLiteral("Saved")},
                                   {QStringLiteral("libraryPalette"), QJsonObject::fromVariantMap(tokens)}};
        writeFile(path,
                  QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("settings"), settings}})
                      .toJson());
        AppearanceStore store(path);
        QVERIFY2(store.error().isEmpty(), qPrintable(store.error()));
        QCOMPARE(store.values().value(QStringLiteral("libraryPaletteFormat")).toInt(),
                 PhosphorTheme::ShellPalette::LibraryPaletteFormat);
        const Layers now = lightLayers(PhosphorTheme::ShellPalette::roles(store.values()));
        QVERIFY2(now == format1, qPrintable(describe(now)));
        // Format 2 does not move again: not in memory, and not after a save and a new read.
        QCOMPARE(AppearanceStore::upgrade(store.values()), store.values());
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QCOMPARE(AppearanceStore(path).values(), store.values());
        // A preset that an earlier version exported moves the same way.
        AppearanceStore imported(dir.filePath(QStringLiteral("other.json")));
        writeFile(dir.filePath(QStringLiteral("old.json")),
                  QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("settings"), settings}})
                      .toJson());
        QVERIFY(imported.importPreset(QUrl::fromLocalFile(dir.filePath(QStringLiteral("old.json")))));
        QCOMPARE(imported.values().value(QStringLiteral("libraryPalette")),
                 store.values().value(QStringLiteral("libraryPalette")));
        // The text roles keep the colors that format 1 made from the grounds.
        const QVariantMap roles = PhosphorTheme::ShellPalette::roles(store.values());
        QFETCH(QVariantMap, text1);
        for (auto it = text1.cbegin(); it != text1.cend(); ++it)
            QCOMPARE(roles.value(it.key()).value<QColor>().name(), QColor(it.value().toString()).name());
    }

    void aFormatOneDarkPaletteStaysAsItIs()
    {
        const QVariantMap dark{{QStringLiteral("background"), QStringLiteral("#101418")},
                               {QStringLiteral("surface"), QStringLiteral("#181c20")},
                               {QStringLiteral("surface_container"), QStringLiteral("#1c2024")},
                               {QStringLiteral("primary"), QStringLiteral("#8ab4f8")}};
        const QVariantMap upgraded = AppearanceStore::upgrade({{QStringLiteral("libraryPalette"), dark}});
        QCOMPARE(upgraded.value(QStringLiteral("libraryPalette")).toMap(), dark);
        QCOMPARE(upgraded.value(QStringLiteral("libraryPaletteFormat")).toInt(),
                 PhosphorTheme::ShellPalette::LibraryPaletteFormat);
        // Settings without a library palette get no format.
        QVERIFY(!AppearanceStore::upgrade({{QStringLiteral("radius"), 12}})
                     .contains(QStringLiteral("libraryPaletteFormat")));
    }

    // The migration keeps a palette within MaxPaletteTokens: the tokens that
    // are not Material roles go first.
    void aMovedPaletteKeepsTheTokenLimit()
    {
        QVariantMap tokens = paperFormat1();
        // The status colors and the brand stops sort after most names, and stay.
        for (const char* name : {"success", "warning", "warning_bright", "brand_stop_3"})
            tokens[QString::fromLatin1(name)] = QStringLiteral("#3a7a3a");
        for (int i = 0; tokens.size() < PhosphorTheme::MaxPaletteTokens; ++i)
            tokens[QStringLiteral("extra_%1").arg(i, 2, 10, QLatin1Char('0'))] = QStringLiteral("#123456");
        const QVariantMap moved = PhosphorTheme::ShellPalette::migrateLightLadder(tokens);
        QVERIFY(moved.size() <= PhosphorTheme::MaxPaletteTokens);
        QCOMPARE(QColor(moved.value(QStringLiteral("surface_container")).toString()),
                 QColor(QStringLiteral("#f5f1e8")));
        QVERIFY(moved.contains(QStringLiteral("extra_00")));
        for (const char* name : {"success", "warning", "warning_bright", "brand_stop_3"})
            QVERIFY2(moved.contains(QString::fromLatin1(name)), name);
        QVERIFY(!moved.contains(QStringLiteral("extra_%1").arg(PhosphorTheme::MaxPaletteTokens - 8)));
        const QVariantMap upgraded = AppearanceStore::upgrade(
            {{QStringLiteral("palette"), QStringLiteral("library")}, {QStringLiteral("libraryPalette"), tokens}});
        QVERIFY(upgraded.value(QStringLiteral("libraryPalette")).toMap().size() <= PhosphorTheme::MaxPaletteTokens);
    }

    // Only the current format is a valid value. A file with an older format
    // number moves its palette as a file without one.
    void theLibraryPaletteFormatIsChecked()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QCOMPARE(store.values().value(QStringLiteral("libraryPaletteFormat")).toInt(), 2);
        QVERIFY(store.setValue(QStringLiteral("libraryPaletteFormat"), 2));
        for (const QVariant& bad : {QVariant(1), QVariant(3), QVariant(2.5), QVariant(QStringLiteral("2")), QVariant()})
            QVERIFY2(!store.setValue(QStringLiteral("libraryPaletteFormat"), bad), qPrintable(bad.toString()));
        QVariantMap older{{QStringLiteral("libraryPalette"), paperFormat1()},
                          {QStringLiteral("libraryPaletteFormat"), 1}};
        older = AppearanceStore::upgrade(older);
        QCOMPARE(older.value(QStringLiteral("libraryPaletteFormat")).toInt(), 2);
        QCOMPARE(older.value(QStringLiteral("libraryPalette")).toMap().value(QStringLiteral("surface_container")),
                 QVariant(QStringLiteral("#f5f1e8")));
    }

    // The status colors of the brand keep 4.5 to 1 on the light grounds of the
    // shell, with the hues of the brand.
    void theBrandLightStatusColorsAreReadable()
    {
        auto settings = AppearanceStore::defaults();
        settings[QStringLiteral("colorMode")] = QStringLiteral("light");
        const QVariantMap roles = PhosphorTheme::ShellPalette::roles(settings);
        const auto shell =
            PhosphorTheme::ShellPalette::fromRoles(roles, QStringLiteral("spectrum"), QStringLiteral("glass"));
        const struct
        {
            const char* role;
            const char* brand;
        } statuses[] = {{"danger", "#e11d48"}, {"success", "#059669"}, {"warning", "#b45309"}};
        for (const auto& status : statuses) {
            const QColor color = roles.value(QString::fromLatin1(status.role)).value<QColor>();
            for (const QColor& ground : {shell.surface, shell.card})
                QVERIFY2(PhosphorTheme::ShellPalette::contrast(color, ground) >= 4.5,
                         qPrintable(QStringLiteral("%1 %2 on %3: %4")
                                        .arg(QLatin1String(status.role), color.name(), ground.name())
                                        .arg(PhosphorTheme::ShellPalette::contrast(color, ground))));
            QVERIFY2(std::abs(oklabHue(color) - oklabHue(QColor(QLatin1String(status.brand)))) <= 1.0, status.role);
        }
    }

    // A library palette needs only a surface and a primary color. The shell
    // still gets a valid color for each field, in both modes, and its text
    // keeps 4.5:1 on the surface.
    void aLibraryPaletteWithFewColorsGivesEveryColor()
    {
        // Dark, light, and two mid-grays near the point where white text
        // stops to pass.
        for (const QString& surface : {QStringLiteral("#202028"), QStringLiteral("#f4f1ec"), QStringLiteral("#808080"),
                                       QStringLiteral("#a0a0a0")}) {
            const QVariantMap settings{
                {QStringLiteral("palette"), QStringLiteral("library")},
                {QStringLiteral("libraryPalette"),
                 QVariantMap{{QStringLiteral("surface"), surface},
                             {QStringLiteral("primary"), QStringLiteral("#ff6633")}}},
            };
            const auto palette = PhosphorTheme::ShellPalette::fromSettings(settings);
            for (const QColor& color : {palette.surface, palette.card, palette.recess, palette.text, palette.muted,
                                        palette.outline, palette.accent}) {
                QVERIFY2(color.isValid(), qPrintable(surface));
            }
            for (const QColor& ground : {palette.surface, palette.card, palette.recess}) {
                QVERIFY2(PhosphorTheme::ShellPalette::contrast(palette.text, ground) >= 4.5, qPrintable(surface));
                QVERIFY2(PhosphorTheme::ShellPalette::contrast(palette.muted, ground) >= 4.5, qPrintable(surface));
            }
            QVERIFY(palette.card != palette.surface);
            // The surface of the palette is the window of the shell in the
            // dark mode, and its card in the light mode.
            if (PhosphorTheme::ShellPalette::isLightGround(QColor(surface))) {
                QCOMPARE(palette.card, QColor(surface));
                // Each ground in front is lighter, and the track stands apart.
                const Layers light = lightLayers(PhosphorTheme::ShellPalette::roles(settings));
                const auto lum = [](const QString& c) {
                    return PhosphorTheme::ShellPalette::contrast(QColor(c), QColor(Qt::black));
                };
                QVERIFY2(lum(light[0]) < lum(light[1]) && lum(light[1]) < lum(light[2])
                             && lum(light[2]) < lum(light[3]),
                         qPrintable(describe(light)));
                QVERIFY2(light[5] != light[4] && light[5] != light[0], qPrintable(describe(light)));
            } else {
                QCOMPARE(palette.surface, QColor(surface));
            }
            const auto roles = PhosphorTheme::ShellPalette::roles(settings);
            for (const char* name :
                 {"on_surface", "on_surface_variant", "on_background", "on_primary", "outline", "surface_container",
                  "surface_container_high", "surface_container_highest", "surface_variant", "surface_bright"}) {
                QVERIFY2(roles.value(QString::fromLatin1(name)).value<QColor>().isValid(), name);
            }
            // The two text roles agree.
            QCOMPARE(roles.value(QStringLiteral("on_background")), roles.value(QStringLiteral("on_surface")));
            const QColor primary(QStringLiteral("#ff6633"));
            const QColor onPrimary = roles.value(QStringLiteral("on_primary")).value<QColor>();
            // The text on the primary is the better of the surface and the
            // readable text.
            const QColor onSurface = roles.value(QStringLiteral("on_surface")).value<QColor>();
            QVERIFY2(PhosphorTheme::ShellPalette::contrast(onPrimary, primary)
                         >= std::max(PhosphorTheme::ShellPalette::contrast(palette.surface, primary),
                                     PhosphorTheme::ShellPalette::contrast(onSurface, primary)),
                     qPrintable(surface));
        }
        // A text color that already passes stays as the user wrote it.
        const QVariantMap written{
            {QStringLiteral("palette"), QStringLiteral("library")},
            {QStringLiteral("libraryPalette"),
             QVariantMap{{QStringLiteral("surface"), QStringLiteral("#ffffff")},
                         {QStringLiteral("primary"), QStringLiteral("#3355aa")},
                         {QStringLiteral("on_surface"), QStringLiteral("#444444")}}},
        };
        QCOMPARE(PhosphorTheme::ShellPalette::roles(written).value(QStringLiteral("on_surface")).value<QColor>(),
                 QColor(QStringLiteral("#444444")));
    }

    void libraryPalettePreviewsPersistsAndValidates()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        const auto original = store.values();
        const QVariantMap colors{{QStringLiteral("surface_container"), QColor(QStringLiteral("#f5f1e8"))},
                                 {QStringLiteral("surface_container_high"), QColor(QStringLiteral("#e5dccd"))},
                                 {QStringLiteral("surface"), QColor(QStringLiteral("#fffdf8"))},
                                 {QStringLiteral("on_surface"), QColor(QStringLiteral("#252015"))},
                                 {QStringLiteral("primary"), QColor(QStringLiteral("#765432"))},
                                 {QStringLiteral("secondary"), QColor(QStringLiteral("#674d8c"))}};
        QVERIFY(store.beginPreview());
        QVERIFY(store.setLibraryPalette(QStringLiteral("Sand"), colors));
        QCOMPARE(store.values().value(QStringLiteral("palette")).toString(), QStringLiteral("library"));
        QCOMPARE(store.values().value(QStringLiteral("colorMode")).toString(), QStringLiteral("light"));
        QCOMPARE(store.values().value(QStringLiteral("libraryPaletteFormat")).toInt(), 2);
        QCOMPARE(store.palette().value(QStringLiteral("surface")).value<QColor>(), QColor(QStringLiteral("#f5f1e8")));
        // In the light mode, a card is lighter than its window.
        QCOMPARE(store.palette().value(QStringLiteral("card")).value<QColor>(), QColor(QStringLiteral("#fffdf8")));
        QVERIFY(store.dirty());
        QCOMPARE(AppearanceStore(path).values(), original);
        store.revertPreview();
        QCOMPARE(store.values(), original);
        QVERIFY(store.setLibraryPalette(QStringLiteral("Sand"), colors));
        QVERIFY(store.applyPreview());
        store.endPreview();
        QCOMPARE(AppearanceStore(path).values(), store.values());
        const auto saved = store.values();
        QVERIFY(!store.setLibraryPalette(QStringLiteral("Broken"),
                                         {{QStringLiteral("surface"), QStringLiteral("#ffffff")}}));
        QCOMPARE(store.values(), saved);
        QVERIFY(!store.setValue(QStringLiteral("libraryPalette"),
                                QVariantMap{{QStringLiteral("bad key"), QStringLiteral("#ffffff")}}));
        QCOMPARE(store.values(), saved);
    }

    void statusPreferencesDefaultsAndPartialVisibility()
    {
        const auto defaults = AppearanceStore::defaults();
        const QVariantList order{QStringLiteral("focus"),      QStringLiteral("awake"),   QStringLiteral("wifi"),
                                 QStringLiteral("audio"),      QStringLiteral("battery"), QStringLiteral("bluetooth"),
                                 QStringLiteral("microphone"), QStringLiteral("power"),   QStringLiteral("nightlight"),
                                 QStringLiteral("airplane")};
        const QVariantMap visibility{{QStringLiteral("wifi"), QStringLiteral("always")},
                                     {QStringLiteral("audio"), QStringLiteral("always")},
                                     {QStringLiteral("bluetooth"), QStringLiteral("auto")},
                                     {QStringLiteral("battery"), QStringLiteral("auto")},
                                     {QStringLiteral("microphone"), QStringLiteral("auto")},
                                     {QStringLiteral("nightlight"), QStringLiteral("hidden")},
                                     {QStringLiteral("focus"), QStringLiteral("auto")},
                                     {QStringLiteral("awake"), QStringLiteral("auto")},
                                     {QStringLiteral("airplane"), QStringLiteral("auto")},
                                     {QStringLiteral("power"), QStringLiteral("auto")}};
        QCOMPARE(defaults.value(QStringLiteral("statusOrder")).toList(), order);
        QCOMPARE(defaults.value(QStringLiteral("statusVisibility")).toMap(), visibility);
        QCOMPARE(defaults.value(QStringLiteral("statusLimit")).toInt(), 4);
        QVERIFY(!defaults.value(QStringLiteral("statusBatteryPercent")).toBool());
        QVariantMap normalized;
        QVERIFY(AppearanceStore::validate(
            {{QStringLiteral("statusVisibility"), QVariantMap{{QStringLiteral("wifi"), QStringLiteral("hidden")}}},
             {QStringLiteral("statusLimit"), 2.0}},
            normalized));
        auto expected = visibility;
        expected[QStringLiteral("wifi")] = QStringLiteral("hidden");
        QCOMPARE(normalized.value(QStringLiteral("statusVisibility")).toMap(), expected);
        QCOMPARE(normalized.value(QStringLiteral("statusLimit")).metaType().id(), QMetaType::Int);
        QVERIFY(AppearanceStore::validate(
            {{QStringLiteral("statusLimit"), qlonglong(6)}, {QStringLiteral("statusVisibility"), QVariantMap{}}},
            normalized));
        QCOMPARE(normalized.value(QStringLiteral("statusVisibility")).toMap(), visibility);
        QCOMPARE(normalized.value(QStringLiteral("statusLimit")).toInt(), 6);
    }
    /// A new default does not change the order and the choices in a saved file.
    void savedStatusPreferencesWinOverNewDefaults()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const QVariantList order{QStringLiteral("wifi"),    QStringLiteral("audio"),      QStringLiteral("bluetooth"),
                                 QStringLiteral("battery"), QStringLiteral("microphone"), QStringLiteral("nightlight"),
                                 QStringLiteral("focus"),   QStringLiteral("airplane"),   QStringLiteral("power"),
                                 QStringLiteral("awake")};
        auto visibility = AppearanceStore::defaults().value(QStringLiteral("statusVisibility")).toMap();
        visibility[QStringLiteral("bluetooth")] = QStringLiteral("hidden");
        visibility[QStringLiteral("focus")] = QStringLiteral("hidden");
        {
            AppearanceStore store(path);
            auto next = store.values();
            next[QStringLiteral("statusOrder")] = order;
            next[QStringLiteral("statusVisibility")] = visibility;
            QVERIFY(store.setValues(next));
        }
        const auto loaded = AppearanceStore(path).values();
        QCOMPARE(loaded.value(QStringLiteral("statusOrder")).toList(), order);
        QCOMPARE(loaded.value(QStringLiteral("statusVisibility")).toMap(), visibility);
    }
    void aSavedStatusOrderKeepsItsIconsWithOtherIcons_data()
    {
        QTest::addColumn<QString>("saved");
        QTest::addColumn<QString>("expected");
        // A shell with no keep awake wrote this one.
        const QString nine = QStringLiteral("wifi audio bluetooth battery microphone nightlight focus airplane power");
        const QString old =
            QStringLiteral("wifi audio bluetooth battery microphone nightlight focus awake airplane power");
        const QString standard =
            QStringLiteral("focus awake wifi audio battery bluetooth microphone power nightlight airplane");
        QTest::newRow("an order without keep awake") << nine << old;
        QTest::newRow("an order with each icon") << old << old;
        QTest::newRow("an unknown icon") << QStringLiteral("weather ") + old << old;
        QTest::newRow("a new icon at the start")
            << QStringLiteral("power airplane wifi audio battery bluetooth microphone nightlight")
            << QStringLiteral("focus awake power airplane wifi audio battery bluetooth microphone nightlight");
        QTest::newRow("a new icon after its neighbor")
            << QStringLiteral("audio focus wifi bluetooth microphone power nightlight airplane")
            << QStringLiteral("audio battery focus awake wifi bluetooth microphone power nightlight airplane");
        QTest::newRow("two new icons")
            << QStringLiteral("airplane focus wifi audio battery bluetooth microphone")
            << QStringLiteral("airplane focus awake wifi audio battery bluetooth microphone power nightlight");
        QTest::newRow("an icon twice") << QStringLiteral("wifi ") + old << old;
        QTest::newRow("no icon") << QString() << standard;
    }
    /// A shell with more or fewer icons reads the same file, and the user keeps the order.
    void aSavedStatusOrderKeepsItsIconsWithOtherIcons()
    {
        QFETCH(QString, saved);
        QFETCH(QString, expected);
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const QJsonObject settings{
            {QStringLiteral("statusOrder"),
             QJsonArray::fromStringList(saved.split(QLatin1Char(' '), Qt::SkipEmptyParts))},
            {QStringLiteral("statusVisibility"),
             QJsonObject{{QStringLiteral("weather"), QStringLiteral("soon")},
                         {QStringLiteral("wifi"), QStringLiteral("hidden")}}},
        };
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("settings"), settings}})
                       .toJson());
        file.close();
        auto visibility = AppearanceStore::defaults().value(QStringLiteral("statusVisibility")).toMap();
        visibility[QStringLiteral("wifi")] = QStringLiteral("hidden");
        // The same file as the settings and as a preset.
        AppearanceStore importing(dir.filePath(QStringLiteral("importing.json")));
        QVERIFY(importing.importPreset(QUrl::fromLocalFile(path)));
        for (const auto& loaded : {AppearanceStore(path).values(), importing.values()}) {
            QCOMPARE(loaded.value(QStringLiteral("statusOrder")).toStringList().join(QLatin1Char(' ')), expected);
            QCOMPARE(loaded.value(QStringLiteral("statusVisibility")).toMap(), visibility);
        }
    }
    /// A bad order costs only the order.
    void aBadStatusOrderKeepsTheChoicesOfTheIcons()
    {
        const auto read =
            AppearanceStore::sanitize({{QStringLiteral("statusOrder"), QVariantList{QStringLiteral("wifi"), 3}},
                                       {QStringLiteral("statusVisibility"),
                                        QVariantMap{{QStringLiteral("weather"), QStringLiteral("auto")},
                                                    {QStringLiteral("wifi"), QStringLiteral("hidden")}}}});
        QCOMPARE(read.value(QStringLiteral("statusOrder")),
                 AppearanceStore::defaults().value(QStringLiteral("statusOrder")));
        QCOMPARE(read.value(QStringLiteral("statusVisibility")).toMap().value(QStringLiteral("wifi")).toString(),
                 QStringLiteral("hidden"));
    }
    void statusPreferencesPersistAndSharePreviewTransaction()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        auto next = store.values();
        auto order = next.value(QStringLiteral("statusOrder")).toList();
        order.prepend(order.takeLast());
        auto visibility = next.value(QStringLiteral("statusVisibility")).toMap();
        visibility[QStringLiteral("power")] = QStringLiteral("always");
        next[QStringLiteral("statusOrder")] = order;
        next[QStringLiteral("statusVisibility")] = visibility;
        next[QStringLiteral("statusLimit")] = 6;
        next[QStringLiteral("statusBatteryPercent")] = true;
        QSignalSpy changed(&store, &AppearanceStore::changed);
        QSignalSpy geometry(&store, &AppearanceStore::geometryChanged);
        QVERIFY(store.setValues(next));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(geometry.count(), 0);
        QVERIFY(store.setValues(next));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(store.currentPreset(), QStringLiteral("phosphor"));
        for (const auto& preset : {QStringLiteral("paper"), QStringLiteral("ember"), QStringLiteral("phosphor")}) {
            QVERIFY(store.applyPreset(preset));
            for (const auto& key : {QStringLiteral("statusOrder"), QStringLiteral("statusVisibility"),
                                    QStringLiteral("statusLimit"), QStringLiteral("statusBatteryPercent")})
                QCOMPARE(store.values().value(key), next.value(key));
        }
        const auto saved = store.values();
        QCOMPARE(AppearanceStore(path).values(), saved);
        const auto exported = QUrl::fromLocalFile(dir.filePath(QStringLiteral("status.json")));
        QVERIFY(store.exportPreset(exported));
        AppearanceStore imported(dir.filePath(QStringLiteral("imported.json")));
        QVERIFY(imported.importPreset(exported));
        QCOMPARE(imported.values(), saved);
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("statusLimit"), 2));
        QVERIFY(store.setValue(QStringLiteral("statusBatteryPercent"), false));
        QCOMPARE(AppearanceStore(path).values(), saved);
        QVERIFY(store.dirty());
        store.revertPreview();
        QCOMPARE(store.values(), saved);
        QVERIFY(store.setValue(QStringLiteral("statusLimit"), 3));
        store.endPreview();
        QCOMPARE(store.values(), saved);
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("statusLimit"), 5));
        QVERIFY(store.applyPreview());
        store.endPreview();
        QCOMPARE(AppearanceStore(path).values().value(QStringLiteral("statusLimit")).toInt(), 5);
    }
    void aRefusedSettingTellsWhy_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QVariant>("value");
        QTest::addColumn<QString>("reason");
        int count = 0;
        const auto row = [&count](const char* key, const QVariant& value, const char* reason) {
            QTest::addRow("%s %d", key, ++count) << QString::fromLatin1(key) << value << QString::fromLatin1(reason);
        };
        const auto names = [](int count, int size = 1) {
            QVariantList list;
            for (int i = 0; i < count; ++i)
                list.append(QStringLiteral("id:%1").arg(i, size, 10, QLatin1Char('0')));
            return list;
        };
        row("none-such", 1, "There is no setting \"none-such\".");
        row("edge", QStringLiteral("left"), "edge must be one of: top, bottom.");
        row("glow", 1, "glow must be true or false.");
        row("dockIconSize", 31, "dockIconSize must be a whole number from 32 to 64.");
        row("trayLimit", 5, "trayLimit must be a whole number from 0 to 4.");
        row("statsInterval", 1.5, "statsInterval must be a whole number from 1 to 10.");
        row("barInset", QStringLiteral("8"), "barInset must be a whole number from 6 to 30.");
        row("uiFont", 12, "uiFont must be text with the name of a font family, at most 80 characters.");
        row("statsMetrics", QVariantList{},
            "statsMetrics must be a list of one to three different metrics of: cpu, gpu, memory, network, storage.");
        row("statusOrder", QVariantList{},
            "statusOrder must be a list with each of these one time: wifi, audio, bluetooth, battery, microphone, "
            "nightlight, focus, airplane, power, awake.");
        row("statsMetrics", QVariantList{QStringLiteral("cpu"), QStringLiteral("cpu")},
            "statsMetrics must be a list of one to three different metrics of: cpu, gpu, memory, network, storage.");
        row("statusVisibility", QVariantMap{{QStringLiteral("wifi"), QStringLiteral("no")}},
            "statusVisibility must be an object that gives always, auto or hidden to some of: wifi, audio, bluetooth, "
            "battery, microphone, nightlight, focus, airplane, power, awake.");
        row("trayVisibility", QVariant::fromValue(nullptr),
            "trayVisibility must be an object that gives pinned, auto, overflow or hidden to tray icons, such as "
            "\"id:Example\", 256 at most. A name has at most 512 characters.");
        row("trayOrder", names(257),
            "trayOrder must be a list of different tray icons, such as \"id:Example\", 256 at most. A name has at most "
            "512 characters.");
        // A fault of an entry comes before the size.
        row("trayOrder", names(255, 400) + names(1, 400),
            "trayOrder must be a list of different tray icons, such as \"id:Example\", 256 at most. A name has at most "
            "512 characters.");
        row("trayOrder", names(256, 400), "trayOrder holds too much data.");
        row("pinnedApps", names(65),
            "pinnedApps must be a list of different app IDs, 64 at most. An ID has at most 128 characters, and no "
            "space at "
            "its start or end.");
        row("barLayout",
            QVariantMap{{QStringLiteral("left"), QVariantList{QVariant(QVariantList{})}},
                        {QStringLiteral("center"), QVariantList{}},
                        {QStringLiteral("right"), QVariantList{}}},
            "barLayout must be an object with left, center and right. Each is a list of groups of widget IDs. No "
            "group is empty, a widget is there one time at most, and there are 24 widgets at most. An ID has at most "
            "80 characters: letters, digits, \"_\", \".\" and \"-\", and no sign is the first one.");
        row("statsGpuId", QStringLiteral("card 0"),
            "statsGpuId must be text with at most 80 characters: letters, digits, \"_\", \".\", \":\" and \"-\".");
        row("libraryPaletteName", 1, "libraryPaletteName must be text with at most 80 characters.");
        row("libraryPalette", QVariantMap{{QStringLiteral("surface"), 1}},
            "libraryPalette must be an object that gives colors, such as \"#336699\", to roles of a palette, 96 at "
            "most. "
            "A role starts with a lowercase letter and has at most 64 characters: lowercase letters, digits and "
            "\"_\".");
        row("wallpaperColors", QVariantList{}, "The value of wallpaperColors is not valid.");
    }
    void aRefusedSettingTellsWhy()
    {
        QFETCH(QString, key);
        QFETCH(QVariant, value);
        QFETCH(QString, reason);
        const auto checked = AppearanceStore::checkSetting(key, value);
        QVERIFY(!checked);
        QCOMPARE(checked.error(), reason);
        // The store gives the same reason.
        AppearanceStore store(QString{});
        QVERIFY(!store.setValue(key, value));
        QCOMPARE(store.error(), reason);
    }
    // Each end of a range is valid, and the next number is not. The type is
    // always the same, also for the number types of JSON.
    void aNumberIsInItsRange_data()
    {
        QTest::addColumn<int>("minimum");
        QTest::addColumn<int>("maximum");
        QTest::newRow("focusStop") << -1 << 3;
        QTest::newRow("textScale") << 90 << 115;
        QTest::newRow("barInset") << 6 << 30;
        QTest::newRow("dockIconSize") << 32 << 64;
        QTest::newRow("dockMagnify") << 100 << 200;
        QTest::newRow("radius") << 4 << 30;
        QTest::newRow("gap") << 0 << 200;
        QTest::newRow("statsInterval") << 1 << 10;
        QTest::newRow("trayLimit") << 0 << 4;
        QTest::newRow("statusLimit") << 2 << 6;
    }
    void aNumberIsInItsRange()
    {
        QFETCH(int, minimum);
        QFETCH(int, maximum);
        const QString key = QString::fromLatin1(QTest::currentDataTag());
        for (const QVariant& value : {QVariant(minimum), QVariant(double(maximum)), QVariant(qlonglong(maximum))}) {
            QVERIFY(AppearanceStore::checkSetting(key, value));
            QVariantMap result;
            QVERIFY(AppearanceStore::validate({{key, value}}, result));
            QCOMPARE(result.value(key).metaType().id(), int(QMetaType::Int));
            QCOMPARE(result.value(key).toInt(), value.toInt());
        }
        for (const QVariant& value :
             {QVariant(minimum - 1), QVariant(maximum + 1), QVariant(), QVariant::fromValue(nullptr)})
            QVERIFY(!AppearanceStore::checkSetting(key, value));
    }
    void theTrayIconsHaveOneLimitTogether()
    {
        AppearanceStore store(QString{});
        QVariantMap visibility;
        for (int i = 0; i < 200; ++i)
            visibility.insert(QStringLiteral("id:a%1").arg(i), QStringLiteral("auto"));
        QVERIFY(store.setValue(QStringLiteral("trayVisibility"), visibility));
        QVariantList order;
        for (int i = 0; i < 100; ++i)
            order.append(QStringLiteral("id:b%1").arg(i));
        QVERIFY(!store.setValue(QStringLiteral("trayOrder"), order));
        QVERIFY2(store.error().contains(QLatin1String("256 different tray icons together")), qPrintable(store.error()));
    }
    // The name comes from a file, so a long one or a control character does
    // not go into the error.
    void anImportNamesTheWrongSetting()
    {
        QTemporaryDir dir;
        AppearanceStore store(QString{});
        const auto import = [&](const QJsonObject& settings) {
            const QString path = dir.filePath(QStringLiteral("look.json"));
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly))
                return QString();
            file.write(
                QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("settings"), settings}})
                    .toJson());
            file.close();
            return store.importPreset(QUrl::fromLocalFile(path)) ? QString() : store.error();
        };
        QCOMPARE(import({{QStringLiteral("edge"), QStringLiteral("left")}}),
                 QStringLiteral("edge must be one of: top, bottom."));
        QCOMPARE(import({{QString(5000, QLatin1Char('x')), 1}}),
                 QStringLiteral("There is no setting \"a name that cannot be shown\"."));
    }
    void eachDefaultSettingPassesTheCheck()
    {
        const auto defaults = AppearanceStore::defaults();
        for (auto it = defaults.cbegin(); it != defaults.cend(); ++it) {
            const auto checked = AppearanceStore::checkSetting(it.key(), it.value());
            QVERIFY2(checked, qPrintable(checked ? QString() : checked.error()));
        }
    }
    void aLibraryPaletteThatIsNotSavedTellsWhy()
    {
        AppearanceStore store(QString{});
        QVERIFY(AppearanceStore::checkSetting(QStringLiteral("palette"), QStringLiteral("library")));
        QVERIFY(!store.setValue(QStringLiteral("palette"), QStringLiteral("library")));
        QVERIFY2(store.error().contains(QLatin1String("needs a saved palette")), qPrintable(store.error()));
    }
    void statusPreferencesRejectInvalidValues_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QVariant>("value");
        const auto order = AppearanceStore::defaults().value(QStringLiteral("statusOrder")).toList();
        auto duplicate = order;
        duplicate[1] = duplicate[0];
        auto unknown = order;
        unknown[0] = QStringLiteral("weather");
        auto wrongType = order;
        wrongType[0] = 1;
        auto missing = order;
        missing.removeLast();
        auto excess = order;
        excess.append(QStringLiteral("wifi"));
        QTest::newRow("order-type") << QStringLiteral("statusOrder") << QVariant(QStringLiteral("wifi"));
        QTest::newRow("empty-order") << QStringLiteral("statusOrder") << QVariant(QVariantList{});
        QTest::newRow("duplicate-order") << QStringLiteral("statusOrder") << QVariant(duplicate);
        QTest::newRow("unknown-order-id") << QStringLiteral("statusOrder") << QVariant(unknown);
        QTest::newRow("non-string-order-id") << QStringLiteral("statusOrder") << QVariant(wrongType);
        QTest::newRow("missing-order-id") << QStringLiteral("statusOrder") << QVariant(missing);
        QTest::newRow("extra-order-id") << QStringLiteral("statusOrder") << QVariant(excess);
        QTest::newRow("visibility-type") << QStringLiteral("statusVisibility") << QVariant(QVariantList{});
        QTest::newRow("unknown-visibility-id")
            << QStringLiteral("statusVisibility")
            << QVariant(QVariantMap{{QStringLiteral("weather"), QStringLiteral("always")}});
        QTest::newRow("empty-visibility-id")
            << QStringLiteral("statusVisibility") << QVariant(QVariantMap{{QString(), QStringLiteral("hidden")}});
        QTest::newRow("unknown-policy") << QStringLiteral("statusVisibility")
                                        << QVariant(QVariantMap{{QStringLiteral("wifi"), QStringLiteral("pinned")}});
        QTest::newRow("policy-type") << QStringLiteral("statusVisibility")
                                     << QVariant(QVariantMap{{QStringLiteral("wifi"), false}});
        QTest::newRow("low-limit") << QStringLiteral("statusLimit") << QVariant(1);
        QTest::newRow("high-limit") << QStringLiteral("statusLimit") << QVariant(7);
        QTest::newRow("fractional-limit") << QStringLiteral("statusLimit") << QVariant(3.5);
        QTest::newRow("string-limit") << QStringLiteral("statusLimit") << QVariant(QStringLiteral("4"));
        QTest::newRow("bool-limit") << QStringLiteral("statusLimit") << QVariant(true);
        QTest::newRow("nan-limit") << QStringLiteral("statusLimit")
                                   << QVariant(std::numeric_limits<double>::quiet_NaN());
        QTest::newRow("infinite-limit") << QStringLiteral("statusLimit")
                                        << QVariant(std::numeric_limits<double>::infinity());
        QTest::newRow("integer-percent") << QStringLiteral("statusBatteryPercent") << QVariant(1);
        QTest::newRow("string-percent") << QStringLiteral("statusBatteryPercent") << QVariant(QStringLiteral("false"));
        QTest::newRow("null-percent") << QStringLiteral("statusBatteryPercent") << QVariant();
    }
    void statusPreferencesRejectInvalidValues()
    {
        QFETCH(QString, key);
        QFETCH(QVariant, value);
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QVERIFY(store.setValue(QStringLiteral("statusLimit"), 5));
        const auto saved = store.values();
        QVERIFY(!store.setValue(key, value));
        QCOMPARE(store.values(), saved);
        QCOMPARE(AppearanceStore(path).values(), saved);
        QVERIFY(store.beginPreview());
        QVERIFY(!store.setValue(key, value));
        QVERIFY(!store.dirty());
        QCOMPARE(store.values(), saved);
        store.endPreview();
    }
    void colorModePreservesMaterialAndSharesPreviewTransaction()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QVERIFY(store.setValue(QStringLiteral("material"), QStringLiteral("solid")));
        QVERIFY(store.setColorMode(QStringLiteral("light"), false));
        QCOMPARE(store.values().value(QStringLiteral("material")).toString(), QStringLiteral("solid"));
        QCOMPARE(store.values().value(QStringLiteral("colorMode")).toString(), QStringLiteral("light"));
        QVERIFY(store.setColorMode(QStringLiteral("system"), true));
        QCOMPARE(store.values().value(QStringLiteral("material")).toString(), QStringLiteral("solid"));
        const auto saved = store.values();
        QVERIFY(store.beginPreview());
        QVERIFY(store.updateSystemColorScheme(false));
        QCOMPARE(store.values(), saved);
        QVERIFY(store.setColorMode(QStringLiteral("light"), false));
        QCOMPARE(AppearanceStore(path).values(), saved);
        store.endPreview();
        QCOMPARE(store.values(), saved);
        QVERIFY(store.updateSystemColorScheme(false));
        QCOMPARE(store.values().value(QStringLiteral("colorMode")).toString(), QStringLiteral("light"));
        // The material is no part of the mode, and a choice of it keeps the
        // shell with the system.
        QCOMPARE(store.values().value(QStringLiteral("material")).toString(), QStringLiteral("solid"));
        QVERIFY(store.setValue(QStringLiteral("material"), QStringLiteral("glass")));
        QVERIFY(store.values().value(QStringLiteral("followSystemColorScheme")).toBool());
        QCOMPARE(store.values().value(QStringLiteral("colorMode")).toString(), QStringLiteral("light"));
        // A choice of the mode ends that.
        QVERIFY(store.setValue(QStringLiteral("colorMode"), QStringLiteral("dark")));
        QVERIFY(!store.values().value(QStringLiteral("followSystemColorScheme")).toBool());
        QVERIFY(store.updateSystemColorScheme(false));
        QCOMPARE(store.values().value(QStringLiteral("colorMode")).toString(), QStringLiteral("dark"));
        QVERIFY(!store.setValue(QStringLiteral("material"), QStringLiteral("light")));
        QVERIFY(!store.setValue(QStringLiteral("colorMode"), QStringLiteral("system")));
        QVERIFY(!store.setValue(QStringLiteral("followSystemColorScheme"), QStringLiteral("true")));
        QVERIFY(!store.setColorMode(QStringLiteral("invalid"), false));
    }
    void trayPreferencesPersistAcrossPresetsAndPreviewRollback()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QCOMPARE(store.values().value(QStringLiteral("trayIcons")).toString(), QStringLiteral("symbolic"));
        QCOMPARE(store.values().value(QStringLiteral("trayLimit")).toInt(), 2);
        QVERIFY(!store.values().value(QStringLiteral("trayAttention")).toBool());
        QVERIFY(store.values().value(QStringLiteral("trayOrder")).toList().isEmpty());
        QVERIFY(store.values().value(QStringLiteral("trayVisibility")).toMap().isEmpty());
        const auto cloud = QStringLiteral("id:Nextcloud"),
                   fallback = QStringLiteral("fallback:música 🎵|/StatusNotifierItem");
        const QVariantMap preferences{{QStringLiteral("trayIcons"), QStringLiteral("color")},
                                      {QStringLiteral("trayLimit"), 4},
                                      {QStringLiteral("trayAttention"), true},
                                      {QStringLiteral("trayOrder"), QVariantList{fallback, cloud}},
                                      {QStringLiteral("trayVisibility"),
                                       QVariantMap{{cloud, QStringLiteral("hidden")},
                                                   {fallback, QStringLiteral("pinned")},
                                                   {QStringLiteral("id:Steam"), QStringLiteral("auto")},
                                                   {QStringLiteral("id:Discord"), QStringLiteral("overflow")}}}};
        for (auto it = preferences.cbegin(); it != preferences.cend(); ++it)
            QVERIFY(store.setValue(it.key(), it.value()));
        for (const auto& preset : {QStringLiteral("phosphor"), QStringLiteral("paper"), QStringLiteral("ember")}) {
            QVERIFY(store.applyPreset(preset));
            for (auto it = preferences.cbegin(); it != preferences.cend(); ++it)
                QCOMPARE(store.values().value(it.key()), it.value());
        }
        const auto saved = store.values();
        QCOMPARE(AppearanceStore(path).values(), saved);
        const auto exported = QUrl::fromLocalFile(dir.filePath(QStringLiteral("tray.json")));
        QVERIFY(store.exportPreset(exported));
        AppearanceStore imported(dir.filePath(QStringLiteral("imported.json")));
        QVERIFY(imported.importPreset(exported));
        QCOMPARE(imported.values(), saved);

        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("trayLimit"), 0));
        QVERIFY(store.setValue(QStringLiteral("trayVisibility"), QVariantMap{{cloud, QStringLiteral("pinned")}}));
        QCOMPARE(AppearanceStore(path).values(), saved);
        QCOMPARE(AppearanceStore::effectiveValues(path), store.values());
        store.revertPreview();
        QCOMPARE(store.values(), saved);
        QVERIFY(store.setValue(QStringLiteral("trayOrder"), QVariantList{}));
        store.endPreview();
        QCOMPARE(store.values(), saved);
        QCOMPARE(AppearanceStore(path).values(), saved);
    }
    void trayPreferencesRejectInvalidValues_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QVariant>("value");
        QTest::newRow("unknown-icons") << QStringLiteral("trayIcons") << QVariant(QStringLiteral("full-color"));
        QTest::newRow("icons-type") << QStringLiteral("trayIcons") << QVariant(1);
        QTest::newRow("attention-type") << QStringLiteral("trayAttention") << QVariant(QStringLiteral("true"));
        QTest::newRow("negative-limit") << QStringLiteral("trayLimit") << QVariant(-1);
        QTest::newRow("large-limit") << QStringLiteral("trayLimit") << QVariant(5);
        QTest::newRow("fractional-limit") << QStringLiteral("trayLimit") << QVariant(2.5);
        QTest::newRow("text-limit") << QStringLiteral("trayLimit") << QVariant(QStringLiteral("2"));
        QTest::newRow("bool-limit") << QStringLiteral("trayLimit") << QVariant(true);
        QTest::newRow("nan-limit") << QStringLiteral("trayLimit") << QVariant(std::numeric_limits<double>::quiet_NaN());
        QTest::newRow("infinite-limit") << QStringLiteral("trayLimit")
                                        << QVariant(std::numeric_limits<double>::infinity());
        QTest::newRow("order-type") << QStringLiteral("trayOrder") << QVariant(QStringLiteral("id:app"));
        QTest::newRow("order-entry-type") << QStringLiteral("trayOrder") << QVariant(QVariantList{1});
        QTest::newRow("duplicate-order") << QStringLiteral("trayOrder")
                                         << QVariant(QVariantList{QStringLiteral("id:app"), QStringLiteral("id:app")});
        QTest::newRow("empty-order-key") << QStringLiteral("trayOrder") << QVariant(QVariantList{QString()});
        QTest::newRow("control-order-key")
            << QStringLiteral("trayOrder") << QVariant(QVariantList{QStringLiteral("id:bad\napp")});
        QTest::newRow("long-order-key") << QStringLiteral("trayOrder") << QVariant(QVariantList{QString(513, u'a')});
        QTest::newRow("visibility-type") << QStringLiteral("trayVisibility") << QVariant(QVariantList{});
        QTest::newRow("policy-type") << QStringLiteral("trayVisibility")
                                     << QVariant(QVariantMap{{QStringLiteral("id:app"), true}});
        QTest::newRow("unknown-policy") << QStringLiteral("trayVisibility")
                                        << QVariant(QVariantMap{{QStringLiteral("id:app"), QStringLiteral("never")}});
        QTest::newRow("empty-policy-key")
            << QStringLiteral("trayVisibility") << QVariant(QVariantMap{{QString(), QStringLiteral("hidden")}});
        QTest::newRow("control-policy-key")
            << QStringLiteral("trayVisibility")
            << QVariant(QVariantMap{{QStringLiteral("id:bad\tapp"), QStringLiteral("hidden")}});
        QTest::newRow("long-policy-key") << QStringLiteral("trayVisibility")
                                         << QVariant(QVariantMap{{QString(513, u'a'), QStringLiteral("hidden")}});
    }
    void trayPreferencesRejectInvalidValues()
    {
        QFETCH(QString, key);
        QFETCH(QVariant, value);
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QVERIFY(store.setValue(QStringLiteral("trayLimit"), 1));
        const auto before = store.values();
        QVERIFY(!store.setValue(key, value));
        QCOMPARE(store.values(), before);
        QCOMPARE(AppearanceStore(path).values(), before);
    }
    void trayPreferenceBoundsCountUniqueApps()
    {
        QVariantMap result;
        QVERIFY(AppearanceStore::validate({{QStringLiteral("trayLimit"), 0.0}}, result));
        QVERIFY(AppearanceStore::validate({{QStringLiteral("trayLimit"), qlonglong(4)}}, result));
        const auto longest = QString(512, u'a');
        QVERIFY(AppearanceStore::validate(
            {{QStringLiteral("trayOrder"), QVariantList{longest}},
             {QStringLiteral("trayVisibility"), QVariantMap{{longest, QStringLiteral("hidden")}}}},
            result));
        QVariantList order;
        QVariantMap visibility;
        for (int i = 0; i < 256; ++i) {
            const auto key = QStringLiteral("id:app-%1").arg(i);
            order.append(key);
            visibility[key] = QStringLiteral("auto");
        }
        QVERIFY(AppearanceStore::validate(
            {{QStringLiteral("trayOrder"), order}, {QStringLiteral("trayVisibility"), visibility}}, result));
        const auto extra = QStringLiteral("id:another-app");
        QVERIFY(!AppearanceStore::validate(
            {{QStringLiteral("trayOrder"), order},
             {QStringLiteral("trayVisibility"), QVariantMap{{extra, QStringLiteral("hidden")}}}},
            result));
        order.append(extra);
        visibility[extra] = QStringLiteral("hidden");
        QVERIFY(!AppearanceStore::validate({{QStringLiteral("trayOrder"), order}}, result));
        QVERIFY(!AppearanceStore::validate({{QStringLiteral("trayVisibility"), visibility}}, result));
    }
    // The system numbers of the bar are one value, and the bar has the distances
    // of the shell body of Phosphor.Design.
    void theBarIsQuietByDefault()
    {
        const auto defaults = AppearanceStore::defaults();
        QCOMPARE(defaults.value(QStringLiteral("statsStyle")).toString(), QStringLiteral("numbers"));
        QCOMPARE(defaults.value(QStringLiteral("statsMetrics")).toList(), QVariantList{QStringLiteral("cpu")});
        QCOMPARE(defaults.value(QStringLiteral("barInset")).toInt(), 12);
    }
    // The bar always draws bars, so bars are also the default of the media panel.
    void theVisualizerIsBarsByDefault()
    {
        QCOMPARE(AppearanceStore::defaults().value(QStringLiteral("visualizer")).toString(), QStringLiteral("bars"));
    }
    void statsPreferencesValidateAndPersist()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        const QVariantList metrics{QStringLiteral("memory"), QStringLiteral("network")};
        QVERIFY(store.setValue(QStringLiteral("statsMetrics"), metrics));
        QVERIFY(store.setValue(QStringLiteral("statsStyle"), QStringLiteral("meters")));
        QVERIFY(store.setValue(QStringLiteral("statsMemoryUnit"), QStringLiteral("used")));
        QVERIFY(store.setValue(QStringLiteral("statsInterval"), 5));
        const auto valid = store.values();
        for (const auto& invalid : QList<QVariantList>{
                 {},
                 {QStringLiteral("cpu"), QStringLiteral("cpu")},
                 {QStringLiteral("invalid")},
                 {QStringLiteral("cpu"), QStringLiteral("gpu"), QStringLiteral("memory"), QStringLiteral("network")}}) {
            QVERIFY(!store.setValue(QStringLiteral("statsMetrics"), invalid));
        }
        QVERIFY(!store.setValue(QStringLiteral("statsStyle"), QStringLiteral("invalid")));
        QVERIFY(!store.setValue(QStringLiteral("statsMemoryUnit"), QStringLiteral("invalid")));
        QVERIFY(!store.setValue(QStringLiteral("statsInterval"), 0));
        QVERIFY(!store.setValue(QStringLiteral("statsInterval"), 11));
        QVERIFY(!store.setValue(QStringLiteral("statsInterval"), 2.5));
        QVERIFY(!store.setValue(QStringLiteral("statsInterval"), QStringLiteral("2")));
        QCOMPARE(store.values(), valid);
        QCOMPARE(AppearanceStore(path).values(), valid);
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("statsStyle"), QStringLiteral("numbers")));
        QCOMPARE(AppearanceStore(path).values(), valid);
        store.endPreview();
        QCOMPARE(store.values(), valid);
        QVERIFY(store.applyPreset(QStringLiteral("ember")));
        for (const auto& key : {QStringLiteral("statsMetrics"), QStringLiteral("statsStyle"),
                                QStringLiteral("statsMemoryUnit"), QStringLiteral("statsInterval")})
            QCOMPARE(store.values().value(key), valid.value(key));
    }
    void decorationPreviewIsOwnedAndNeverReplacesSavedSettings()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QVERIFY(store.applyPreset(QStringLiteral("phosphor")));
        const auto saved = store.values();
        QVERIFY(store.beginPreview());
        QVERIFY(store.applyPreset(QStringLiteral("ember")));
        bool active = false;
        QCOMPARE(AppearanceStore::effectiveValues(path, &active), store.values());
        QVERIFY(active);
        QCOMPARE(AppearanceStore(path).values(), saved);
        AppearanceStore competing(path);
        QVERIFY(!competing.beginPreview());
        store.revertPreview();
        QCOMPARE(AppearanceStore::effectiveValues(path), saved);
        QVERIFY(store.applyPreset(QStringLiteral("paper")));
        QVERIFY(store.applyPreview());
        const auto applied = store.values();
        QVERIFY(store.applyPreset(QStringLiteral("ember")));
        store.endPreview();
        QCOMPARE(AppearanceStore::effectiveValues(path, &active), applied);
        QVERIFY(!active);
        QVERIFY(!QFileInfo::exists(path + QStringLiteral(".preview")));
        // An orphan draft, left by a crashed producer, must never win on startup.
        QVERIFY(QFile::copy(path, path + QStringLiteral(".preview")));
        QVERIFY(store.applyPreset(QStringLiteral("phosphor")));
        QCOMPARE(AppearanceStore::effectiveValues(path, &active), store.values());
        QVERIFY(!active);
    }
    // matchesSaved() is what a reader uses that must show only what is
    // saved: every key counts, and outside a preview it is always true.
    void matchesSavedComparesEveryKeyOfThePreview()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QVERIFY(store.matchesSaved());
        QVERIFY(store.setValue(QStringLiteral("textScale"), 110));
        QVERIFY(store.matchesSaved());
        QVERIFY(store.beginPreview());
        QVERIFY(store.matchesSaved());
        QVERIFY(store.setValue(QStringLiteral("textScale"), 105));
        QVERIFY(!store.matchesSaved());
        QVERIFY(store.applyPreview());
        QVERIFY(store.matchesSaved());
        QVERIFY(store.setValue(QStringLiteral("textScale"), 100));
        QVERIFY(!store.matchesSaved());
        store.revertPreview();
        QVERIFY(store.matchesSaved());
        // A value that the app derives is no change of the user, but it is
        // not saved either.
        QVERIFY(store.setValue(
            QStringLiteral("wallpaperTraits"),
            QVariantMap{{QStringLiteral("path"), QStringLiteral("/w/a.png")}, {QStringLiteral("luminance"), 0.25}}));
        QVERIFY(!store.dirty());
        QVERIFY(!store.matchesSaved());
        QVERIFY(store.setValue(QStringLiteral("textScale"), 95));
        store.endPreview();
        QVERIFY(store.matchesSaved());
    }
    void previewIsOneAtomicLook()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QVERIFY(store.applyPreset(QStringLiteral("phosphor")));
        const auto original = store.values();
        const auto image = dir.filePath(QStringLiteral("wallpaper.png"));
        QImage sample(16, 16, QImage::Format_RGB32);
        sample.fill(Qt::green);
        QVERIFY(sample.save(image));
        store.beginPreview();
        QVERIFY(store.applyPreset(QStringLiteral("paper")));
        QVERIFY(store.setWallpaper(image, QStringLiteral("DP-1"), QStringLiteral("fit")));
        QVERIFY(store.dirty());
        AppearanceStore during(path);
        QCOMPARE(during.values(), original);
        store.beginPreview(); // reload/open does not replace the original snapshot
        store.revertPreview();
        QCOMPARE(store.values(), original);
        QVERIFY(!store.dirty());
        QVERIFY(store.setWallpaper(image, QString(), QStringLiteral("fill")));
        QVERIFY(store.setValue(QStringLiteral("textScale"), 110));
        QVERIFY(store.applyPreview());
        const auto applied = store.values();
        QVERIFY(!store.dirty());
        QVERIFY(store.setValue(QStringLiteral("barInset"), 24));
        store.endPreview();
        QCOMPARE(store.values(), applied);
        QVERIFY(!store.editing());
        AppearanceStore restored(path);
        QCOMPARE(restored.values(), applied);
    }
    void failedApplyRetainsEditableDraft()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.path());
        const auto original = store.values();
        store.beginPreview();
        QVERIFY(store.applyPreset(QStringLiteral("ember")));
        QVERIFY(!store.applyPreview());
        QVERIFY(store.dirty());
        QVERIFY(!store.error().isEmpty());
        store.endPreview();
        QCOMPARE(store.values(), original);
    }
    void wallpaperPaletteChangesEveryRoleAndKeepsContrast()
    {
        const auto luminance = [](const QColor& color) {
            const auto c = [](double v) {
                return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
            };
            return .2126 * c(color.redF()) + .7152 * c(color.greenF()) + .0722 * c(color.blueF());
        };
        for (const auto& mode : {QStringLiteral("dark"), QStringLiteral("light")}) {
            auto values = AppearanceStore::defaults();
            values[QStringLiteral("palette")] = QStringLiteral("wallpaper");
            values[QStringLiteral("colorMode")] = mode;
            const auto purple = PhosphorTheme::ShellPalette::fromSettings(values);
            for (const auto& seed : {QStringLiteral("#9bb897"), QStringLiteral("#d3906c"), QStringLiteral("#000000"),
                                     QStringLiteral("#ffffff"), QStringLiteral("#00ff00")}) {
                values[QStringLiteral("wallpaperColors")] = QVariantList{seed, seed, seed, seed};
                const auto palette = PhosphorTheme::ShellPalette::fromSettings(values);
                QVERIFY(palette.surface != purple.surface);
                QVERIFY(palette.card != purple.card);
                QVERIFY(palette.recess != purple.recess);
                for (const auto& foreground : QList<QColor>{palette.text, palette.muted} + palette.stops) {
                    for (const auto& background : {palette.surface, palette.card, palette.recess}) {
                        const auto a = luminance(foreground), b = luminance(background);
                        QVERIFY((std::max(a, b) + .05) / (std::min(a, b) + .05) >= 4.49);
                    }
                }
            }
        }
    }
    void newSettingsRejectMalformedImports()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QVERIFY(!store.setValue(QStringLiteral("accentIndex"), 2));
        QVERIFY(!store.setValue(QStringLiteral("focusStop"), 4));
        QVERIFY(!store.setValue(QStringLiteral("focusStop"), -2));
        QVERIFY(store.setValue(QStringLiteral("focusStop"), -1));
        QVERIFY(store.setValue(QStringLiteral("focusStop"), 3));
        QVERIFY(!store.setValue(QStringLiteral("textScale"), 400));
        QVERIFY(!store.setValue(QStringLiteral("wallpaperColors"), QVariantList{QStringLiteral("invalid")}));
        QVERIFY(!store.setValue(QStringLiteral("wallpapers"),
                                QVariantMap{{QStringLiteral("DP-1"),
                                             QVariantMap{{QStringLiteral("path"), QStringLiteral("relative.png")},
                                                         {QStringLiteral("fit"), QStringLiteral("fill")}}}}));
        QVariantMap oversized;
        for (int i = 0; i < 32; ++i)
            oversized[QString::number(i)] = QVariantMap{{QStringLiteral("path"), QString(u'/' + QString(4000, u'a'))},
                                                        {QStringLiteral("fit"), QStringLiteral("fill")}};
        QVERIFY(!store.setValue(QStringLiteral("wallpapers"), oversized));
        const QString paddedColor = QString(20000, u' ') + QStringLiteral("red");
        QVERIFY(!store.setValue(QStringLiteral("wallpaperColors"),
                                QVariantList{paddedColor, paddedColor, paddedColor, paddedColor}));
    }

    // accentIndex (the accent stop, default 1) became focusStop (the focus
    // stop, default -1: follow the theme). The old default keeps its look: the
    // accent is the primary role, which is stop 1 of a built-in palette.
    void upgradeMovesTheAccentChoiceToTheFocusChoice_data()
    {
        QTest::addColumn<QVariant>("accentIndex");
        QTest::addColumn<int>("focusStop");
        QTest::newRow("default") << QVariant(1) << -1;
        QTest::newRow("first stop") << QVariant(0) << 0;
        QTest::newRow("third stop") << QVariant(2) << 2;
        QTest::newRow("fourth stop") << QVariant(3) << 3;
        QTest::newRow("out of range") << QVariant(7) << -1;
        QTest::newRow("not a number") << QVariant(QStringLiteral("cyan")) << -1;
        QTest::newRow("not whole") << QVariant(2.5) << -1;
        QTest::newRow("wraps an int") << QVariant(qlonglong(4294967298LL)) << -1;
        QTest::newRow("too large") << QVariant(1e20) << -1;
        QTest::newRow("negative") << QVariant(-2) << -1;
    }
    void upgradeMovesTheAccentChoiceToTheFocusChoice()
    {
        QFETCH(QVariant, accentIndex);
        QFETCH(int, focusStop);
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            const QJsonObject settings{{QStringLiteral("accentIndex"), QJsonValue::fromVariant(accentIndex)},
                                       {QStringLiteral("radius"), 20}};
            file.write(
                QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("settings"), settings}})
                    .toJson());
        }
        AppearanceStore store(path);
        QVERIFY2(store.error().isEmpty(), qPrintable(store.error()));
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 20);
        QCOMPARE(store.values().value(QStringLiteral("focusStop")).toInt(), focusStop);
        QVERIFY(!store.values().contains(QStringLiteral("accentIndex")));
        // A preset that an earlier version exported upgrades the same way.
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QVERIFY(store.importPreset(QUrl::fromLocalFile(path)));
        QCOMPARE(store.values().value(QStringLiteral("focusStop")).toInt(), focusStop);
        // A file that has both keys keeps its focusStop.
        QVariantMap both{{QStringLiteral("accentIndex"), 2}, {QStringLiteral("focusStop"), 0}};
        QCOMPARE(AppearanceStore::upgrade(both), (QVariantMap{{QStringLiteral("focusStop"), 0}}));
        // The accent of the default look is the blue of the brand.
        QCOMPARE(PhosphorTheme::ShellPalette::fromSettings(AppearanceStore::defaults()).accent,
                 QColor(QStringLiteral("#3b82f6")));
    }
    // The wallpaper palette is the palette that matugen made, with the tint of
    // the setting on its grounds and a spectrum of its own roles.
    void wallpaperPaletteUsesTheRolesOfMatugen()
    {
        const QVariantMap dark{{QStringLiteral("background"), QStringLiteral("#0f1416")},
                               {QStringLiteral("surface"), QStringLiteral("#0f1416")},
                               {QStringLiteral("surface_container_low"), QStringLiteral("#171c1e")},
                               {QStringLiteral("surface_container"), QStringLiteral("#1b2022")},
                               {QStringLiteral("surface_container_high"), QStringLiteral("#252b2d")},
                               {QStringLiteral("surface_container_highest"), QStringLiteral("#303638")},
                               {QStringLiteral("on_surface"), QStringLiteral("#dee3e6")},
                               {QStringLiteral("on_surface_variant"), QStringLiteral("#bfc8cb")},
                               {QStringLiteral("outline"), QStringLiteral("#899295")},
                               {QStringLiteral("primary"), QStringLiteral("#85d2e7")},
                               {QStringLiteral("secondary"), QStringLiteral("#b2cbd3")},
                               {QStringLiteral("tertiary"), QStringLiteral("#bfc4eb")},
                               {QStringLiteral("source_color"), QStringLiteral("#28cff1")}};
        QVariantMap light = dark;
        light[QStringLiteral("surface")] = QStringLiteral("#f5fafc");
        light[QStringLiteral("background")] = QStringLiteral("#f5fafc");
        light[QStringLiteral("on_surface")] = QStringLiteral("#171d1e");
        light[QStringLiteral("primary")] = QStringLiteral("#00687a");
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QVERIFY(store.setValue(QStringLiteral("material"), QStringLiteral("solid")));
        QVERIFY(store.setValue(QStringLiteral("surfaceTint"), QStringLiteral("low")));
        const auto wallpapers = [&dir](const QString& name) {
            return QVariantMap{{QString(),
                                QVariantMap{{QStringLiteral("path"), dir.filePath(name)},
                                            {QStringLiteral("fit"), QStringLiteral("fill")}}}};
        };
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpapers(QStringLiteral("w.png"))));
        QCOMPARE(store.primaryWallpaper(), dir.filePath(QStringLiteral("w.png")));
        QSignalSpy changed(&store, &AppearanceStore::changed);
        QVERIFY(store.setValue(QStringLiteral("wallpaperPalette"),
                               QVariantMap{{QStringLiteral("dark"), dark},
                                           {QStringLiteral("light"), light},
                                           {QStringLiteral("path"), dir.filePath(QStringLiteral("w.png"))},
                                           {QStringLiteral("scheme"), QStringLiteral("auto")},
                                           {QStringLiteral("type"), QStringLiteral("tonal-spot")}}));
        QCOMPARE(changed.count(), 1);
        const auto roles = store.roles();
        QCOMPARE(roles.value(QStringLiteral("surface_container")).value<QColor>(), QColor(QStringLiteral("#1b2022")));
        QCOMPARE(roles.value(QStringLiteral("brand_stop_0")).value<QColor>(), QColor(QStringLiteral("#85d2e7")));
        QCOMPARE(roles.value(QStringLiteral("brand_stop_3")).value<QColor>(), QColor(QStringLiteral("#28cff1")));
        auto palette = PhosphorTheme::ShellPalette::fromSettings(store.values());
        // In the dark mode the surface is one step lighter than its name.
        QCOMPARE(palette.surface, QColor(QStringLiteral("#252b2d")));
        QCOMPARE(palette.card, QColor(QStringLiteral("#303638")));
        QCOMPARE(palette.recess, QColor(QStringLiteral("#171c1e")));
        QCOMPARE(palette.accent, QColor(QStringLiteral("#85d2e7")));
        QCOMPARE(store.palette(), palette.toVariant());

        // The tint changes the grounds only, at the same tone, toward the
        // hue of the key color.
        QVERIFY(store.setValue(QStringLiteral("surfaceTint"), QStringLiteral("high")));
        const QColor tinted = store.roles().value(QStringLiteral("surface_container")).value<QColor>();
        QCOMPARE(tinted,
                 PhosphorTheme::WallpaperScheme::tint(QColor(QStringLiteral("#1b2022")), QStringLiteral("high"),
                                                      QColor(QStringLiteral("#28cff1"))));
        QVERIFY(tinted != QColor(QStringLiteral("#1b2022")));
        QCOMPARE(store.roles().value(QStringLiteral("primary")).value<QColor>(), QColor(QStringLiteral("#85d2e7")));
        QVERIFY(store.surfaceTintApplies());
        // With the gray key color of a gray picture, the tint has no effect, and its control is off.
        const auto colored = store.values().value(QStringLiteral("wallpaperPalette")).toMap();
        auto gray = colored;
        for (const auto& mode : {QStringLiteral("dark"), QStringLiteral("light")}) {
            auto tokens = gray.value(mode).toMap();
            tokens[QStringLiteral("source_color")] = QStringLiteral("#808080");
            gray[mode] = tokens;
        }
        QVERIFY(store.setValue(QStringLiteral("wallpaperPalette"), gray));
        QVERIFY(!store.surfaceTintApplies());
        QCOMPARE(store.roles().value(QStringLiteral("surface_container")).value<QColor>(),
                 QColor(QStringLiteral("#1b2022")));
        QVERIFY(store.setValue(QStringLiteral("wallpaperPalette"), colored));
        // A neutral scheme keeps its gray grounds.
        auto neutral = store.values().value(QStringLiteral("wallpaperPalette")).toMap();
        neutral[QStringLiteral("type")] = QStringLiteral("neutral");
        QVERIFY(store.setValue(QStringLiteral("wallpaperPalette"), neutral));
        QCOMPARE(store.roles().value(QStringLiteral("surface_container")).value<QColor>(),
                 QColor(QStringLiteral("#1b2022")));
        // Its key color is a gray of the same tone. For a gray picture,
        // matugen gives its fallback blue, a color that the picture does not
        // have.
        for (const char* name : {"source_color", "brand_stop_3"}) {
            const QColor key = store.roles().value(QString::fromLatin1(name)).value<QColor>();
            QVERIFY2(key.isValid() && key.hsvSaturationF() < 0.02f, qPrintable(key.name()));
        }
        QVERIFY(PhosphorTheme::ShellPalette::fromSettings(store.values()).stops[3].hsvSaturationF() < 0.02f);

        // The roles count only for the wallpaper and the scheme setting that
        // made them: for another wallpaper (a new one while matugen runs, or
        // one that it cannot read), the shell uses the ramp.
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpapers(QStringLiteral("other.png"))));
        QVERIFY(store.roles().value(QStringLiteral("surface_container")).value<QColor>()
                != QColor(QStringLiteral("#1b2022")));
        QVERIFY(store.roles().value(QStringLiteral("primary")).value<QColor>() != QColor(QStringLiteral("#85d2e7")));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpapers(QStringLiteral("w.png"))));
        QCOMPARE(store.roles().value(QStringLiteral("primary")).value<QColor>(), QColor(QStringLiteral("#85d2e7")));
        QVERIFY(store.setValue(QStringLiteral("wallpaperScheme"), QStringLiteral("vibrant")));
        QVERIFY(store.roles().value(QStringLiteral("primary")).value<QColor>() != QColor(QStringLiteral("#85d2e7")));
        QVERIFY(store.setValue(QStringLiteral("wallpaperScheme"), QStringLiteral("auto")));

        // The light mode reads the light roles.
        QVERIFY(!store.light());
        QCOMPARE(store.roles().value(QStringLiteral("dark")), QVariant(true));
        QVERIFY(store.setValue(QStringLiteral("colorMode"), QStringLiteral("light")));
        QVERIFY(store.light());
        QCOMPARE(store.roles().value(QStringLiteral("dark")), QVariant(false));
        QCOMPARE(store.roles().value(QStringLiteral("primary")).value<QColor>(), QColor(QStringLiteral("#00687a")));

        // Without matugen roles, the wallpaper palette is the ramp of the
        // wallpaper colors, without the tint of the setting.
        QVERIFY(store.setValue(QStringLiteral("wallpaperPalette"), QVariantMap{}));
        const auto ramp = store.roles();
        QVERIFY(store.setValue(QStringLiteral("surfaceTint"), QStringLiteral("off")));
        QCOMPARE(store.roles(), ramp);
    }
    // A bad value in the file (a hand edit, or a cache of another version)
    // costs only that value. matugen's own spelling of a type counts.
    void aBadValueInTheFileCostsOnlyThatValue()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const QVariantMap tokens{{QStringLiteral("primary"), QStringLiteral("#85d2e7")}};
        const QJsonObject settings{
            {QStringLiteral("radius"), 20},
            {QStringLiteral("edge"), QStringLiteral("bottom")},
            {QStringLiteral("wallpaperScheme"), QStringLiteral("scheme-Tonal-Spot")},
            {QStringLiteral("surfaceTint"), QStringLiteral("Medium")},
            {QStringLiteral("focusStop"), 4},
            {QStringLiteral("wallpaperPalette"),
             QJsonObject::fromVariantMap({{QStringLiteral("dark"), tokens},
                                          {QStringLiteral("light"), tokens},
                                          {QStringLiteral("path"), QStringLiteral("/w/a.png")},
                                          {QStringLiteral("scheme"), QStringLiteral("auto")},
                                          {QStringLiteral("type"), QStringLiteral("vibrant")},
                                          {QStringLiteral("extra"), 1}})},
        };
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(
                QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("settings"), settings}})
                    .toJson());
        }
        AppearanceStore store(path);
        QVERIFY2(store.error().isEmpty(), qPrintable(store.error()));
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 20);
        QCOMPARE(store.values().value(QStringLiteral("edge")).toString(), QStringLiteral("bottom"));
        QCOMPARE(store.values().value(QStringLiteral("wallpaperScheme")).toString(), QStringLiteral("tonal-spot"));
        QCOMPARE(store.values().value(QStringLiteral("surfaceTint")).toString(), QStringLiteral("medium"));
        QCOMPARE(store.values().value(QStringLiteral("focusStop")).toInt(), -1);
        QCOMPARE(store.values().value(QStringLiteral("wallpaperPalette")).toMap(), QVariantMap{});
        // A library palette is checked with its name and tokens.
        const QJsonObject library{
            {QStringLiteral("palette"), QStringLiteral("library")},
            {QStringLiteral("libraryPaletteName"), QStringLiteral("Mine")},
            {QStringLiteral("libraryPalette"),
             QJsonObject{{QStringLiteral("surface"), QStringLiteral("#101010")},
                         {QStringLiteral("primary"), QStringLiteral("#ff6633")}}},
            {QStringLiteral("radius"), 99},
        };
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("settings"), library}})
                           .toJson());
        }
        AppearanceStore withLibrary(path);
        QCOMPARE(withLibrary.values().value(QStringLiteral("palette")).toString(), QStringLiteral("library"));
        // A library palette has no mode: its background decides it.
        QCOMPARE(withLibrary.roles().value(QStringLiteral("dark")), QVariant(true));
        QVERIFY(!withLibrary.light());
        QCOMPARE(withLibrary.values().value(QStringLiteral("radius")),
                 AppearanceStore::defaults().value(QStringLiteral("radius")));
    }
    // A file that is not a settings document stays as it is: a write would
    // put the defaults over every choice of the user.
    void anUnreadableFileIsNotOverwritten()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const QByteArray broken = "{\"version\":1,\"settings\":{\"radius\":20,";
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(broken);
        }
        AppearanceStore store(path);
        QVERIFY(!store.error().isEmpty());
        QVERIFY(!store.setValue(QStringLiteral("radius"), 12));
        QVERIFY(!store.applyPreset(QStringLiteral("phosphor")));
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), broken);
        }
        // When the user removes the file, the store writes again.
        QVERIFY(QFile::remove(path));
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QCOMPARE(AppearanceStore(path).values().value(QStringLiteral("radius")).toInt(), 12);
    }
    // The user fixes the file while the store runs. Each change loads the
    // fixed file first and builds on it, also a change to a default value
    // and a change of a value with parts (the wallpapers, the bar layout).
    void aFixedFileKeepsItsValuesAndTheChange_data()
    {
        QTest::addColumn<QString>("change");
        for (const char* change :
             {"setValue", "setColorMode", "applyPreset", "resetBarLayout", "setWallpaper", "moveWidget",
              "updateSystemColorScheme", "setLibraryPalette", "setValues", "importPreset"})
            QTest::newRow(change) << QString::fromLatin1(change);
    }
    void aFixedFileKeepsItsValuesAndTheChange()
    {
        QFETCH(QString, change);
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const auto image = dir.filePath(QStringLiteral("w.png"));
        QImage sample(8, 8, QImage::Format_RGB32);
        sample.fill(Qt::green);
        QVERIFY(sample.save(image));
        const auto write = [&path](const QByteArray& bytes) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(bytes);
        };
        write("{\"version\":1,\"settings\":{\"radius\":20,");
        AppearanceStore store(path);
        QVERIFY(store.error().contains(path));
        QVERIFY(!store.setValue(QStringLiteral("gap"), 10));
        // The fixed file has values that are not the defaults: a light
        // mode as an earlier version saved it, the system mode, a wallpaper of DP-1 and a bar layout.
        auto layout = AppearanceStore::defaults().value(QStringLiteral("barLayout")).toMap();
        auto left = layout.value(QStringLiteral("left")).toList();
        left.removeFirst();
        layout[QStringLiteral("left")] = left;
        const QVariantMap fixed{
            {QStringLiteral("radius"), 20},
            {QStringLiteral("material"), QStringLiteral("light")},
            {QStringLiteral("followSystemColorScheme"), true},
            {QStringLiteral("wallpapers"),
             QVariantMap{
                 {QStringLiteral("DP-1"),
                  QVariantMap{{QStringLiteral("path"), image}, {QStringLiteral("fit"), QStringLiteral("fit")}}}}},
            {QStringLiteral("barLayout"), layout},
        };
        write(QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                        {QStringLiteral("settings"), QJsonObject::fromVariantMap(fixed)}})
                  .toJson());
        bool done = false;
        if (change == QLatin1String("setValue"))
            done = store.setValue(QStringLiteral("colorMode"), QStringLiteral("dark"));
        else if (change == QLatin1String("setColorMode"))
            done = store.setColorMode(QStringLiteral("dark"), false);
        else if (change == QLatin1String("applyPreset"))
            done = store.applyPreset(QStringLiteral("phosphor"));
        else if (change == QLatin1String("resetBarLayout"))
            done = store.resetBarLayout();
        else if (change == QLatin1String("setWallpaper"))
            done = store.setWallpaper(image, QStringLiteral("DP-2"), QStringLiteral("fill"));
        else if (change == QLatin1String("moveWidget"))
            done = store.moveWidget(QStringLiteral("clock"), QStringLiteral("right"), 0);
        else if (change == QLatin1String("updateSystemColorScheme"))
            done = store.updateSystemColorScheme(true);
        else if (change == QLatin1String("setLibraryPalette"))
            done = store.setLibraryPalette(QStringLiteral("Mine"),
                                           {{QStringLiteral("surface"), QStringLiteral("#101010")},
                                            {QStringLiteral("primary"), QStringLiteral("#ff6633")}});
        else if (change == QLatin1String("setValues")) {
            // A full map from before the read does not put the defaults back:
            // only its change counts.
            auto stale = store.values();
            stale[QStringLiteral("gap")] = 10;
            done = store.setValues(stale);
        } else if (change == QLatin1String("importPreset")) {
            const auto preset = dir.filePath(QStringLiteral("look.json"));
            writeFile(preset, R"({"version":1,"settings":{"radius":16,"material":"glass"}})");
            done = store.importPreset(QUrl::fromLocalFile(preset));
        }
        QVERIFY2(done, qPrintable(store.error()));
        const auto saved = AppearanceStore(path).values();
        QCOMPARE(store.values(), saved);
        const auto value = [&saved](const char* key) {
            return saved.value(QString::fromLatin1(key));
        };
        if (change != QLatin1String("applyPreset") && change != QLatin1String("importPreset"))
            QCOMPARE(value("radius").toInt(), 20);
        if (change == QLatin1String("setValue")) {
            QCOMPARE(value("colorMode").toString(), QStringLiteral("dark"));
            QCOMPARE(value("followSystemColorScheme").toBool(), false);
        } else if (change == QLatin1String("setColorMode")) {
            QCOMPARE(value("colorMode").toString(), QStringLiteral("dark"));
            QCOMPARE(value("followSystemColorScheme").toBool(), false);
        } else if (change == QLatin1String("applyPreset")) {
            // The Phosphor look has 18 px corners.
            QCOMPARE(value("radius").toInt(), 18);
            QCOMPARE(value("colorMode").toString(), QStringLiteral("dark"));
        } else if (change == QLatin1String("resetBarLayout")) {
            QCOMPARE(value("barLayout"), AppearanceStore::defaults().value(QStringLiteral("barLayout")));
            QCOMPARE(value("colorMode").toString(), QStringLiteral("light"));
        } else if (change == QLatin1String("setWallpaper")) {
            const auto wallpapers = value("wallpapers").toMap();
            QCOMPARE(wallpapers.size(), 2);
            QCOMPARE(wallpapers.value(QStringLiteral("DP-1")).toMap().value(QStringLiteral("fit")).toString(),
                     QStringLiteral("fit"));
        } else if (change == QLatin1String("moveWidget")) {
            const auto left = value("barLayout").toMap().value(QStringLiteral("left")).toList();
            QCOMPARE(left.size(), layout.value(QStringLiteral("left")).toList().size());
        } else if (change == QLatin1String("updateSystemColorScheme")) {
            QCOMPARE(value("colorMode").toString(), QStringLiteral("dark"));
            QCOMPARE(value("followSystemColorScheme").toBool(), true);
        } else if (change == QLatin1String("setLibraryPalette")) {
            QCOMPARE(value("palette").toString(), QStringLiteral("library"));
            QCOMPARE(value("wallpapers").toMap().size(), 1);
        } else if (change == QLatin1String("setValues")) {
            QCOMPARE(value("gap").toInt(), 10);
            QCOMPARE(value("colorMode").toString(), QStringLiteral("light"));
            QCOMPARE(value("wallpapers").toMap().size(), 1);
        } else if (change == QLatin1String("importPreset")) {
            QCOMPARE(value("radius").toInt(), 16);
            QCOMPARE(value("colorMode").toString(), QStringLiteral("dark"));
        }
    }
    // A change that fails after the file was read again does not leave the
    // defaults for the next change to write.
    void aFailedChangeAfterTheReadKeepsTheFile()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        QTemporaryDir dir;
        const auto folder = dir.filePath(QStringLiteral("config"));
        QVERIFY(QDir().mkpath(folder));
        const auto path = folder + QStringLiteral("/appearance.json");
        const auto write = [&path](const QByteArray& bytes) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(bytes);
        };
        write("{");
        AppearanceStore store(path);
        write(R"({"version":1,"settings":{"radius":20}})");
        ReadOnlyFolder locked(folder);
        QVERIFY(locked.isSet());
        QVERIFY(!store.setValue(QStringLiteral("gap"), 10));
        QCOMPARE(store.saveProblem(), AppearanceStore::SaveProblem::NoPermission);
        QVERIFY(!store.setValue(QStringLiteral("edge"), QStringLiteral("nowhere")));
        QCOMPARE(store.saveProblem(), AppearanceStore::SaveProblem::NoProblem);
        locked.restore();
        QVERIFY(store.setValue(QStringLiteral("edge"), QStringLiteral("bottom")));
        const auto saved = AppearanceStore(path).values();
        QCOMPARE(saved.value(QStringLiteral("radius")).toInt(), 20);
        QCOMPARE(saved.value(QStringLiteral("edge")).toString(), QStringLiteral("bottom"));
    }
    // The problem is that of the last change, also in a preview.
    void theProblemOfASave()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        using Problem = AppearanceStore::SaveProblem;
        QTemporaryDir dir;
        const QString folder = dir.filePath(QStringLiteral("config"));
        const QString linked = dir.filePath(QStringLiteral("linked"));
        QVERIFY(QDir().mkpath(folder) && QDir().mkpath(linked));
        const QString gap = QStringLiteral("gap");
        {
            ReadOnlyFolder locked(folder);
            QVERIFY(locked.isSet());
            AppearanceStore store(folder + QStringLiteral("/new/appearance.json"));
            QVERIFY(!store.setValue(gap, 10));
            QCOMPARE(store.saveProblem(), Problem::NoPermission);
            locked.restore();
            QVERIFY(store.setValue(gap, 10));
            QCOMPARE(store.saveProblem(), Problem::NoProblem);
        }
        // The folder of the link takes files, and that of its target does not.
        const QString path = folder + QStringLiteral("/appearance.json");
        writeFile(linked + QStringLiteral("/real.json"), R"({"version":1,"settings":{}})");
        QVERIFY(QFile::link(linked + QStringLiteral("/real.json"), path));
        AppearanceStore store(path);
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(gap, 12));
        ReadOnlyFolder locked(linked);
        QVERIFY(locked.isSet());
        QVERIFY(!store.applyPreview());
        QCOMPARE(store.saveProblem(), Problem::NoPermission);
        locked.restore();
        QVERIFY(store.applyPreview());
        QCOMPARE(store.saveProblem(), Problem::NoProblem);
        store.endPreview();
        QVERIFY(!store.applyPreview());
        QCOMPARE(store.saveProblem(), Problem::NoProblem);
    }
    // A fixed file that still has a bad value gets the same care as at load:
    // a notice and a copy of the file at the first write.
    void aFixedFileWithABadValueKeepsACopy()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const auto write = [&path](const QByteArray& bytes) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(bytes);
        };
        write("{");
        AppearanceStore store(path);
        QVERIFY(store.notice().isEmpty());
        const QByteArray fixed = R"({"version":1,"settings":{"radius":20,"surfaceTint":"loud"}})";
        write(fixed);
        QSignalSpy notice(&store, &AppearanceStore::noticeChanged);
        QVERIFY(store.setValue(QStringLiteral("gap"), 10));
        // Once for the read of the file, once for the copy.
        QCOMPARE(notice.count(), 2);
        QVERIFY2(store.notice().contains(QStringLiteral("surface tint")), qPrintable(store.notice()));
        const auto copies = QDir(dir.path()).entryList({QStringLiteral("appearance.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        QFile copy(dir.filePath(copies.first()));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), fixed);
        QCOMPARE(AppearanceStore(path).values().value(QStringLiteral("radius")).toInt(), 20);
    }
    // A preview does not start on a file that cannot be read, and it starts
    // from the file when the user fixes it.
    void aPreviewStartsFromAFixedFile()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const auto write = [&path](const QByteArray& bytes) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(bytes);
        };
        write("{");
        AppearanceStore store(path);
        QVERIFY(!store.beginPreview());
        QVERIFY(!store.editing());
        write(R"({"version":1,"settings":{"radius":22}})");
        QVERIFY(store.beginPreview());
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 22);
        store.endPreview();
    }
    // A file that exists but cannot be opened is not overwritten either.
    void aFileThatCannotBeOpenedIsNotOverwritten()
    {
        if (::geteuid() == 0)
            QSKIP("root opens a file of mode 000");
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const QByteArray bytes = R"({"version":1,"settings":{"radius":20}})";
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        }
        QVERIFY(QFile::setPermissions(path, QFileDevice::Permissions{}));
        AppearanceStore store(path);
        QVERIFY(store.error().contains(path));
        QVERIFY(!store.setValue(QStringLiteral("radius"), 12));
        QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), bytes);
    }
    // A value that takes its default is named, and the first write keeps the
    // original file as a copy, so a typo of a hand edit is not lost.
    void aCleanedLoadKeepsACopyOfTheFile()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const QByteArray bytes = R"({"version":1,"settings":{"radius":20,"edge":"botom","colour":1}})";
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        }
        AppearanceStore store(path);
        QVERIFY(store.error().isEmpty());
        QVERIFY(store.notice().contains(QStringLiteral("edge")));
        QVERIFY(store.notice().contains(QStringLiteral("colour")));
        const QDir folder(dir.path());
        const QStringList pattern{QStringLiteral("appearance.json.*.bak")};
        QVERIFY(folder.entryList(pattern).isEmpty());
        QSignalSpy notice(&store, &AppearanceStore::noticeChanged);
        QVERIFY(store.setValue(QStringLiteral("gap"), 10));
        QCOMPARE(notice.count(), 1);
        const auto copies = folder.entryList(pattern);
        QCOMPARE(copies.size(), 1);
        QVERIFY(store.notice().contains(folder.filePath(copies.first())));
        QVERIFY(store.notice().contains(QStringLiteral("colour")));
        QFile copy(folder.filePath(copies.first()));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), bytes);
        // The copy is made once.
        QVERIFY(store.setValue(QStringLiteral("gap"), 12));
        QCOMPARE(notice.count(), 1);
        QCOMPARE(folder.entryList(pattern).size(), 1);
        // Each copy has its own name, and the last three stay. A copy that
        // the user made stays.
        const QString mine = folder.filePath(QStringLiteral("appearance.json.mine.bak"));
        writeFile(mine, "mine");
        QStringList made;
        for (int i = 0; i < 4; ++i) {
            made.append(AppearanceStore::keepCopy(path, QByteArray::number(i)));
            QVERIFY(QFile::exists(made.last()));
        }
        // The three newest stay: the first copy of the loop and the copy of
        // the change are gone.
        QVERIFY(QFile::exists(mine));
        QVERIFY(!QFile::exists(folder.filePath(copies.first())));
        QVERIFY(!QFile::exists(made.at(0)));
        for (int i = 1; i < 4; ++i)
            QVERIFY2(QFile::exists(made.at(i)), qPrintable(made.at(i)));
        QCOMPARE(folder.entryList(pattern).size(), 4);
        // A copy with a later time in its name (the clock went back) does not
        // remove the new copy. The two latest names stay with it.
        QStringList later;
        for (int i = 0; i < 3; ++i) {
            later.append(folder.filePath(QStringLiteral("appearance.json.29991231-235959-999-00%1.bak").arg(i)));
            writeFile(later.last(), "later");
        }
        const QString last = AppearanceStore::keepCopy(path, "new");
        QVERIFY(QFile::exists(last));
        QVERIFY(QFile::exists(mine));
        QVERIFY(QFile::exists(later.at(2)) && QFile::exists(later.at(1)));
        QVERIFY(!QFile::exists(later.at(0)));
        for (const QString& copy : std::as_const(made))
            QVERIFY2(!QFile::exists(copy), qPrintable(copy));
        QCOMPARE(folder.entryList(pattern).size(), 4);
        // The notice clears when the user applies a look after it.
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("gap"), 14));
        QVERIFY(store.applyPreview());
        QVERIFY(store.notice().isEmpty());
        store.endPreview();
        // A cross-process reader cleans the file the same way.
        QCOMPARE(AppearanceStore::effectiveValues(path).value(QStringLiteral("gap")).toInt(), 14);
    }
    // A file name with the characters of a glob: the copies still count up
    // and the oldest go.
    void theCopiesOfAFileWithAGlobInItsNameCountAndGo()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("look[1].json"));
        QStringList made;
        for (int i = 0; i < 5; ++i) {
            made.append(AppearanceStore::keepCopy(path, QByteArray::number(i)));
            QVERIFY(QFile::exists(made.last()));
        }
        // Each copy has its own name, and the three newest stay.
        QCOMPARE(QSet<QString>(made.cbegin(), made.cend()).size(), 5);
        const QStringList left = QDir(dir.path()).entryList({QStringLiteral("*.bak")}, QDir::Files);
        QCOMPARE(left.size(), 3);
        for (int i = 2; i < 5; ++i)
            QVERIFY2(QFile::exists(made.at(i)), qPrintable(made.at(i)));
    }
    // Apply outside a preview fails with an error: it writes no file and
    // leaves the notice.
    void applyOutsideAPreviewFails()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, R"({"version":1,"settings":{"radius":20,"edge":"botom"}})");
        AppearanceStore store(path);
        const QString notice = store.notice();
        QVERIFY(!notice.isEmpty());
        QVERIFY(!store.applyPreview());
        QVERIFY(!store.error().isEmpty());
        QCOMPARE(store.notice(), notice);
        QVERIFY(QDir(dir.path()).entryList({QStringLiteral("*.bak")}, QDir::Files).isEmpty());
    }
    // The end of a preview that writes the carried values keeps the copy of
    // a cleaned load, and the notice names it at once.
    void theEndOfAPreviewThatWritesShowsTheCopy()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const QString wallpaper = dir.filePath(QStringLiteral("w.png"));
        writeFile(
            path,
            QStringLiteral(R"({"version":1,"settings":{"edge":"botom","wallpapers":{"":{"path":"%1","fit":"fill"}}}})")
                .arg(wallpaper)
                .toUtf8());
        AppearanceStore store(path);
        QSignalSpy notice(&store, &AppearanceStore::noticeChanged);
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"),
                               QVariantMap{{QStringLiteral("path"), wallpaper}, {QStringLiteral("luminance"), 0.25}}));
        store.endPreview();
        const auto copies = QDir(dir.path()).entryList({QStringLiteral("appearance.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        QCOMPARE(notice.count(), 1);
        QVERIFY2(store.notice().contains(dir.filePath(copies.first())), qPrintable(store.notice()));
    }
    // The palette and the traits that came for the saved wallpaper while a
    // preview was open stay when the preview ends or reverts.
    void theDerivedValuesOfTheSavedWallpaperStayAfterThePreview()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const QString wallpaper = dir.filePath(QStringLiteral("w.png"));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"),
                               QVariantMap{{QString(),
                                            QVariantMap{{QStringLiteral("path"), wallpaper},
                                                        {QStringLiteral("fit"), QStringLiteral("fill")}}}}));
        const QVariantMap traits{{QStringLiteral("path"), wallpaper}, {QStringLiteral("luminance"), 0.25}};
        for (const bool revert : {false, true}) {
            QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"), QVariantMap{}));
            QVERIFY(store.beginPreview());
            QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"), traits));
            if (revert)
                store.revertPreview();
            else
                store.endPreview();
            QCOMPARE(store.values().value(QStringLiteral("wallpaperTraits")).toMap(), traits);
            store.endPreview();
            // The file holds them too, so the next start does not do the
            // work again.
            const AppearanceStore next(dir.filePath(QStringLiteral("appearance.json")));
            QCOMPARE(next.values().value(QStringLiteral("wallpaperTraits")).toMap(), traits);
        }
        // Traits of another wallpaper go with the preview.
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"),
                               QVariantMap{{QStringLiteral("path"), dir.filePath(QStringLiteral("other.png"))},
                                           {QStringLiteral("luminance"), 0.5}}));
        store.endPreview();
        QCOMPARE(store.values().value(QStringLiteral("wallpaperTraits")).toMap(), traits);
    }
    // In the Appearance window the first write is an apply. The notice then
    // names the copy, and the next apply clears it.
    void theFirstApplyAfterALoadShowsTheCopy()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, R"({"version":1,"settings":{"radius":20,"edge":"botom"}})");
        AppearanceStore store(path);
        QSignalSpy notice(&store, &AppearanceStore::noticeChanged);
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("gap"), 10));
        QCOMPARE(notice.count(), 0);
        QVERIFY(store.applyPreview());
        const auto copies = QDir(dir.path()).entryList({QStringLiteral("appearance.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        QCOMPARE(notice.count(), 1);
        QVERIFY2(store.notice().contains(dir.filePath(copies.first())), qPrintable(store.notice()));
        QVERIFY(store.setValue(QStringLiteral("gap"), 12));
        QVERIFY(store.applyPreview());
        QVERIFY(store.notice().isEmpty());
        QCOMPARE(notice.count(), 2);
        store.endPreview();
    }
    // A change that the program saves in an open preview is no apply of the
    // user, so the notice of the copy stays until the user applies.
    void aChangeOfTheProgramKeepsTheNotice()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, R"({"version":1,"settings":{"radius":20,"edge":"botom"}})");
        AppearanceStore store(path);
        QVERIFY(!store.saveProgramChange());
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("gap"), 10));
        QVERIFY(store.saveProgramChange());
        QVERIFY(!store.dirty());
        // As an apply does, the first write keeps the copy and names it.
        const auto copies = QDir(dir.path()).entryList({QStringLiteral("appearance.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        const QString notice = store.notice();
        QVERIFY2(notice.contains(dir.filePath(copies.first())), qPrintable(notice));
        QVERIFY(store.setValue(QStringLiteral("gap"), 12));
        QVERIFY(store.saveProgramChange());
        QCOMPARE(store.notice(), notice);
        QCOMPARE(AppearanceStore(path).values().value(QStringLiteral("gap")).toInt(), 12);
        QCOMPARE(store.savedValues().value(QStringLiteral("gap")).toInt(), 12);
        QVERIFY(store.setValue(QStringLiteral("gap"), 14));
        QVERIFY(store.applyPreview());
        QVERIFY(store.notice().isEmpty());
        store.endPreview();
    }
    // A change of the program can clean the file before the user sees the
    // notice. The next start shows it again, until the user applies.
    void theNoticeStaysUntilTheUserApplies()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, R"({"version":1,"settings":{"radius":20,"edge":"botom","colour":1}})");
        QString notice;
        {
            AppearanceStore store(path);
            QVERIFY(store.setValue(QStringLiteral("gap"), 10));
            notice = store.notice();
            QVERIFY2(notice.contains(QStringLiteral(".bak")), qPrintable(notice));
        }
        {
            AppearanceStore store(path);
            QCOMPARE(store.notice(), notice);
            // It is about the file before, so no new copy is made.
            QVERIFY(store.setValue(QStringLiteral("gap"), 12));
            QVERIFY(store.beginPreview());
            QVERIFY(store.setValue(QStringLiteral("gap"), 14));
            QVERIFY(store.saveProgramChange());
            QCOMPARE(store.notice(), notice);
            QCOMPARE(QDir(dir.path()).entryList({QStringLiteral("appearance.json.*.bak")}).size(), 1);
        }
        {
            AppearanceStore store(path);
            QCOMPARE(store.notice(), notice);
            QVERIFY(store.beginPreview());
            QVERIFY(store.setValue(QStringLiteral("gap"), 16));
            QVERIFY(store.applyPreview());
            QVERIFY(store.notice().isEmpty());
        }
        QVERIFY2(AppearanceStore(path).notice().isEmpty(), qPrintable(AppearanceStore(path).notice()));
        QVERIFY(!QFile::exists(path + QStringLiteral(".notice")));
        // The copy is the user's to remove.
        QCOMPARE(QDir(dir.path()).entryList({QStringLiteral("appearance.json.*.bak")}).size(), 1);
    }
    // A notice must not name a copy that is gone, also when a copy comes back.
    void aRemovedCopyEndsTheNotice()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, R"({"version":1,"settings":{"radius":20,"edge":"botom"}})");
        {
            AppearanceStore store(path);
            QVERIFY(store.setValue(QStringLiteral("gap"), 10));
        }
        const auto copies = QDir(dir.path()).entryList({QStringLiteral("appearance.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        QVERIFY(!AppearanceStore(path).notice().isEmpty());
        QVERIFY(QFile::remove(dir.filePath(copies.first())));
        QVERIFY2(AppearanceStore(path).notice().isEmpty(), qPrintable(AppearanceStore(path).notice()));
        writeFile(dir.filePath(copies.first()), "{}");
        QVERIFY(AppearanceStore(path).notice().isEmpty());
    }
    // The user can remove the settings file, before the start or because it
    // cannot be read. The notice shows then too, and an apply ends it.
    void theNoticeStaysWithoutTheSettingsFile_data()
    {
        QTest::addColumn<bool>("unreadable");
        QTest::addColumn<bool>("repaired");
        QTest::newRow("gone before the start") << false << false;
        QTest::newRow("removed after a read that failed") << true << false;
        QTest::newRow("repaired after a read that failed") << true << true;
    }
    void theNoticeStaysWithoutTheSettingsFile()
    {
        QFETCH(bool, unreadable);
        QFETCH(bool, repaired);
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, R"({"version":1,"settings":{"radius":20,"edge":"botom"}})");
        QString notice;
        {
            AppearanceStore store(path);
            QVERIFY(store.setValue(QStringLiteral("gap"), 10));
            notice = store.notice();
        }
        QVERIFY(QFile::remove(path));
        if (unreadable)
            writeFile(path, "{");
        AppearanceStore store(path);
        if (unreadable) {
            QVERIFY(!store.error().isEmpty());
            QVERIFY(QFile::remove(path));
            if (repaired)
                writeFile(path, R"({"version":1,"settings":{"radius":20}})");
        }
        QVERIFY(store.beginPreview());
        QCOMPARE(store.notice(), notice);
        QVERIFY(store.setValue(QStringLiteral("gap"), 12));
        QVERIFY(store.applyPreview());
        QVERIFY(store.notice().isEmpty());
        store.endPreview();
        QVERIFY(AppearanceStore(path).notice().isEmpty());
    }
    // The notice of a file with very many unknown settings is longer than the
    // settings file can be, because control characters become escapes in it.
    void aLongNoticeComesBack()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        QByteArray settings;
        for (int i = 0; i < 1500; ++i)
            settings +=
                QByteArrayLiteral("\"\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01") + QByteArray::number(i) + "\":1,";
        writeFile(path, "{\"version\":1,\"settings\":{" + settings + "\"radius\":20}}");
        QVERIFY(QFileInfo(path).size() < 65536);
        QString notice;
        {
            AppearanceStore store(path);
            QVERIFY(store.setValue(QStringLiteral("gap"), 10));
            notice = store.notice();
        }
        QVERIFY(!notice.isEmpty());
        QVERIFY(QFileInfo(path + QStringLiteral(".notice")).size() > 65536);
        QCOMPARE(AppearanceStore(path).notice(), notice);
    }
    // A new load with values that are not valid has the word: its notice
    // takes the place of the one before.
    void aNewCleanedLoadReplacesTheKeptNotice()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, R"({"version":1,"settings":{"edge":"botom"}})");
        QVERIFY(AppearanceStore(path).setValue(QStringLiteral("gap"), 10));
        writeFile(path, R"({"version":1,"settings":{"colour":1}})");
        {
            AppearanceStore store(path);
            QVERIFY2(store.notice().contains(QStringLiteral("colour")), qPrintable(store.notice()));
            QVERIFY(!store.notice().contains(QStringLiteral("edge")));
            QVERIFY(store.setValue(QStringLiteral("gap"), 12));
        }
        const QString notice = AppearanceStore(path).notice();
        QVERIFY2(notice.contains(QStringLiteral("colour")), qPrintable(notice));
        QVERIFY(!notice.contains(QStringLiteral("edge")));
    }
    void aNoticeFileThatIsNotValidIsIgnored_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::newRow("no JSON") << QByteArray("{");
        QTest::newRow("no copy") << QByteArray(R"({"settings":["edge"]})");
        QTest::newRow("no settings") << QByteArray(R"({"copy":"appearance.json.mine.bak"})");
        QTest::newRow("a settings value of another type")
            << QByteArray(R"({"copy":"appearance.json.mine.bak","settings":[1]})");
        QTest::newRow("a path") << QByteArray(R"({"copy":"../appearance.json.mine.bak","settings":["edge"]})");
        QTest::newRow("a path with the name")
            << QByteArray(R"({"copy":"appearance.json.d/x.bak","settings":["edge"]})");
    }
    void aNoticeFileThatIsNotValidIsIgnored()
    {
        QFETCH(QByteArray, content);
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("config")));
        const auto path = dir.filePath(QStringLiteral("config/appearance.json"));
        writeFile(path, R"({"version":1,"settings":{"radius":20}})");
        writeFile(path + QStringLiteral(".mine.bak"), "{}");
        writeFile(dir.filePath(QStringLiteral("appearance.json.mine.bak")), "{}");
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("config/appearance.json.d")));
        writeFile(path + QStringLiteral(".d/x.bak"), "{}");
        writeFile(path + QStringLiteral(".notice"), content);
        AppearanceStore store(path);
        QVERIFY2(store.notice().isEmpty(), qPrintable(store.notice()));
        QVERIFY(store.error().isEmpty());
        QVERIFY(!QFile::exists(path + QStringLiteral(".notice")));
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 20);
    }
    // A handler of the notice that changes a setting builds on the change
    // that made the notice, in memory and in the file.
    void aNoticeHandlerBuildsOnTheNewValues()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, R"({"version":1,"settings":{"radius":20,"edge":"botom"}})");
        AppearanceStore store(path);
        bool handled = false;
        connect(&store, &AppearanceStore::noticeChanged, this, [&] {
            if (!std::exchange(handled, true))
                QVERIFY(store.setValue(QStringLiteral("radius"), 7));
        });
        QVERIFY(store.setValue(QStringLiteral("gap"), 10));
        QVERIFY(handled);
        for (const auto& values : {store.values(), AppearanceStore(path).values()}) {
            QCOMPARE(values.value(QStringLiteral("gap")).toInt(), 10);
            QCOMPARE(values.value(QStringLiteral("radius")).toInt(), 7);
        }
    }
    // A file that is read again sets all of its state before the first
    // signal: a handler reads the values of the file, and a change in a
    // handler does not read the file again.
    void aReadAgainSignalsAfterItsState()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, "{");
        AppearanceStore store(path);
        writeFile(path, R"({"version":1,"settings":{"radius":20,"edge":"botom","followSystemColorScheme":true}})");
        int radiusAtNotice = -1;
        connect(&store, &AppearanceStore::noticeChanged, this, [&] {
            if (radiusAtNotice < 0)
                radiusAtNotice = store.values().value(QStringLiteral("radius")).toInt();
        });
        bool handled = false;
        connect(&store, &AppearanceStore::changed, this, [&] {
            if (!std::exchange(handled, true))
                QVERIFY(store.updateSystemColorScheme(false));
        });
        g_badValueWarnings = 0;
        g_previousHandler = qInstallMessageHandler(countBadValueWarnings);
        const bool done = store.setValue(QStringLiteral("gap"), 10);
        qInstallMessageHandler(g_previousHandler);
        QVERIFY2(done, qPrintable(store.error()));
        QVERIFY(handled);
        QCOMPARE(radiusAtNotice, 20);
        QCOMPARE(g_badValueWarnings, 1);
        const auto saved = AppearanceStore(path).values();
        QCOMPARE(saved.value(QStringLiteral("radius")).toInt(), 20);
        QCOMPARE(saved.value(QStringLiteral("gap")).toInt(), 10);
        // The handler wrote on the values of the file.
        QCOMPARE(saved.value(QStringLiteral("colorMode")).toString(), QStringLiteral("light"));
    }
    // A handler of errorChanged at the read of a fixed file builds on the
    // values of the file, not on the defaults of the failed load.
    void anErrorHandlerBuildsOnTheFixedFile()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, "{");
        AppearanceStore store(path);
        QVERIFY(!store.error().isEmpty());
        writeFile(path, R"({"version":1,"settings":{"radius":20}})");
        bool handled = false;
        connect(&store, &AppearanceStore::errorChanged, this, [&] {
            if (store.error().isEmpty() && !std::exchange(handled, true))
                QVERIFY2(store.setValue(QStringLiteral("gap"), 10), qPrintable(store.error()));
        });
        QVERIFY2(store.setValue(QStringLiteral("edge"), QStringLiteral("bottom")), qPrintable(store.error()));
        QVERIFY(handled);
        const auto saved = AppearanceStore(path).values();
        QCOMPARE(saved.value(QStringLiteral("radius")).toInt(), 20);
        QCOMPARE(saved.value(QStringLiteral("gap")).toInt(), 10);
        QCOMPARE(saved.value(QStringLiteral("edge")).toString(), QStringLiteral("bottom"));
        QCOMPARE(store.values().value(QStringLiteral("gap")).toInt(), 10);
    }
    // When the copy and the save both fail, the file keeps the original
    // values, and the next save tries the copy again.
    void aCopyAndASaveThatFailTryTheCopyAgain()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        QTemporaryDir dir;
        const auto folder = dir.filePath(QStringLiteral("config"));
        QVERIFY(QDir().mkpath(folder));
        const auto path = folder + QStringLiteral("/appearance.json");
        const QByteArray bytes = R"({"version":1,"settings":{"radius":20,"edge":"botom"}})";
        writeFile(path, bytes);
        AppearanceStore store(path);
        const QStringList pattern{QStringLiteral("appearance.json.*.bak")};
        {
            ReadOnlyFolder locked(folder);
            QVERIFY(locked.isSet());
            QVERIFY(!store.setValue(QStringLiteral("gap"), 10));
            QVERIFY2(store.notice().contains(QStringLiteral("tries the copy again")), qPrintable(store.notice()));
            QVERIFY(!store.notice().contains(QStringLiteral("lost")));
        }
        QVERIFY2(store.setValue(QStringLiteral("gap"), 10), qPrintable(store.error()));
        const auto copies = QDir(folder).entryList(pattern);
        QCOMPARE(copies.size(), 1);
        QFile copy(folder + u'/' + copies.first());
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), bytes);
        QVERIFY2(store.notice().contains(folder + u'/' + copies.first()), qPrintable(store.notice()));
        QVERIFY(!store.notice().contains(QStringLiteral("could not be kept")));
    }
    // A copy that cannot be made does not stop the save. The notice says that
    // the dropped values are lost, and the next save does not try again.
    void aFailedCopyDoesNotStopTheSave()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        QTemporaryDir dir;
        // The file is a link in a read-only folder: the copy goes next to the
        // link and fails, and the save goes to the target of the link.
        const auto folder = dir.filePath(QStringLiteral("config"));
        const auto real = dir.filePath(QStringLiteral("real"));
        QVERIFY(QDir().mkpath(folder) && QDir().mkpath(real));
        const auto target = real + QStringLiteral("/appearance.json");
        writeFile(target, R"({"version":1,"settings":{"radius":20,"edge":"botom"}})");
        const auto path = folder + QStringLiteral("/appearance.json");
        QVERIFY(QFile::link(target, path));
        AppearanceStore store(path);
        QVERIFY(store.notice().contains(QStringLiteral("edge")));
        ReadOnlyFolder locked(folder);
        QVERIFY(locked.isSet());
        QSignalSpy notice(&store, &AppearanceStore::noticeChanged);
        QVERIFY2(store.setValue(QStringLiteral("gap"), 10), qPrintable(store.error()));
        QCOMPARE(notice.count(), 1);
        QVERIFY2(store.notice().contains(QStringLiteral("could not be kept")), qPrintable(store.notice()));
        QVERIFY(store.notice().contains(QStringLiteral("edge")));
        QCOMPARE(AppearanceStore(path).values().value(QStringLiteral("gap")).toInt(), 10);
        QVERIFY(QDir(folder).entryList({QStringLiteral("appearance.json.*.bak")}).isEmpty());
        QVERIFY(store.setValue(QStringLiteral("gap"), 12));
        QCOMPARE(notice.count(), 1);
    }
    // A copy that is made before a save that fails is in the notice.
    void aCopyBeforeAFailedSaveIsInTheNotice()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        QTemporaryDir dir;
        const auto folder = dir.filePath(QStringLiteral("config"));
        const auto real = dir.filePath(QStringLiteral("real"));
        QVERIFY(QDir().mkpath(folder) && QDir().mkpath(real));
        const auto target = real + QStringLiteral("/appearance.json");
        writeFile(target, R"({"version":1,"settings":{"radius":20,"edge":"botom"}})");
        const auto path = folder + QStringLiteral("/appearance.json");
        QVERIFY(QFile::link(target, path));
        AppearanceStore store(path);
        QSignalSpy notice(&store, &AppearanceStore::noticeChanged);
        {
            ReadOnlyFolder locked(real);
            QVERIFY(locked.isSet());
            QVERIFY(!store.setValue(QStringLiteral("gap"), 10));
        }
        QCOMPARE(notice.count(), 1);
        const auto copies = QDir(folder).entryList({QStringLiteral("appearance.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        QVERIFY2(store.notice().contains(folder + u'/' + copies.first()), qPrintable(store.notice()));
        // The file still has its values, so the next start has nothing to
        // tell but what that load finds. The save that works keeps the notice.
        QVERIFY(!QFile::exists(path + QStringLiteral(".notice")));
        QVERIFY2(store.setValue(QStringLiteral("gap"), 10), qPrintable(store.error()));
        QCOMPARE(AppearanceStore(path).notice(), store.notice());
    }
    // A change after the user removed a file that could not be read has
    // nothing to put over: it goes on.
    void aChangeAfterTheUnreadableFileIsRemovedGoesOn()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, "{");
        AppearanceStore store(path);
        QVERIFY(QFile::remove(path));
        auto next = store.values();
        next[QStringLiteral("gap")] = 10;
        QVERIFY2(store.setValues(next), qPrintable(store.error()));
        QCOMPARE(AppearanceStore(path).values().value(QStringLiteral("gap")).toInt(), 10);
    }
    // An export is the values of the user: not the defaults of a file that
    // cannot be read, and the values of the file when the user fixed it.
    void anExportReadsAFixedFileFirst()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        const auto out = dir.filePath(QStringLiteral("look.json"));
        writeFile(path, "{");
        AppearanceStore store(path);
        QVERIFY(!store.exportPreset(QUrl::fromLocalFile(out)));
        QVERIFY(!QFile::exists(out));
        writeFile(path, R"({"version":1,"settings":{"radius":20}})");
        QVERIFY2(store.exportPreset(QUrl::fromLocalFile(out)), qPrintable(store.error()));
        QFile file(out);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto settings = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("settings"));
        QCOMPARE(settings.toObject().value(QStringLiteral("radius")).toInt(), 20);
    }
    // A notice shows about three names. A name from a file that is long or
    // has control characters is not shown as it is.
    void aNoticeShowsSomeNamesSafely()
    {
        QCOMPARE(AppearanceStore::someNames({QStringLiteral("a"), QStringLiteral("b")}), QStringLiteral("a, b"));
        const QString five = AppearanceStore::someNames(
            {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d"), QStringLiteral("e")});
        QVERIFY2(five.startsWith(QStringLiteral("a, b, c")) && five.contains(QStringLiteral("2 more")),
                 qPrintable(five));
        const QString fifty(50, u'x');
        const QString cut = AppearanceStore::someNames({fifty});
        QCOMPARE(cut.size(), 40);
        QVERIFY(cut.endsWith(QChar(0x2026)));
        for (const QString& bad : {QString(80, u'y'), QStringLiteral("bell\u0007"), QStringLiteral("   ")}) {
            const QString shown = AppearanceStore::someNames({bad});
            QVERIFY2(shown.contains(QStringLiteral("cannot be shown")), qPrintable(shown));
        }
        // The keys of a file go through the same list.
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        // The long key sorts first, so it is one of the names that show.
        writeFile(path,
                  QStringLiteral(R"({"version":1,"settings":{"k1":1,"k2":1,"k3":1,"k4":1,"%1":1}})")
                      .arg(u'a' + QString(80, u'z'))
                      .toUtf8());
        AppearanceStore store(path);
        QVERIFY2(store.notice().contains(QStringLiteral("2 more")), qPrintable(store.notice()));
        QVERIFY2(store.notice().contains(QStringLiteral("cannot be shown")), qPrintable(store.notice()));
        QVERIFY(!store.notice().contains(QString(41, u'z')));
    }
    // The values are checked in an order that keeps the choices of the user:
    // a tray order over the limit does not cost the tray visibility, and the size limit drops a cache
    // before a wallpaper.
    void cleaningKeepsTheChoicesOfTheUser()
    {
        QVariantMap settings{{QStringLiteral("material"), QStringLiteral("glas")},
                             {QStringLiteral("colorMode"), QStringLiteral("light")}};
        QStringList dropped;
        auto clean = AppearanceStore::sanitize(settings, &dropped);
        QCOMPARE(dropped, QStringList{QStringLiteral("material")});
        QCOMPARE(clean.value(QStringLiteral("colorMode")).toString(), QStringLiteral("light"));
        QCOMPARE(clean.value(QStringLiteral("material")),
                 AppearanceStore::defaults().value(QStringLiteral("material")));

        QVariantMap visibility;
        for (int i = 0; i < 200; ++i)
            visibility.insert(QStringLiteral("app%1").arg(i), QStringLiteral("hidden"));
        QVariantList order;
        for (int i = 0; i < 100; ++i)
            order.append(QStringLiteral("other%1").arg(i));
        settings = {{QStringLiteral("trayVisibility"), visibility}, {QStringLiteral("trayOrder"), order}};
        dropped.clear();
        clean = AppearanceStore::sanitize(settings, &dropped);
        QCOMPARE(dropped, QStringList{QStringLiteral("trayOrder")});
        QCOMPARE(clean.value(QStringLiteral("trayVisibility")).toMap().size(), 200);

        // The library palette is checked before the palette that needs it,
        // whatever the order of the keys.
        settings = {{QStringLiteral("palette"), QStringLiteral("library")},
                    {QStringLiteral("libraryPaletteName"), QStringLiteral("Mine")},
                    {QStringLiteral("libraryPalette"),
                     QVariantMap{{QStringLiteral("surface"), QStringLiteral("#101010")},
                                 {QStringLiteral("primary"), QStringLiteral("#ff6633")}}},
                    {QStringLiteral("radius"), 99}};
        dropped.clear();
        clean = AppearanceStore::sanitize(settings, &dropped);
        QCOMPARE(dropped, QStringList{QStringLiteral("radius")});
        QCOMPARE(clean.value(QStringLiteral("palette")).toString(), QStringLiteral("library"));

        // Over the size limit, the cache of matugen goes and the wallpapers
        // stay, though "wallpaperPalette" sorts before "wallpapers".
        const QString longPath = u'/' + QString(4000, u'a');
        QVariantMap wallpapers;
        for (int i = 0; i < 14; ++i)
            wallpapers.insert(QStringLiteral("DP-%1").arg(i),
                              QVariantMap{{QStringLiteral("path"), QString(longPath + QString::number(i))},
                                          {QStringLiteral("fit"), QStringLiteral("fill")}});
        QVariantMap tokens;
        for (int i = 0; i < 96; ++i)
            tokens.insert(QStringLiteral("token_with_a_long_name_%1").arg(i), QStringLiteral("#123456"));
        settings = {{QStringLiteral("wallpapers"), wallpapers},
                    {QStringLiteral("wallpaperPalette"),
                     QVariantMap{{QStringLiteral("dark"), tokens},
                                 {QStringLiteral("light"), tokens},
                                 {QStringLiteral("path"), longPath},
                                 {QStringLiteral("scheme"), QStringLiteral("auto")},
                                 {QStringLiteral("type"), QStringLiteral("vibrant")}}}};
        QVariantMap ignored;
        QVERIFY(!AppearanceStore::validate(settings, ignored));
        dropped.clear();
        clean = AppearanceStore::sanitize(settings, &dropped);
        QCOMPARE(dropped, QStringList{QStringLiteral("wallpaperPalette")});
        QCOMPARE(clean.value(QStringLiteral("wallpapers")).toMap().size(), 14);
    }
    // The palette changes, and its readers compute again, only when a color
    // of it changes.
    void paletteChangesOnlyWithItsColors()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QSignalSpy palette(&store, &AppearanceStore::paletteChanged);
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QCOMPARE(palette.count(), 0);
        QVERIFY(store.setValue(QStringLiteral("colorMode"), QStringLiteral("light")));
        QCOMPARE(palette.count(), 1);
        QCOMPARE(store.palette(), PhosphorTheme::ShellPalette::fromSettings(store.values()).toVariant());
    }
    // The roles change, and the theme computes its colors again, only when a
    // color changes.
    void rolesChangeOnlyWithTheColors()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QSignalSpy roles(&store, &AppearanceStore::rolesChanged);
        QSignalSpy backdrop(&store, &AppearanceStore::backdropLuminanceChanged);
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QVERIFY(store.setValue(QStringLiteral("edge"), QStringLiteral("bottom")));
        QCOMPARE(roles.count(), 0);
        QVERIFY(store.setValue(QStringLiteral("colorMode"), QStringLiteral("light")));
        QCOMPARE(roles.count(), 1);
        QCOMPARE(store.roles(), PhosphorTheme::ShellPalette::roles(store.values()));
        QCOMPARE(backdrop.count(), 0);
    }
    // The wallpaper palette and traits that the app makes in the background
    // are not a change of the user.
    void derivedValuesDoNotMakeThePreviewDirty()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(
            QStringLiteral("wallpaperTraits"),
            QVariantMap{{QStringLiteral("path"), QStringLiteral("/w/a.png")}, {QStringLiteral("luminance"), 0.25}}));
        QVERIFY(!store.dirty());
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QVERIFY(store.dirty());
        store.endPreview();
    }
    void wallpaperSettingsRejectMalformedValues()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const QVariantMap tokens{{QStringLiteral("primary"), QStringLiteral("#85d2e7")}};
        const QVariantMap good{{QStringLiteral("dark"), tokens},
                               {QStringLiteral("light"), tokens},
                               {QStringLiteral("path"), QStringLiteral("/w/a.png")},
                               {QStringLiteral("scheme"), QStringLiteral("auto")},
                               {QStringLiteral("type"), QStringLiteral("vibrant")}};
        QVERIFY(store.setValue(QStringLiteral("wallpaperPalette"), good));
        for (const auto& [key, value] : std::initializer_list<std::pair<QString, QVariant>>{
                 {QStringLiteral("path"), QStringLiteral("relative.png")},
                 {QStringLiteral("scheme"), QStringLiteral("fidelity")},
                 {QStringLiteral("type"), QStringLiteral("auto")},
                 {QStringLiteral("dark"), QVariantMap{{QStringLiteral("primary"), QStringLiteral("not a color")}}},
                 {QStringLiteral("light"), QStringLiteral("#ffffff")},
             }) {
            QVariantMap bad = good;
            bad[key] = value;
            QVERIFY2(!store.setValue(QStringLiteral("wallpaperPalette"), bad), qPrintable(key));
        }
        QVariantMap missing = good;
        missing.remove(QStringLiteral("scheme"));
        QVERIFY(!store.setValue(QStringLiteral("wallpaperPalette"), missing));
        QVERIFY(!store.setValue(QStringLiteral("wallpaperScheme"), QStringLiteral("fidelity")));
        QVERIFY(store.setValue(QStringLiteral("wallpaperScheme"), QStringLiteral("neutral")));
        QVERIFY(!store.setValue(QStringLiteral("surfaceTint"), QStringLiteral("max")));
        QVERIFY(store.setValue(QStringLiteral("surfaceTint"), QStringLiteral("off")));
        const QVariantMap traits{{QStringLiteral("path"), QStringLiteral("/w/a.png")},
                                 {QStringLiteral("luminance"), 0.25}};
        QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"), traits));
        for (const QVariant& luminance : {QVariant(1.5), QVariant(-0.1), QVariant(QStringLiteral("dark"))}) {
            QVariantMap bad = traits;
            bad[QStringLiteral("luminance")] = luminance;
            QVERIFY(!store.setValue(QStringLiteral("wallpaperTraits"), bad));
        }
        QVERIFY(!store.setValue(QStringLiteral("wallpaperTraits"),
                                QVariantMap{{QStringLiteral("path"), QStringLiteral("/w/a.png")}}));
        // The darkest and the lightest part come together, each from 0 to 1.
        QVariantMap parts = traits;
        parts[QStringLiteral("luminanceLow")] = 0.01;
        parts[QStringLiteral("luminanceHigh")] = 0.7;
        QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"), parts));
        for (const auto& [key, value] : std::initializer_list<std::pair<QString, QVariant>>{
                 {QStringLiteral("luminanceLow"), 1.2},
                 {QStringLiteral("luminanceHigh"), -0.5},
                 {QStringLiteral("luminanceHigh"), QStringLiteral("light")},
                 // The darkest part is not lighter than the lightest.
                 {QStringLiteral("luminanceLow"), 0.8},
             }) {
            QVariantMap bad = parts;
            bad[key] = value;
            QVERIFY2(!store.setValue(QStringLiteral("wallpaperTraits"), bad), qPrintable(key));
        }
        QVariantMap half = parts;
        half.remove(QStringLiteral("luminanceHigh"));
        QVERIFY(!store.setValue(QStringLiteral("wallpaperTraits"), half));
    }
    // Glass keeps its lightness over the wallpaper that the traits measured.
    void glassFollowsTheLuminanceOfTheWallpaper()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const QString wallpaper = dir.filePath(QStringLiteral("w.png"));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"),
                               QVariantMap{{QString(),
                                            QVariantMap{{QStringLiteral("path"), wallpaper},
                                                        {QStringLiteral("fit"), QStringLiteral("fill")}}}}));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        const auto plain = PhosphorTheme::ShellPalette::fromSettings(store.values());
        QCOMPARE(store.backdropLuminance(), -1.0);
        QCOMPARE(plain.glass.rgb(), plain.surface.rgb());
        QCOMPARE(plain.glass.alphaF(), float(plain.opacity));
        QVERIFY(plain.opacity < 1);
        QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"),
                               QVariantMap{{QStringLiteral("path"), wallpaper}, {QStringLiteral("luminance"), 0.9}}));
        QCOMPARE(store.backdropLuminance(), 0.9);
        const auto glass = PhosphorTheme::ShellPalette::fromSettings(store.values());
        // Over a light wallpaper, the dark glass becomes darker.
        QVERIFY(glass.glass.lightnessF() < plain.glass.lightnessF());
        QCOMPARE(glass.surface, plain.surface);
        QCOMPARE(store.palette().value(QStringLiteral("glass")).value<QColor>(), glass.glass);
        QCOMPARE(store.backdropLuminanceLow(), -1.0);
        QCOMPARE(store.backdropLuminanceHigh(), -1.0);

        // With the darkest and the lightest part, the glass of the wallpaper
        // palette lets the wallpaper show through, and the text keeps its
        // contrast over the lightest part.
        QVERIFY(store.setValue(QStringLiteral("material"), QStringLiteral("glass")));
        // Until the two parts are known, the glass lets less of the
        // wallpaper through.
        QCOMPARE(PhosphorTheme::ShellPalette::fromSettings(store.values()).opacity, 0.95);
        QVERIFY(PhosphorTheme::ShellPalette::fromSettings(store.values()).glass.alphaF() >= 0.95f - 1e-3f);
        QSignalSpy backdrop(&store, &AppearanceStore::backdropLuminanceChanged);
        QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"),
                               QVariantMap{{QStringLiteral("path"), wallpaper},
                                           {QStringLiteral("luminance"), 0.25},
                                           {QStringLiteral("luminanceLow"), 0.01},
                                           {QStringLiteral("luminanceHigh"), 0.72}}));
        QVERIFY(backdrop.count() >= 1);
        QCOMPARE(store.backdropLuminanceLow(), 0.01);
        QCOMPARE(store.backdropLuminanceHigh(), 0.72);
        const auto open = PhosphorTheme::ShellPalette::fromSettings(store.values());
        QCOMPARE(open.opacity, 0.78);
        const QColor seen = open.glass;
        const double a = seen.alphaF();
        const auto over = [&](double luminance) {
            const double w = luminance <= 0.0031308 ? 12.92 * luminance : 1.055 * std::pow(luminance, 1 / 2.4) - 0.055;
            return QColor::fromRgbF(float(a * seen.redF() + (1 - a) * w), float(a * seen.greenF() + (1 - a) * w),
                                    float(a * seen.blueF() + (1 - a) * w));
        };
        QVERIFY(PhosphorTheme::ShellPalette::contrast(open.text, over(0.72)) >= 4.5);
        QVERIFY(PhosphorTheme::ShellPalette::contrast(open.muted, over(0.72)) >= 4.5);
        // Over the mean wallpaper, the glass is lighter than the surface.
        QVERIFY(over(0.25).lightnessF() > open.surface.lightnessF());

        // The mode of the glass is the mode of the roles, as Theme.dark reads
        // it: light roles check the darkest part with the light share.
        QVERIFY(store.setValue(QStringLiteral("colorMode"), QStringLiteral("light")));
        const auto lightRoles = store.roles();
        QCOMPARE(lightRoles.value(QStringLiteral("dark")), QVariant(false));
        auto glassSettings = store.values();
        glassSettings[QStringLiteral("material")] = QStringLiteral("glass");
        const auto lightGlass = PhosphorTheme::ShellPalette::fromSettings(glassSettings, lightRoles);
        QCOMPARE(lightGlass.glass,
                 PhosphorTheme::WallpaperScheme::openGlassSurface(lightGlass.surface, lightGlass.opacity, 0.25, 0.01,
                                                                  lightGlass.text, lightGlass.muted, 0.12));
    }
    // Light glass is almost opaque, so that a dark wallpaper does not make it
    // gray. The dark mode and the wallpaper palette let more show through.
    void onlyLightGlassIsAlmostOpaque()
    {
        QStringList palettes = PhosphorTheme::ShellPalette::includedPalettes();
        palettes << QStringLiteral("spectrum") << QStringLiteral("ember") << QStringLiteral("wallpaper");
        for (const QString& palette : std::as_const(palettes)) {
            for (const QString& mode : {QStringLiteral("dark"), QStringLiteral("light")}) {
                auto settings = AppearanceStore::defaults();
                settings[QStringLiteral("palette")] = palette;
                settings[QStringLiteral("colorMode")] = mode;
                const auto glass = PhosphorTheme::ShellPalette::fromRoles(PhosphorTheme::ShellPalette::roles(settings),
                                                                          palette, QStringLiteral("glass"));
                const double expected = palette == QLatin1String("wallpaper") ? 0.78
                    : mode == QLatin1String("light")                          ? 0.99
                                                                              : 0.93;
                QVERIFY2(qFuzzyCompare(glass.opacity, expected),
                         qPrintable(QStringLiteral("%1 %2: %3").arg(palette, mode).arg(glass.opacity)));
            }
        }
    }
    // Only the wallpaper palette follows the wallpaper. The colors of each
    // other palette, the glass included, stay the same over any picture, and
    // the text keeps 4.5 to 1 over a white and over a black one.
    void theOtherPalettesDoNotFollowTheWallpaper_data()
    {
        QTest::addColumn<QString>("palette");
        QTest::addColumn<QString>("mode");
        for (const char* palette : {"spectrum", "ember", "library"}) {
            for (const char* mode : {"dark", "light"}) {
                QTest::addRow("%s %s", palette, mode) << QString::fromLatin1(palette) << QString::fromLatin1(mode);
            }
        }
    }
    void theOtherPalettesDoNotFollowTheWallpaper()
    {
        QFETCH(QString, palette);
        QFETCH(QString, mode);
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        if (palette == QLatin1String("library"))
            QVERIFY(store.setLibraryPalette(QStringLiteral("Evening"),
                                            {{QStringLiteral("surface"), QStringLiteral("#181b29")},
                                             {QStringLiteral("primary"), QStringLiteral("#e6a361")}}));
        else
            QVERIFY(store.setValue(QStringLiteral("palette"), palette));
        QVERIFY(store.setValue(QStringLiteral("colorMode"), mode));
        const auto colors = store.palette();
        const auto roles = store.roles();
        const auto glass = colors.value(QStringLiteral("glass")).value<QColor>();
        QCOMPARE(glass.rgb(), colors.value(QStringLiteral("surface")).value<QColor>().rgb());
        for (const double luminance : {0.02, 0.9}) {
            const QString wallpaper = dir.filePath(QStringLiteral("w%1.png").arg(luminance));
            QVERIFY(store.setValue(QStringLiteral("wallpapers"),
                                   QVariantMap{{QString(),
                                                QVariantMap{{QStringLiteral("path"), wallpaper},
                                                            {QStringLiteral("fit"), QStringLiteral("fill")}}}}));
            QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"),
                                   QVariantMap{{QStringLiteral("path"), wallpaper},
                                               {QStringLiteral("luminance"), luminance},
                                               {QStringLiteral("luminanceLow"), luminance / 2},
                                               {QStringLiteral("luminanceHigh"), luminance}}));
            QCOMPARE(PhosphorTheme::WallpaperScheme::backdropLuminance(store.values()), luminance);
            QCOMPARE(store.palette(), colors);
            QCOMPARE(store.roles(), roles);
            // The glass of Phosphor.Design does not move either.
            QCOMPARE(store.backdropLuminance(), -1.0);
            QCOMPARE(store.backdropLuminanceLow(), -1.0);
            QCOMPARE(store.backdropLuminanceHigh(), -1.0);
        }
        const double a = glass.alphaF();
        for (const double w : {0.0, 1.0}) {
            const QColor shown =
                QColor::fromRgbF(float(a * glass.redF() + (1 - a) * w), float(a * glass.greenF() + (1 - a) * w),
                                 float(a * glass.blueF() + (1 - a) * w));
            for (const char* text : {"text", "muted"})
                QVERIFY(PhosphorTheme::ShellPalette::contrast(colors.value(QString::fromLatin1(text)).value<QColor>(),
                                                              shown)
                        >= 4.45);
        }
    }
    void notificationPreferencesSurvivePresetAndReload()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QVERIFY(store.setValue(QStringLiteral("notificationGrouping"), QStringLiteral("time")));
        QVERIFY(store.setValue(QStringLiteral("notificationPreviews"), false));
        QVERIFY(!store.setValue(QStringLiteral("notificationGrouping"), QStringLiteral("invalid")));
        QVERIFY(store.applyPreset(QStringLiteral("ember")));
        AppearanceStore loaded(path);
        QCOMPARE(loaded.values().value(QStringLiteral("notificationGrouping")).toString(), QStringLiteral("time"));
        QCOMPARE(loaded.values().value(QStringLiteral("notificationPreviews")).toBool(), false);
    }
    void sharedPalettePreservesApprovedColors()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const QList<QColor> backgrounds{QColor(QStringLiteral("#070f22")), QColor(QStringLiteral("#eef0f7")),
                                        QColor(QStringLiteral("#272620"))};
        const QList<QString> presets{QStringLiteral("phosphor"), QStringLiteral("paper"), QStringLiteral("ember")};
        for (int i = 0; i < presets.size(); ++i) {
            QVERIFY(store.applyPreset(presets[i]));
            const auto palette = PhosphorTheme::ShellPalette::fromSettings(store.values());
            QCOMPARE(palette.surface.name(), backgrounds[i].name());
            QCOMPARE(store.palette(), palette.toVariant());
            QCOMPARE(palette.windowColor(0), palette.stops[0]);
            QCOMPARE(palette.windowColor(1), palette.stops[2]);
            QCOMPARE(palette.windowColor(2), palette.stops[3]);
            QCOMPARE(palette.windowColor(3), palette.stops[1]);
            QCOMPARE(palette.windowColor(7), palette.windowColor(3));
            QVERIFY(palette.text != palette.surface);
        }
    }
    void presetNamesReflectStyleEdits()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        for (const auto& preset : {QStringLiteral("phosphor"), QStringLiteral("paper"), QStringLiteral("ember")}) {
            QVERIFY(store.applyPreset(preset));
            QCOMPARE(store.currentPreset(), preset);
            QVERIFY(store.setValue(QStringLiteral("drawerFused"), false));
            QCOMPARE(store.currentPreset(), preset);
            QVERIFY(store.setValue(QStringLiteral("radius"), 29));
            QCOMPARE(store.currentPreset(), QStringLiteral("custom"));
        }
    }

    void persistsAndRoundTrips()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QVERIFY(store.applyPreset(QStringLiteral("ember")));
        QCOMPARE(AppearanceStore::defaults().value(QStringLiteral("visualizer")).toString(), QStringLiteral("bars"));
        QVERIFY(store.setValue(QStringLiteral("visualizer"), QStringLiteral("halo")));
        const auto exported = QUrl::fromLocalFile(dir.filePath(QStringLiteral("export.json")));
        QVERIFY(store.exportPreset(exported));
        AppearanceStore reloaded(dir.filePath(QStringLiteral("appearance.json")));
        QCOMPARE(reloaded.values(), store.values());
        QVERIFY(store.applyPreset(QStringLiteral("paper")));
        QVERIFY(store.importPreset(exported));
        QCOMPARE(store.values(), reloaded.values());
    }
    void lockPrivacyChoicesPersistAcrossPresets()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QCOMPARE(store.values().value(QStringLiteral("lockMedia")).toBool(), false);
        QCOMPARE(store.values().value(QStringLiteral("lockNotifications")).toBool(), true);
        QCOMPARE(store.values().value(QStringLiteral("lockLayout")).toString(), QStringLiteral("centered"));
        QVERIFY(store.setValue(QStringLiteral("lockLayout"), QStringLiteral("split")));
        QVERIFY(store.setValue(QStringLiteral("lockMedia"), true));
        QVERIFY(store.setValue(QStringLiteral("lockNotifications"), false));
        QVERIFY(store.applyPreset(QStringLiteral("paper")));
        QCOMPARE(store.values().value(QStringLiteral("lockLayout")).toString(), QStringLiteral("split"));
        QCOMPARE(store.values().value(QStringLiteral("lockMedia")).toBool(), true);
        QCOMPARE(store.values().value(QStringLiteral("lockNotifications")).toBool(), false);
        AppearanceStore restored(path);
        QCOMPARE(restored.values(), store.values());
        QVERIFY(!store.setValue(QStringLiteral("lockLayout"), QStringLiteral("unknown")));
        QVERIFY(!store.setValue(QStringLiteral("lockMedia"), QStringLiteral("true")));
    }
    void rejectsInvalidWithoutChangingMemoryOrDisk()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QVERIFY(store.applyPreset(QStringLiteral("phosphor")));
        const auto before = store.values();
        QVERIFY(!store.setValue(QStringLiteral("radius"), 10000));
        QVERIFY(!store.setValue(QStringLiteral("radius"), 9.5));
        QVERIFY(!store.setValue(QStringLiteral("motion"), QStringLiteral("false")));
        QVERIFY(!store.setValue(QStringLiteral("edge"), QStringLiteral("sideways")));
        QVERIFY(!store.setValue(QStringLiteral("unknown"), true));
        QCOMPARE(store.values(), before);
        AppearanceStore reloaded(path);
        QCOMPARE(reloaded.values(), before);
        QFile invalid(dir.filePath(QStringLiteral("invalid.json")));
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        invalid.write("{\"version\":2,\"settings\":{}}");
        invalid.close();
        QVERIFY(!store.importPreset(QUrl::fromLocalFile(invalid.fileName())));
        QCOMPARE(store.values(), before);
    }
    void geometryNotificationOnlyForLayoutChanges()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QSignalSpy layout(&store, &AppearanceStore::geometryChanged);
        QSignalSpy changed(&store, &AppearanceStore::changed);
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QCOMPARE(layout.count(), 0);
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QCOMPARE(changed.count(), 1);
        // The compositor moves its windows for a new gap. The shell has no
        // surface to build again.
        QVERIFY(store.setValue(QStringLiteral("gap"), 12));
        QCOMPARE(layout.count(), 0);
        QVERIFY(store.setValue(QStringLiteral("density"), QStringLiteral("compact")));
        QCOMPARE(layout.count(), 1);
    }
    void layoutAndFontsSurvivePresetsAndRoundTrip()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QVERIFY(store.moveWidget(QStringLiteral("clock"), QStringLiteral("left"), 0));
        QVERIFY(store.moveWidget(QStringLiteral("power"), QString()));
        QVERIFY(store.setValue(QStringLiteral("uiFont"), QStringLiteral("Noto Sans")));
        QVERIFY(store.setValue(QStringLiteral("monoFont"), QStringLiteral("monospace")));
        QVERIFY(store.setValue(QStringLiteral("drawerFused"), false));
        const auto layout = store.values().value(QStringLiteral("barLayout"));
        QVERIFY(store.applyPreset(QStringLiteral("ember")));
        QCOMPARE(store.values().value(QStringLiteral("barLayout")), layout);
        QCOMPARE(store.values().value(QStringLiteral("uiFont")).toString(), QStringLiteral("Noto Sans"));
        QCOMPARE(store.values().value(QStringLiteral("drawerFused")).toBool(), false);
        const auto url = QUrl::fromLocalFile(dir.filePath(QStringLiteral("preset.json")));
        QVERIFY(store.exportPreset(url));
        AppearanceStore restored(dir.filePath(QStringLiteral("second.json")));
        QVERIFY(restored.importPreset(url));
        QCOMPARE(restored.values(), store.values());
        QVERIFY(store.resetBarLayout());
        QCOMPARE(store.values().value(QStringLiteral("barLayout")),
                 AppearanceStore::defaults().value(QStringLiteral("barLayout")));
    }
    void layoutBoundaryRejectsDuplicatesAndMalformedIds()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const auto before = store.values();
        auto layout = before.value(QStringLiteral("barLayout")).toMap();
        layout[QStringLiteral("center")] = QVariantList{QVariantList{QStringLiteral("clock"), QStringLiteral("clock")}};
        QVERIFY(!store.setValue(QStringLiteral("barLayout"), layout));
        QVERIFY(!store.moveWidget(QStringLiteral("bad id"), QStringLiteral("left")));
        QVERIFY(!store.moveWidget(QStringLiteral("clock"), QStringLiteral("above")));
        QVERIFY(!store.setValue(QStringLiteral("uiFont"), QStringLiteral("bad\nfont")));
        QVERIFY(!store.setValue(QStringLiteral("monoFont"), 42));
        QCOMPARE(store.values(), before);
    }
    void reorderCountsWidgetsAcrossGroups()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        auto layout = QVariantMap{
            {QStringLiteral("left"),
             QVariantList{QVariantList{QStringLiteral("focusedapp")}, QVariantList{QStringLiteral("media")}}},
            {QStringLiteral("center"), QVariantList{QVariantList{QStringLiteral("clock")}}},
            {QStringLiteral("right"),
             QVariantList{QVariantList{QStringLiteral("placementmap"), QStringLiteral("power")}}},
        };
        QVERIFY(store.setValue(QStringLiteral("barLayout"), layout));
        QVERIFY(store.moveWidget(QStringLiteral("placementmap"), QStringLiteral("left"), 1));
        QVariantList flattened;
        for (const auto& group :
             store.values().value(QStringLiteral("barLayout")).toMap().value(QStringLiteral("left")).toList())
            flattened += group.toList();
        QCOMPARE(flattened,
                 (QVariantList{QStringLiteral("focusedapp"), QStringLiteral("placementmap"), QStringLiteral("media")}));
    }
    void drawerFusedPersistsRejectsInvalidAndSurvivesPresets()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QCOMPARE(store.values().value(QStringLiteral("drawerFused")).toBool(), true);
        QVERIFY(!store.setValue(QStringLiteral("drawerFused"), QStringLiteral("yes")));
        QVERIFY(!store.setValue(QStringLiteral("drawerFused"), 1));
        QCOMPARE(store.values().value(QStringLiteral("drawerFused")).toBool(), true);
        QVERIFY(store.setValue(QStringLiteral("drawerFused"), false));
        QCOMPARE(store.values().value(QStringLiteral("drawerFused")).toBool(), false);
        QVERIFY(store.applyPreset(QStringLiteral("ember")));
        QCOMPARE(store.values().value(QStringLiteral("drawerFused")).toBool(), false);
        AppearanceStore reloaded(path);
        QCOMPARE(reloaded.values().value(QStringLiteral("drawerFused")).toBool(), false);
    }

    void dockAndAppsSettingsPersistAndSurvivePresets()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QSignalSpy geometrySpy(&store, &AppearanceStore::geometryChanged);

        QCOMPARE(store.values().value(QStringLiteral("dockEnabled")).toBool(), false);
        QCOMPARE(store.values().value(QStringLiteral("dockEdge")).toString(), QStringLiteral("bottom"));
        QCOMPARE(store.values().value(QStringLiteral("dockIconSize")).toInt(), 40);
        QCOMPARE(store.values().value(QStringLiteral("dockMagnify")).toInt(), 140);
        QCOMPARE(store.values().value(QStringLiteral("dockAutoHide")).toString(), QStringLiteral("never"));
        QCOMPARE(store.values().value(QStringLiteral("appsScope")).toString(), QStringLiteral("all"));
        QCOMPARE(store.values().value(QStringLiteral("appsGrouping")).toString(), QStringLiteral("app"));
        QVERIFY(store.values().value(QStringLiteral("pinnedApps")).toList().isEmpty());

        QVERIFY(!store.setValue(QStringLiteral("dockEdge"), QStringLiteral("diagonal")));
        QVERIFY(!store.setValue(QStringLiteral("dockIconSize"), 16));
        QVERIFY(!store.setValue(QStringLiteral("dockIconSize"), 96));
        QVERIFY(!store.setValue(QStringLiteral("dockMagnify"), 80));
        QVERIFY(!store.setValue(QStringLiteral("dockAutoHide"), QStringLiteral("sometimes")));
        QVERIFY(!store.setValue(QStringLiteral("appsScope"), QStringLiteral("monitor")));
        QVERIFY(!store.setValue(QStringLiteral("appsGrouping"), QStringLiteral("tab")));
        QVERIFY(!store.setValue(QStringLiteral("pinnedApps"), QVariantList{QString()}));
        QVERIFY(!store.setValue(QStringLiteral("pinnedApps"), QVariantList{QStringLiteral("   ")}));
        QVERIFY(!store.setValue(QStringLiteral("pinnedApps"), QVariantList{QStringLiteral(" app.one ")}));
        QVERIFY(!store.setValue(QStringLiteral("pinnedApps"),
                                QVariantList{QStringLiteral("app.one"), QStringLiteral("app.one")}));

        QVERIFY(store.setValue(QStringLiteral("dockEnabled"), true));
        QVERIFY(store.setValue(QStringLiteral("dockEdge"), QStringLiteral("left")));
        QVERIFY(store.setValue(QStringLiteral("dockIconSize"), 48));
        QVERIFY(store.setValue(QStringLiteral("dockMagnify"), 160));
        QVERIFY(store.setValue(QStringLiteral("dockAutoHide"), QStringLiteral("dodge")));
        QVERIFY(store.values().value(QStringLiteral("dockDownloads")).toBool());
        QVERIFY(store.values().value(QStringLiteral("dockTrash")).toBool());
        QVERIFY(store.setValue(QStringLiteral("dockDownloads"), false));
        QVERIFY(store.setValue(QStringLiteral("dockTrash"), false));
        QVERIFY(store.setValue(QStringLiteral("appsScope"), QStringLiteral("workspace")));
        QVERIFY(store.setValue(QStringLiteral("appsGrouping"), QStringLiteral("window")));
        QVERIFY(store.setValue(QStringLiteral("appsBadges"), false));
        const QVariantList pinned{QStringLiteral("org.example.alpha"), QStringLiteral("org.example.beta")};
        QVERIFY(store.setValue(QStringLiteral("pinnedApps"), pinned));
        QCOMPARE(geometrySpy.count(), 4);

        QVERIFY(store.applyPreset(QStringLiteral("ember")));
        QCOMPARE(store.values().value(QStringLiteral("dockEnabled")).toBool(), true);
        QCOMPARE(store.values().value(QStringLiteral("dockEdge")).toString(), QStringLiteral("left"));
        QCOMPARE(store.values().value(QStringLiteral("appsScope")).toString(), QStringLiteral("workspace"));
        QCOMPARE(store.values().value(QStringLiteral("dockDownloads")).toBool(), false);
        QCOMPARE(store.values().value(QStringLiteral("dockTrash")).toBool(), false);
        QCOMPARE(store.values().value(QStringLiteral("pinnedApps")).toList(), pinned);

        AppearanceStore reloaded(path);
        QCOMPARE(reloaded.values().value(QStringLiteral("dockEnabled")).toBool(), true);
        QCOMPARE(reloaded.values().value(QStringLiteral("dockEdge")).toString(), QStringLiteral("left"));
        QCOMPARE(reloaded.values().value(QStringLiteral("dockIconSize")).toInt(), 48);
        QCOMPARE(reloaded.values().value(QStringLiteral("dockMagnify")).toInt(), 160);
        QCOMPARE(reloaded.values().value(QStringLiteral("dockAutoHide")).toString(), QStringLiteral("dodge"));
        QCOMPARE(reloaded.values().value(QStringLiteral("appsScope")).toString(), QStringLiteral("workspace"));
        QCOMPARE(reloaded.values().value(QStringLiteral("appsGrouping")).toString(), QStringLiteral("window"));
        QCOMPARE(reloaded.values().value(QStringLiteral("appsBadges")).toBool(), false);
        QCOMPARE(reloaded.values().value(QStringLiteral("pinnedApps")).toList(), pinned);
    }

    void failedWriteKeepsCurrentAppearance()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.path()); // a directory cannot be replaced by a preset
        const auto before = store.values();
        QVERIFY(!store.applyPreset(QStringLiteral("ember")));
        QCOMPARE(store.values(), before);
        QVERIFY(!store.error().isEmpty());
    }
    void withoutAPathSettingsStayInMemory()
    {
        QTemporaryDir dir;
        QVERIFY(QDir::setCurrent(dir.path()));
        AppearanceStore store{QString()};
        QVERIFY(store.setValue(QStringLiteral("radius"), 23));
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("radius"), 25));
        store.revertPreview();
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 23);
        QVERIFY(store.setValue(QStringLiteral("radius"), 27));
        QVERIFY(store.applyPreview());
        store.endPreview();
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 27);
        QVERIFY(store.error().isEmpty());
        QVERIFY(QDir(dir.path()).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
    }
    void singletonUsesTheConfiguredPath()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("app/appearance.json"));
        AppearanceStore::setSingletonPath(path);
        QCOMPARE(AppearanceStore::singletonPath(), path);
        auto* store = AppearanceStore::create(nullptr, nullptr);
        QVERIFY(store->setValue(QStringLiteral("radius"), 24));
        QCOMPARE(AppearanceStore(path).values().value(QStringLiteral("radius")).toInt(), 24);
    }
};
QTEST_GUILESS_MAIN(TestAppearanceStore)
#include "test_appearancestore.moc"
