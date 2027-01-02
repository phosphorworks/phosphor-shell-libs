// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorShellPicker/AppearanceLibrary.h>
#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/PaletteGenerator.h>
#include <PhosphorTheme/ShellPalette.h>
#include <PhosphorTheme/WallpaperScheme.h>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QQmlEngine>
#include <QImageWriter>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QtTest>

#include <expected>
#include <optional>
#include <unistd.h>
using PhosphorShellPicker::AppearanceLibrary;
namespace WallpaperScheme = PhosphorTheme::WallpaperScheme;
using PhosphorShellPicker::PresetProblem;
using PhosphorShellPicker::WallpaperProblem;
using PhosphorTheme::AppearanceStore;

class FakeSchemeRunner : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString type READ type WRITE setType)

public:
    explicit FakeSchemeRunner(QObject* parent = nullptr)
        : QObject(parent)
    {
        m_modes = QVariantMap{
            {QStringLiteral("dark"),
             QVariantMap{{QStringLiteral("surface_container"), QColor(QStringLiteral("#1b2022"))},
                         {QStringLiteral("primary"), QColor(QStringLiteral("#85d2e7"))}}},
            {QStringLiteral("light"),
             QVariantMap{{QStringLiteral("surface_container"), QColor(QStringLiteral("#e9eff1"))},
                         {QStringLiteral("primary"), QColor(QStringLiteral("#00687a"))}}},
        };
    }

    QString type() const
    {
        return m_type;
    }
    void setType(const QString& type)
    {
        m_type = type;
    }
    bool isRunning() const
    {
        return m_running;
    }

    bool failNext = false;
    bool paletteOnly = false;
    int delayMs = 0;
    QVariantMap m_modes;
    QStringList types;
    QStringList images;

    Q_INVOKABLE void run(const QString& path)
    {
        cancel();
        m_running = true;
        const QString absPath = QFileInfo(path).absoluteFilePath();
        types.append(m_type);
        images.append(absPath);
        const quint64 gen = ++m_gen;
        QTimer::singleShot(delayMs, this, [this, gen, absPath] {
            if (gen != m_gen || !m_running) {
                return;
            }
            m_running = false;
            if (failNext) {
                Q_EMIT failed(absPath, QStringLiteral("simulated failure"));
                return;
            }
            if (paletteOnly) {
                Q_EMIT paletteReady(m_modes.value(QStringLiteral("dark")).toMap(), absPath);
                return;
            }
            Q_EMIT schemeReady(m_modes, absPath);
            Q_EMIT paletteReady(m_modes.value(QStringLiteral("dark")).toMap(), absPath);
        });
    }

    Q_INVOKABLE void cancel()
    {
        ++m_gen;
        m_running = false;
    }

Q_SIGNALS:
    void schemeReady(const QVariantMap& modes, const QString& wallpaperPath);
    void paletteReady(const QVariantMap& tokens, const QString& wallpaperPath);
    void failed(const QString& wallpaperPath, const QString& reason);

private:
    QString m_type;
    bool m_running = false;
    quint64 m_gen = 0;
};

namespace {
QString sampleImage(const QTemporaryDir& dir, const QString& name, const QColor& color)
{
    const QString path = dir.filePath(name);
    QImage sample(32, 32, QImage::Format_RGB32);
    sample.fill(color);
    return sample.save(path) ? path : QString();
}
QVariantMap wallpaperOf(const QString& path)
{
    return {{QString(), QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("fit"), QStringLiteral("fill")}}}};
}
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
void writeFile(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(bytes);
}
// A looks file with one bad value in a good look, for the copy at the first
// write.
const QByteArray kLooksWithATypo =
    R"({"version":1,"presets":[{"id":"{6f1c2a3e-1d2b-4c5d-9e8f-0a1b2c3d4e5f}","name":"Typo","settings":{"radius":99,"density":"compact"}}]})";
}
class TestAppearanceLibrary : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void libraryPaletteTravelsWithLookWithoutItsSourceFile()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        const QVariantMap tokens{{QStringLiteral("surface"), QStringLiteral("#181b29")},
                                 {QStringLiteral("primary"), QStringLiteral("#e6a361")}};
        QVERIFY(store.setLibraryPalette(QStringLiteral("Evening"), tokens));
        QVERIFY(library.savePreset(QStringLiteral("Evening look"), false, false));
        const auto id = library.presets().last().toMap().value(QStringLiteral("id")).toString();
        const auto exported = QUrl::fromLocalFile(dir.filePath(QStringLiteral("evening.json")));
        QVERIFY(library.exportPreset(id, exported));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("spectrum")));
        QVERIFY(library.inspectImport(exported));
        QVERIFY(library.previewPreset(QStringLiteral("imported"), false, false));
        QCOMPARE(store.values().value(QStringLiteral("palette")).toString(), QStringLiteral("library"));
        QCOMPARE(store.values().value(QStringLiteral("libraryPaletteName")).toString(), QStringLiteral("Evening"));
        QCOMPARE(store.palette().value(QStringLiteral("surface")).value<QColor>(), QColor(QStringLiteral("#181b29")));
    }

    // A look with the palette of the wallpaper does not replace the saved palette, so "previous" goes back to it.
    void aWallpaperLookKeepsTheSavedPalette()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QVERIFY(library.savePreset(QStringLiteral("Wall look"), false, false));
        const auto id = library.presets().last().toMap().value(QStringLiteral("id")).toString();
        const QVariantMap tokens{{QStringLiteral("surface"), QStringLiteral("#181b29")},
                                 {QStringLiteral("primary"), QStringLiteral("#e6a361")}};
        QVERIFY(store.setLibraryPalette(QStringLiteral("Evening"), tokens));
        QVERIFY(library.previewPreset(id, false, false));
        QCOMPARE(store.values().value(QStringLiteral("palette")).toString(), QStringLiteral("wallpaper"));
        QVERIFY(store.choosePaletteSource(QStringLiteral("previous")));
        QCOMPARE(store.values().value(QStringLiteral("palette")).toString(), QStringLiteral("library"));
        QCOMPARE(store.values().value(QStringLiteral("libraryPaletteName")).toString(), QStringLiteral("Evening"));
    }

    // A look that an earlier version saved with a light library palette of
    // format 1 moves the palette once: the look and its export hold format 2,
    // and each light ground shows the color of format 1.
    void aSavedLookMovesItsLightPaletteOnce()
    {
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(directory));
        // moc reads raw string literals badly, so the file is built from JSON objects.
        const QJsonObject palette{{QStringLiteral("background"), QStringLiteral("#ece6da")},
                                  {QStringLiteral("surface"), QStringLiteral("#f5f1e8")},
                                  {QStringLiteral("on_surface"), QStringLiteral("#2b2118")},
                                  {QStringLiteral("primary"), QStringLiteral("#8a5a2b")}};
        const QJsonObject saved{{QStringLiteral("id"), QStringLiteral("{8f1c2a3e-1d2b-4c5d-9e8f-0a1b2c3d4e5f}")},
                                {QStringLiteral("name"), QStringLiteral("Paper look")},
                                {QStringLiteral("settings"),
                                 QJsonObject{{QStringLiteral("palette"), QStringLiteral("library")},
                                             {QStringLiteral("material"), QStringLiteral("light")},
                                             {QStringLiteral("libraryPaletteName"), QStringLiteral("Paper")},
                                             {QStringLiteral("libraryPalette"), palette}}}};
        writeFile(
            directory + QStringLiteral("/presets.json"),
            QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("presets"), QJsonArray{saved}}})
                .toJson());
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, directory);
        const auto look = library.presets().last().toMap();
        const auto settings = look.value(QStringLiteral("settings")).toMap();
        QCOMPARE(settings.value(QStringLiteral("libraryPaletteFormat")).toInt(), 2);
        const auto tokens = settings.value(QStringLiteral("libraryPalette")).toMap();
        QCOMPARE(QColor(tokens.value(QStringLiteral("surface_container")).toString()),
                 QColor(QStringLiteral("#f5f1e8")));
        QCOMPARE(QColor(tokens.value(QStringLiteral("surface_container_high")).toString()),
                 QColor(QStringLiteral("#f1ece1")));
        QCOMPARE(QColor(tokens.value(QStringLiteral("surface")).toString()), QColor(QStringLiteral("#fcfaf7")));
        const auto id = look.value(QStringLiteral("id")).toString();
        QVERIFY(library.previewPreset(id, false, false));
        QCOMPARE(store.palette().value(QStringLiteral("surface")).value<QColor>(), QColor(QStringLiteral("#f5f1e8")));
        QCOMPARE(store.palette().value(QStringLiteral("card")).value<QColor>(), QColor(QStringLiteral("#fcfaf7")));
        // The export holds format 2, so an import does not move it again.
        const auto exported = QUrl::fromLocalFile(dir.filePath(QStringLiteral("paper.json")));
        QVERIFY(library.exportPreset(id, exported));
        QVERIFY(library.inspectImport(exported));
        QVERIFY(library.previewPreset(QStringLiteral("imported"), false, false));
        QCOMPARE(store.values().value(QStringLiteral("libraryPalette")).toMap(), tokens);
        // A new library on the same folder reads the same look.
        AppearanceLibrary reloaded(&store, directory);
        QCOMPARE(reloaded.presets()
                     .last()
                     .toMap()
                     .value(QStringLiteral("settings"))
                     .toMap()
                     .value(QStringLiteral("libraryPalette")),
                 QVariant(tokens));
    }

    void statusPreferencesTravelOnlyWithTheBarPreset()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        const QStringList keys{QStringLiteral("statusOrder"), QStringLiteral("statusVisibility"),
                               QStringLiteral("statusLimit"), QStringLiteral("statusBatteryPercent")};
        auto order = store.values().value(QStringLiteral("statusOrder")).toList();
        order.append(order.takeFirst());
        auto visibility = store.values().value(QStringLiteral("statusVisibility")).toMap();
        visibility[QStringLiteral("microphone")] = QStringLiteral("always");
        visibility[QStringLiteral("audio")] = QStringLiteral("auto");
        const QVariantMap preferences{{QStringLiteral("statusOrder"), order},
                                      {QStringLiteral("statusVisibility"), visibility},
                                      {QStringLiteral("statusLimit"), 2},
                                      {QStringLiteral("statusBatteryPercent"), true}};
        for (auto it = preferences.cbegin(); it != preferences.cend(); ++it)
            QVERIFY(store.setValue(it.key(), it.value()));
        for (const auto& preset : {QStringLiteral("phosphor"), QStringLiteral("paper"), QStringLiteral("ember")}) {
            QVERIFY(library.previewPreset(preset, false, true));
            for (const auto& key : keys)
                QCOMPARE(store.values().value(key), preferences.value(key));
        }
        for (const bool withBar : {false, true}) {
            const auto name = withBar ? QStringLiteral("My status icons") : QStringLiteral("Only colors");
            QVERIFY(library.savePreset(name, false, withBar));
            const auto id = library.presets().last().toMap().value(QStringLiteral("id")).toString();
            const auto fileUrl = QUrl::fromLocalFile(dir.filePath(name + QStringLiteral(".json")));
            QVERIFY(library.exportPreset(id, fileUrl));
            QFile file(fileUrl.toLocalFile());
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto exported =
                QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("settings")).toObject();
            for (const auto& key : keys) {
                QCOMPARE(exported.contains(key), withBar);
                QVERIFY(store.setValue(key, AppearanceStore::defaults().value(key)));
            }
            const auto before = store.values();
            QVERIFY(library.inspectImport(fileUrl));
            QCOMPARE(store.values(), before);
            QVERIFY(store.beginPreview());
            QVERIFY(library.previewPreset(QStringLiteral("imported"), false, false));
            for (const auto& key : keys)
                QCOMPARE(store.values().value(key), before.value(key));
            QVERIFY(library.previewPreset(QStringLiteral("imported"), false, true));
            for (const auto& key : keys)
                QCOMPARE(store.values().value(key), withBar ? preferences.value(key) : before.value(key));
            store.endPreview();
            QCOMPARE(store.values(), before);
            for (auto it = preferences.cbegin(); it != preferences.cend(); ++it)
                QVERIFY(store.setValue(it.key(), it.value()));
        }
        AppearanceLibrary reloaded(&store, dir.filePath(QStringLiteral("library")));
        const auto saved = reloaded.presets().last().toMap().value(QStringLiteral("settings")).toMap();
        for (const auto& key : keys)
            QCOMPARE(saved.value(key), preferences.value(key));
    }
    void malformedStatusPresetCannotPartiallyChangeAppearance()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        QVERIFY(store.setValue(QStringLiteral("statusLimit"), 6));
        const auto before = store.values();
        QFile file(dir.filePath(QStringLiteral("broken-status.json")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(
            "{\"version\":1,\"settings\":{\"material\":\"light\",\"statusLimit\":3,"
            "\"statusVisibility\":{\"battery\":\"unknown\"}}}");
        file.close();
        QVERIFY(!library.inspectImport(QUrl::fromLocalFile(file.fileName())));
        QVERIFY(!library.previewPreset(QStringLiteral("imported"), false, true));
        QCOMPARE(store.values(), before);
        QCOMPARE(AppearanceStore(dir.filePath(QStringLiteral("appearance.json"))).values(), before);
    }
    void colorModeTravelsWithStyleAndBuiltinsChooseTheirMaterial()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        QVERIFY(store.setValue(QStringLiteral("material"), QStringLiteral("solid")));
        QVERIFY(store.setColorMode(QStringLiteral("system"), false));
        QVERIFY(library.savePreset(QStringLiteral("Follow my desktop"), false, false));
        const auto id = library.presets().last().toMap().value(QStringLiteral("id")).toString();
        QVERIFY(library.previewPreset(QStringLiteral("phosphor"), false, false));
        QVERIFY(!store.values().value(QStringLiteral("followSystemColorScheme")).toBool());
        QCOMPARE(store.values().value(QStringLiteral("material")).toString(), QStringLiteral("glass"));
        QVERIFY(library.previewPreset(id, false, false));
        QVERIFY(store.values().value(QStringLiteral("followSystemColorScheme")).toBool());
        QCOMPARE(store.values().value(QStringLiteral("material")).toString(), QStringLiteral("solid"));
        QCOMPARE(store.values().value(QStringLiteral("colorMode")).toString(), QStringLiteral("light"));
        QVERIFY(store.updateSystemColorScheme(true));
        QCOMPARE(store.values().value(QStringLiteral("colorMode")).toString(), QStringLiteral("dark"));
        QCOMPARE(store.values().value(QStringLiteral("material")).toString(), QStringLiteral("solid"));
    }
    void trayPreferencesTravelOnlyWithTheBarPreset()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        const QStringList keys{QStringLiteral("trayIcons"), QStringLiteral("trayLimit"),
                               QStringLiteral("trayAttention"), QStringLiteral("trayOrder"),
                               QStringLiteral("trayVisibility")};
        const QVariantMap preferences{
            {QStringLiteral("trayIcons"), QStringLiteral("color")},
            {QStringLiteral("trayLimit"), 0},
            {QStringLiteral("trayAttention"), true},
            {QStringLiteral("trayOrder"), QVariantList{QStringLiteral("id:Nextcloud"), QStringLiteral("id:Steam")}},
            {QStringLiteral("trayVisibility"),
             QVariantMap{{QStringLiteral("id:Nextcloud"), QStringLiteral("pinned")},
                         {QStringLiteral("id:Steam"), QStringLiteral("hidden")}}}};
        for (auto it = preferences.cbegin(); it != preferences.cend(); ++it)
            QVERIFY(store.setValue(it.key(), it.value()));
        for (const auto& preset : {QStringLiteral("phosphor"), QStringLiteral("paper"), QStringLiteral("ember")}) {
            QVERIFY(library.previewPreset(preset, false, true));
            for (const auto& key : keys)
                QCOMPARE(store.values().value(key), preferences.value(key));
        }
        for (const bool withBar : {false, true}) {
            const auto name = withBar ? QStringLiteral("With tray") : QStringLiteral("Style only");
            QVERIFY(library.savePreset(name, false, withBar));
            const auto id = library.presets().last().toMap().value(QStringLiteral("id")).toString();
            const auto url = QUrl::fromLocalFile(dir.filePath(name + QStringLiteral(".json")));
            QVERIFY(library.exportPreset(id, url));
            QFile file(url.toLocalFile());
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto exported =
                QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("settings")).toObject();
            for (const auto& key : keys) {
                QCOMPARE(exported.contains(key), withBar);
                if (withBar)
                    QCOMPARE(exported.value(key).toVariant(), preferences.value(key));
                QVERIFY(store.setValue(key, AppearanceStore::defaults().value(key)));
            }
            const auto before = store.values();
            QVERIFY(library.inspectImport(url));
            QCOMPARE(store.values(), before);
            QVERIFY(store.beginPreview());
            QVERIFY(library.previewPreset(QStringLiteral("imported"), false, false));
            for (const auto& key : keys)
                QCOMPARE(store.values().value(key), before.value(key));
            QVERIFY(library.previewPreset(QStringLiteral("imported"), false, true));
            for (const auto& key : keys)
                QCOMPARE(store.values().value(key), withBar ? preferences.value(key) : before.value(key));
            store.endPreview();
            QCOMPARE(store.values(), before);
            for (auto it = preferences.cbegin(); it != preferences.cend(); ++it)
                QVERIFY(store.setValue(it.key(), it.value()));
        }
        AppearanceLibrary reloaded(&store, dir.filePath(QStringLiteral("library")));
        const auto saved = reloaded.presets().last().toMap().value(QStringLiteral("settings")).toMap();
        for (const auto& key : keys)
            QCOMPARE(saved.value(key), preferences.value(key));
    }
    void malformedTrayImportDoesNotAlterAppearance()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        QVERIFY(store.setValue(QStringLiteral("trayLimit"), 1));
        const auto before = store.values();
        QFile file(dir.filePath(QStringLiteral("broken-tray.json")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"version\":1,\"settings\":{\"trayVisibility\":{\"id:App\":\"unknown\"}}}");
        file.close();
        QVERIFY(!library.inspectImport(QUrl::fromLocalFile(file.fileName())));
        QCOMPARE(store.values(), before);
        QVERIFY(!library.previewPreset(QStringLiteral("imported"), false, true));
        QCOMPARE(store.values(), before);
    }
    void statsPreferencesTravelOnlyWithTheBarPreset()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        const QVariantList metrics{QStringLiteral("network"), QStringLiteral("storage")};
        QVERIFY(store.setValue(QStringLiteral("statsMetrics"), metrics));
        QVERIFY(store.setValue(QStringLiteral("statsStyle"), QStringLiteral("numbers")));
        QVERIFY(store.setValue(QStringLiteral("statsInterval"), 5));
        QVERIFY(library.savePreset(QStringLiteral("Desktop stats"), false, true));
        const auto id = library.presets().last().toMap().value(QStringLiteral("id")).toString();
        const auto file = QUrl::fromLocalFile(dir.filePath(QStringLiteral("stats.json")));
        QVERIFY(library.exportPreset(id, file));
        QVERIFY(store.setValue(QStringLiteral("statsStyle"), QStringLiteral("meters")));
        QVERIFY(store.setValue(QStringLiteral("statsInterval"), 1));
        QVERIFY(library.inspectImport(file));
        QVERIFY(store.beginPreview());
        QVERIFY(library.previewPreset(QStringLiteral("imported"), false, false));
        QCOMPARE(store.values().value(QStringLiteral("statsStyle")).toString(), QStringLiteral("meters"));
        QCOMPARE(store.values().value(QStringLiteral("statsInterval")).toInt(), 1);
        QVERIFY(library.previewPreset(QStringLiteral("imported"), false, true));
        QCOMPARE(store.values().value(QStringLiteral("statsStyle")).toString(), QStringLiteral("numbers"));
        QCOMPARE(store.values().value(QStringLiteral("statsInterval")).toInt(), 5);
        QCOMPARE(store.values().value(QStringLiteral("statsMetrics")).toList(), metrics);
        store.endPreview();
    }
    void qmlAndNativeShareTheDraftAcrossEngineReloads()
    {
        auto* native = AppearanceStore::create(nullptr, nullptr);
        auto* catalog = AppearanceLibrary::create(nullptr, nullptr);
        for (int reload = 0; reload < 2; ++reload) {
            QQmlEngine engine;
            const auto store = engine.singletonInstance<AppearanceStore*>(QStringLiteral("Phosphor.Theme"),
                                                                          QStringLiteral("AppearanceStore"));
            const auto library = engine.singletonInstance<AppearanceLibrary*>(QStringLiteral("Phosphor.Picker"),
                                                                              QStringLiteral("AppearanceLibrary"));
            QCOMPARE(store, native);
            QCOMPARE(library, catalog);
            if (!reload) {
                store->beginPreview();
                QVERIFY(store->setValue(QStringLiteral("radius"), 11));
            } else {
                QVERIFY(store->dirty());
                QCOMPARE(store->values().value(QStringLiteral("radius")).toInt(), 11);
                store->endPreview();
            }
        }
    }

    void collectionAndImagePreview()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        library.rescan();
        QVERIFY(library.wallpapers().size() >= 8);
        const auto moss = library.wallpapers()[5].toMap();
        const auto image = moss.value(QStringLiteral("path")).toString();
        QVERIFY(QFileInfo::exists(image));
        QVERIFY(!AppearanceLibrary::inspectImage(image).isEmpty());
        const auto initial = store.values();
        store.beginPreview();
        library.chooseWallpaper(image, QStringLiteral("DP-1"), QStringLiteral("fit"));
        QTRY_VERIFY(!library.busy());
        QVERIFY2(library.error().isEmpty(), qPrintable(library.error()));
        QCOMPARE(store.values().value(QStringLiteral("wallpaperColors")), moss.value(QStringLiteral("colors")));
        QCOMPARE(store.values()
                     .value(QStringLiteral("wallpapers"))
                     .toMap()
                     .value(QStringLiteral("DP-1"))
                     .toMap()
                     .value(QStringLiteral("path"))
                     .toString(),
                 image);
        QVERIFY(store.dirty());
        AppearanceStore persisted(dir.filePath(QStringLiteral("appearance.json")));
        QCOMPARE(persisted.values(), initial);
        library.chooseWallpaper(image, QStringLiteral("DP-2"), QStringLiteral("fill"));
        store.endPreview();
        QTest::qWait(100);
        QCOMPARE(store.values(), initial);
    }
    // The user can go back to the picture of the shell, for one display or for
    // all. The colors of the old picture go with the last wallpaper.
    void aWallpaperCanGoAway()
    {
        AppearanceStore store{QString()};
        AppearanceLibrary library(&store, QString());
        const auto wall = [](const char* path) {
            return QVariantMap{{QStringLiteral("path"), QString::fromLatin1(path)},
                               {QStringLiteral("fit"), QStringLiteral("fill")}};
        };
        const QStringList screens{QStringLiteral("DP-1"), QStringLiteral("DP-2")};
        const auto key = QStringLiteral("wallpapers"), colors = QStringLiteral("wallpaperColors");
        const QVariantList gray{QStringLiteral("#777777"), QStringLiteral("#777777"), QStringLiteral("#777777"),
                                QStringLiteral("#777777")};
        QVERIFY(store.setValue(
            key, QVariantMap{{QString(), wall("/w/all.png")}, {QStringLiteral("DP-0"), wall("/w/9.png")}}));
        QVERIFY(store.setValue(colors, gray));
        // The other display keeps the picture, and so does one that is not connected.
        QVERIFY(library.clearWallpaper(QStringLiteral("DP-1"), screens));
        QCOMPARE(
            store.values().value(key).toMap(),
            (QVariantMap{{QStringLiteral("DP-2"), wall("/w/all.png")}, {QStringLiteral("DP-0"), wall("/w/9.png")}}));
        QCOMPARE(store.values().value(colors).toList(), gray);
        QCOMPARE(store.primaryWallpaper(), QStringLiteral("/w/all.png"));
        // No connected display has a picture: the palette follows none.
        QVERIFY(library.clearWallpaper(QStringLiteral("DP-2"), screens));
        QCOMPARE(store.values().value(key).toMap(), (QVariantMap{{QStringLiteral("DP-0"), wall("/w/9.png")}}));
        QCOMPARE(store.values().value(colors), AppearanceStore::defaults().value(colors));
        QVERIFY(store.primaryWallpaper().isEmpty());
        QVERIFY(library.clearWallpaper(QString(), screens));
        QCOMPARE(store.values(), AppearanceStore::defaults());
    }
    // The palette follows a picture that a connected display shows, and a
    // display that is not connected keeps its own picture.
    void aNewPictureIsTheOneOfThePalette()
    {
        QTemporaryDir dir;
        AppearanceStore store{QString()};
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        library.rescan();
        const auto pathOf = [&library](int index) {
            return library.wallpapers().at(index).toMap().value(QStringLiteral("path")).toString();
        };
        const auto key = QStringLiteral("wallpapers"), fill = QStringLiteral("fill"), edp = QStringLiteral("eDP-1");
        const auto entry = [&](int index) {
            return QVariantMap{{QStringLiteral("path"), pathOf(index)}, {QStringLiteral("fit"), fill}};
        };
        for (const auto& old : {QString(), QStringLiteral("DP-3")}) {
            QVERIFY(store.setValue(key, QVariantMap{{old, entry(1)}}));
            QVERIFY(library.chooseWallpaper(pathOf(2), edp, fill));
            QTRY_VERIFY(!library.busy());
            const auto next = store.values().value(key).toMap();
            QCOMPARE(next.value(edp).toMap(), entry(2));
            QCOMPARE(store.primaryWallpaper(), pathOf(2));
            QCOMPARE(next.value(old).toMap(), entry(1));
        }
    }
    // A look with wallpapers has the screen that its palette follows. A look
    // of an earlier version has none, and takes no screen of another look.
    void aLookKeepsTheScreenOfItsPalette()
    {
        QTemporaryDir dir;
        AppearanceStore store{QString()};
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        library.rescan();
        const auto wall = [&library](int index) {
            return QVariantMap{
                {QStringLiteral("path"), library.wallpapers().at(index).toMap().value(QStringLiteral("path"))},
                {QStringLiteral("fit"), QStringLiteral("fill")}};
        };
        const auto pathOf = [&wall](int index) {
            return wall(index).value(QStringLiteral("path")).toString();
        };
        const auto key = QStringLiteral("wallpapers"), screen = QStringLiteral("paletteScreen");
        const auto one = QStringLiteral("DP-1"), two = QStringLiteral("DP-2");
        QVERIFY(store.setValue(key, QVariantMap{{one, wall(1)}, {two, wall(2)}}));
        QVERIFY(store.setValue(screen, two));
        QVERIFY(library.savePreset(QStringLiteral("Two"), true, false));
        const auto id = library.presets().last().toMap().value(QStringLiteral("id")).toString();
        QVERIFY(store.setValue(screen, one));
        QVERIFY(library.previewPreset(id, true, false));
        QCOMPARE(store.primaryWallpaper(), pathOf(2));
        // Without its wallpapers, a look keeps the screen.
        QVERIFY(store.setValue(screen, one));
        QVERIFY(library.previewPreset(id, false, false));
        QCOMPARE(store.primaryWallpaper(), pathOf(1));
        const auto exported = dir.filePath(QStringLiteral("old.json"));
        QVERIFY(library.exportPreset(id, QUrl::fromLocalFile(exported)));
        QFile file(exported);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto root = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        auto settings = root.value(QLatin1String("settings")).toObject();
        QVERIFY(settings.contains(screen));
        settings.remove(screen);
        root[QLatin1String("settings")] = settings;
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QJsonDocument(root).toJson());
        file.close();
        QVERIFY(store.setValue(screen, QStringLiteral("DP-7")));
        QVERIFY(library.inspectImport(QUrl::fromLocalFile(exported)));
        QVERIFY(library.previewPreset(QStringLiteral("imported"), true, false));
        QCOMPARE(store.primaryWallpaper(), pathOf(1));
    }
    // The palette takes the colors of the picture that stays.
    void theColorsOfAPictureThatGoesGoWithIt()
    {
        QTemporaryDir dir;
        AppearanceStore store{QString()};
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        library.rescan();
        const auto first = library.wallpapers().at(1).toMap();
        const auto second = library.wallpapers().at(2).toMap();
        const auto colors = QStringLiteral("colors");
        QVERIFY(first.value(colors) != second.value(colors));
        QVERIFY(library.chooseWallpaper(second.value(QStringLiteral("path")).toString(), QStringLiteral("DP-2"),
                                        QStringLiteral("fill")));
        QTRY_VERIFY(!library.busy());
        QVERIFY(library.chooseWallpaper(first.value(QStringLiteral("path")).toString(), QStringLiteral("DP-1"),
                                        QStringLiteral("fill")));
        QTRY_VERIFY(!library.busy());
        const auto shown = [&store] {
            return store.values().value(QStringLiteral("wallpaperColors")).toList();
        };
        QCOMPARE(shown(), first.value(colors).toList());
        QVERIFY(library.clearWallpaper(QStringLiteral("DP-1"), {QStringLiteral("DP-1"), QStringLiteral("DP-2")}));
        QTRY_COMPARE(shown(), second.value(colors).toList());
    }
    // A scan of the library is no change of the user: on a new system the
    // desktop keeps the wallpaper that the shell draws itself, and no settings
    // file appears.
    void aScanDoesNotChangeTheSettings()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QSignalSpy changed(&store, &AppearanceStore::changed);
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        library.rescan();
        QVERIFY(!library.wallpapers().isEmpty());
        QCOMPARE(store.values(), AppearanceStore::defaults());
        QCOMPARE(changed.count(), 0);
        QVERIFY(!QFileInfo::exists(path));
        // Also when a preview starts and ends with no change.
        QVERIFY(store.beginPreview());
        library.rescan();
        QVERIFY(!store.dirty());
        store.endPreview();
        library.rescan();
        QCOMPARE(store.values(), AppearanceStore::defaults());
        QVERIFY(!QFileInfo::exists(path));
    }
    // A file that the store cannot read stays as it is during a scan.
    void aScanLeavesAnUnreadableFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("appearance.json"));
        writeFile(path, "{ not json");
        AppearanceStore store(path);
        const QString unreadable = store.error();
        QVERIFY(!unreadable.isEmpty());
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        library.rescan();
        QVERIFY(!library.wallpapers().isEmpty());
        QCOMPARE(store.error(), unreadable);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("{ not json"));
    }
    // The names on the disk start with a hash, and the user does not see it.
    void importedImagesHaveTheOrderOfTheirVisibleNames()
    {
        QTemporaryDir dir;
        const QString images = dir.filePath(QStringLiteral("library/images"));
        QVERIFY(QDir().mkpath(images));
        for (const QString& name : {QStringLiteral("000000000001-zebra"), QStringLiteral("000000000002-wall 10"),
                                    QStringLiteral("000000000003-wall 2"), QStringLiteral("000000000004-Écran"),
                                    QStringLiteral("000000000005-Beta"), QStringLiteral("000000000006-alpha")}) {
            QVERIFY(!sampleImage(dir, QStringLiteral("library/images/") + name + QStringLiteral(".png"), Qt::red)
                         .isEmpty());
        }
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        library.rescan();
        QStringList names;
        for (const QVariant& entry : library.wallpapers()) {
            const QVariantMap map = entry.toMap();
            if (map.value(QStringLiteral("path")).toString().startsWith(images)) {
                names.append(map.value(QStringLiteral("name")).toString());
            }
        }
        QCOMPARE(names,
                 (QStringList{QStringLiteral("alpha"), QStringLiteral("Beta"), QStringLiteral("Écran"),
                              QStringLiteral("wall 2"), QStringLiteral("wall 10"), QStringLiteral("zebra")}));
    }
    void importedImageIsDurableAndMalformedImagesAreRejected()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        const auto path = dir.filePath(QStringLiteral("My # green?.png"));
        QImage sample(48, 32, QImage::Format_RGB32);
        sample.fill(QColor(QStringLiteral("#285e31")));
        QVERIFY(sample.save(path));
        library.importImages({QUrl::fromLocalFile(path)});
        QTRY_VERIFY(!library.busy());
        QVERIFY2(library.error().isEmpty(), qPrintable(library.error()));
        QString copied;
        for (const auto& wallpaper : library.wallpapers()) {
            const auto candidate = wallpaper.toMap().value(QStringLiteral("path")).toString();
            if (candidate.startsWith(dir.filePath(QStringLiteral("library/images/")))) {
                copied = candidate;
                break;
            }
        }
        QVERIFY(!copied.isEmpty());
        QCOMPARE(library.wallpaper(copied).value(QStringLiteral("name")).toString(), QStringLiteral("My # green?"));
        QVERIFY(copied != path);
        QVERIFY(QFile::remove(path));
        QVERIFY(!AppearanceLibrary::inspectImage(copied).isEmpty());
        QFile bad(path);
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("not an image");
        bad.close();
        QVERIFY(AppearanceLibrary::inspectImage(path).isEmpty());
        store.beginPreview();
        const auto before = store.values();
        library.chooseWallpaper(path, QString(), QStringLiteral("fill"));
        QTRY_VERIFY(!library.busy());
        QVERIFY(!library.error().isEmpty());
        QCOMPARE(store.values(), before);
    }
    void imageColorsPreferDistinctChromaticAreasOverShadows()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("colors.png"));
        QImage sample(64, 64, QImage::Format_RGB32);
        sample.fill(QColor(QStringLiteral("#161218")));
        const QColor gold(QStringLiteral("#db953c")), violet(QStringLiteral("#864bca"));
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 64; ++x)
                sample.setPixelColor(x, y, x < 40 ? gold : violet);
        }
        QVERIFY(sample.save(path));
        const auto colors = AppearanceLibrary::inspectImage(path).value(QStringLiteral("colors")).toList();
        QCOMPARE(colors.size(), 4);
        QCOMPARE(QColor(colors[0].toString()), gold);
        QCOMPARE(QColor(colors[1].toString()), violet);

        sample.fill(QColor(QStringLiteral("#777777")));
        QVERIFY(sample.save(path));
        const auto neutral = AppearanceLibrary::inspectImage(path).value(QStringLiteral("colors")).toList();
        QCOMPARE(neutral.size(), 4);
        for (const auto& color : neutral)
            QCOMPARE(QColor(color.toString()).hslSaturationF(), 0.0);
    }
    void presetsPreservePrivacyAndCanBeInspectedBeforePreview()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        QVERIFY(store.setValue(QStringLiteral("lockMedia"), true));
        QVERIFY(store.setValue(QStringLiteral("motion"), false));
        QVERIFY(store.setValue(QStringLiteral("notificationPreviews"), false));
        QVERIFY(store.moveWidget(QStringLiteral("clock"), QStringLiteral("left"), 0));
        const auto bar = store.values().value(QStringLiteral("barLayout"));
        QVERIFY(library.savePreset(QStringLiteral("My look"), false, false));
        QVERIFY(!library.savePreset(QStringLiteral("my LOOK"), false, false));
        const auto id = library.presets().last().toMap().value(QStringLiteral("id")).toString();
        const auto file = QUrl::fromLocalFile(dir.filePath(QStringLiteral("look.json")));
        QVERIFY(library.exportPreset(id, file));
        store.beginPreview();
        QVERIFY(library.previewPreset(QStringLiteral("ember"), false, false));
        QCOMPARE(store.values().value(QStringLiteral("barLayout")), bar);
        QCOMPARE(store.values().value(QStringLiteral("edge")).toString(), QStringLiteral("top"));
        QVERIFY(store.values().value(QStringLiteral("lockMedia")).toBool());
        QVERIFY(!store.values().value(QStringLiteral("motion")).toBool());
        QVERIFY(!store.values().value(QStringLiteral("notificationPreviews")).toBool());
        const auto before = store.values();
        QVERIFY(library.inspectImport(file));
        QCOMPARE(store.values(), before);
        QVERIFY(library.previewPreset(QStringLiteral("imported"), false, false));
        QCOMPARE(store.values().value(QStringLiteral("palette")).toString(), QStringLiteral("spectrum"));
        QVERIFY(library.saveImported(QStringLiteral("Imported look")));
        QVERIFY(library.removePreset(id));
        AppearanceLibrary restored(&store, dir.filePath(QStringLiteral("library")));
        QCOMPARE(restored.presets().size(), 4);
    }
    void invalidImportsAndMissingWallpapersDoNotChangeLook()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        store.beginPreview();
        const auto before = store.values();
        QFile file(dir.filePath(QStringLiteral("broken.json")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"version\":1,\"settings\":{\"radius\":1000}}");
        file.close();
        QVERIFY(!library.inspectImport(QUrl::fromLocalFile(file.fileName())));
        QCOMPARE(store.values(), before);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(
            QJsonDocument(
                QJsonObject{
                    {QStringLiteral("version"), 1},
                    {QStringLiteral("settings"),
                     QJsonObject{{QStringLiteral("wallpapers"),
                                  QJsonObject{{QStringLiteral("DP-1"),
                                               QJsonObject{{QStringLiteral("path"),
                                                            dir.filePath(QStringLiteral("missing.png"))},
                                                           {QStringLiteral("fit"), QStringLiteral("fill")}}}}}}}})
                .toJson());
        file.close();
        QVERIFY(library.inspectImport(QUrl::fromLocalFile(file.fileName())));
        QVERIFY(!library.previewPreset(QStringLiteral("imported"), true, false));
        QCOMPARE(store.values(), before);
        QFile corrupt(dir.filePath(QStringLiteral("missing.png")));
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write("not an image");
        corrupt.close();
        QVERIFY(!library.previewPreset(QStringLiteral("imported"), true, false));
        QCOMPARE(store.values(), before);
        QVERIFY(library.previewPreset(QStringLiteral("imported"), false, false));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("{\"version\":1,\"kind\":42,\"settings\":{\"radius\":10}}");
        file.close();
        QVERIFY(!library.inspectImport(QUrl::fromLocalFile(file.fileName())));
    }

    // A path that is no image fails at once, so a caller such as an IPC
    // command can answer with the error. It does not end a choice in flight.
    void aWallpaperThatIsNoImageFailsAtOnce()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        const auto red = sampleImage(dir, QStringLiteral("red.png"), QColor(0xc0, 0x30, 0x30));
        QVERIFY(!red.isEmpty());
        const auto notAnImage = dir.filePath(QStringLiteral("notes.png"));
        writeFile(notAnImage, "not an image");
        const auto before = store.values();
        QVERIFY(
            !library.chooseWallpaper(dir.filePath(QStringLiteral("missing.png")), QString(), QStringLiteral("fill")));
        QVERIFY(!library.error().isEmpty());
        QVERIFY(!library.busy());
        QVERIFY(library.chooseWallpaper(red, QString(), QStringLiteral("fill")));
        QVERIFY(library.error().isEmpty());
        QVERIFY(!library.chooseWallpaper(notAnImage, QString(), QStringLiteral("fill")));
        QVERIFY(!library.error().isEmpty());
        QVERIFY(library.busy());
        QCOMPARE(store.values(), before);
        // The choice of the red image still lands, with its colors.
        QTRY_COMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(red));
        QVERIFY(!library.busy());
        const auto colors = store.values().value(QStringLiteral("wallpaperColors")).toList();
        QCOMPARE(colors.size(), 4);
        QCOMPARE(QColor(colors.first().toString()).hue(), QColor(0xc0, 0x30, 0x30).hue());
    }

    // A command such as "wallpaper X, then the wallpaper palette" keeps
    // both: a change of another setting does not end the choice in flight,
    // and a path with "." and "//" parts is saved as one path.
    void aChoiceLandsAfterAChangeOfAnotherSetting()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        const auto red = sampleImage(dir, QStringLiteral("red.png"), QColor(0xc0, 0x30, 0x30));
        QVERIFY(!red.isEmpty());
        const QString spelled = dir.path() + QStringLiteral("/./") + QStringLiteral("/red.png");
        QVERIFY(library.chooseWallpaper(spelled, QString(), QStringLiteral("fill")));
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QTRY_COMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(red));
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 12);
        // Another wallpaper of the user ends the choice: its result would
        // undo that wallpaper.
        const auto blue = sampleImage(dir, QStringLiteral("blue.png"), QColor(0x30, 0x40, 0xc0));
        QVERIFY(library.chooseWallpaper(red, QString(), QStringLiteral("fill")));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(blue)));
        QTRY_VERIFY(!library.busy());
        QTest::qWait(100);
        QCOMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(blue));
    }

    // A wallpaper choice and an import run apart: a choice, or a new
    // wallpaper of the user, does not drop the import, which still lists its
    // image. Before, they shared one count and the import was lost.
    void aChoiceDoesNotEndAnImport()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        const auto green = sampleImage(dir, QStringLiteral("green.png"), QColor(0x28, 0x5e, 0x31));
        const auto red = sampleImage(dir, QStringLiteral("red.png"), QColor(0xc0, 0x30, 0x30));
        const auto blue = sampleImage(dir, QStringLiteral("blue.png"), QColor(0x30, 0x40, 0xc0));
        library.importImages({QUrl::fromLocalFile(green)});
        QVERIFY(library.chooseWallpaper(red, QString(), QStringLiteral("fill")));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(blue)));
        QVERIFY(library.busy());
        QTRY_VERIFY(!library.busy());
        QVERIFY2(library.error().isEmpty(), qPrintable(library.error()));
        bool listed = false;
        for (const auto& wallpaper : library.wallpapers())
            listed |= wallpaper.toMap()
                          .value(QStringLiteral("path"))
                          .toString()
                          .startsWith(dir.filePath(QStringLiteral("library/images/")));
        QVERIFY(listed);
        // The choice of the red image ended at the new wallpaper.
        QTest::qWait(100);
        QCOMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(blue));

        // Revert (cancel) ends a choice, and not an import.
        const auto copied = library.wallpapers().size();
        const auto yellow = sampleImage(dir, QStringLiteral("yellow.png"), QColor(0xd0, 0xc0, 0x30));
        library.importImages({QUrl::fromLocalFile(yellow)});
        QVERIFY(library.chooseWallpaper(red, QString(), QStringLiteral("fill")));
        library.cancel();
        QVERIFY(library.busy());
        QTRY_VERIFY(!library.busy());
        QCOMPARE(library.wallpapers().size(), copied + 1);
        QTest::qWait(100);
        QCOMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(blue));
    }

    // The wallpaper palette comes from the in-process PaletteGenerator, in the
    // scheme type that the setting names. "auto" chooses it from the
    // colorfulness and chroma of the picture.
    void wallpaperPaletteRunsGeneratorInTheChosenType()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        const auto image = dir.filePath(QStringLiteral("muted.png"));
        // Two shades of one muted brown: little colorfulness, but a chroma
        // that content keeps colored.
        QImage sample(64, 64, QImage::Format_RGB32);
        sample.fill(QColor(0x6a, 0x52, 0x40));
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 64; ++x)
                sample.setPixelColor(x, y, QColor(0x7a, 0x5e, 0x48));
        QVERIFY(sample.save(image));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"),
                               QVariantMap{{QString(),
                                            QVariantMap{{QStringLiteral("path"), image},
                                                        {QStringLiteral("fit"), QStringLiteral("fill")}}}}));
        // The traits are measured for every palette. Generation runs only for
        // the wallpaper palette.
        QTRY_VERIFY(WallpaperScheme::backdropLuminance(store.values()) >= 0);
        // The other palettes do not follow the wallpaper.
        QCOMPARE(store.backdropLuminance(), -1.0);
        QVERIFY(store.values().value(QStringLiteral("wallpaperPalette")).toMap().isEmpty());
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QVERIFY(std::abs(store.backdropLuminance() - 0.110) < 0.01);
        // The darkest and the lightest part of the picture.
        QVERIFY(store.backdropLuminanceLow() < store.backdropLuminanceHigh());
        QVERIFY(store.backdropLuminanceLow() > 0.08 && store.backdropLuminanceHigh() < 0.14);
        QTRY_VERIFY(!store.values().value(QStringLiteral("wallpaperPalette")).toMap().isEmpty());
        const auto palette = store.values().value(QStringLiteral("wallpaperPalette")).toMap();
        QCOMPARE(palette.value(QStringLiteral("path")).toString(), image);
        QCOMPARE(palette.value(QStringLiteral("scheme")).toString(), QStringLiteral("auto"));
        QCOMPARE(palette.value(QStringLiteral("type")).toString(), QStringLiteral("content"));
        // Full 50 Material roles generated in both dark and light modes.
        QCOMPARE(palette.value(QStringLiteral("dark")).toMap().size(), 50);
        QCOMPARE(palette.value(QStringLiteral("light")).toMap().size(), 50);
        QVERIFY(store.setValue(QStringLiteral("surfaceTint"), QStringLiteral("low")));
        QVERIFY(store.roles().value(QStringLiteral("primary")).value<QColor>().isValid());

        // A type of the user's choice runs again, once.
        QVERIFY(store.setValue(QStringLiteral("wallpaperScheme"), QStringLiteral("vibrant")));
        QTRY_COMPARE(store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("scheme")),
                     QVariant(QStringLiteral("vibrant")));
        QCOMPARE(store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("type")),
                 QVariant(QStringLiteral("vibrant")));
    }
    // A change of the scheme setting ends the run in flight at once: its
    // result cannot pass as the result of the new setting.
    void aNewSettingEndsTheRunInFlight()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        FakeSchemeRunner fake;
        fake.delayMs = 120;
        library.setSchemeRunnerForTest(&fake);
        const auto image = sampleImage(dir, QStringLiteral("w.png"), QColor(0xe0, 0x40, 0x30));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(image)));
        QTRY_VERIFY(fake.isRunning());
        QVERIFY(store.setValue(QStringLiteral("wallpaperScheme"), QStringLiteral("vibrant")));
        QVERIFY(!fake.isRunning());
        QTRY_COMPARE_WITH_TIMEOUT(
            store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("scheme")),
            QVariant(QStringLiteral("vibrant")), 5000);
        QCOMPARE(store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("type")),
                 QVariant(QStringLiteral("vibrant")));
        QTest::qWait(180);
        QCOMPARE(store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("type")),
                 QVariant(QStringLiteral("vibrant")));
    }
    // A preview that is discarded while the generator runs does not keep its
    // wallpaper from a run when the user chooses it again.
    void aDiscardedPreviewRunsAgainWhenChosenAgain()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        FakeSchemeRunner fake;
        fake.delayMs = 80;
        library.setSchemeRunnerForTest(&fake);
        const auto first = sampleImage(dir, QStringLiteral("a.png"), QColor(0xe0, 0x40, 0x30));
        const auto second = sampleImage(dir, QStringLiteral("b.png"), QColor(0x30, 0x60, 0xe0));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(first)));
        QTRY_COMPARE_WITH_TIMEOUT(
            store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("path")),
            QVariant(first), 5000);
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(second)));
        QTRY_VERIFY(fake.isRunning());
        store.revertPreview();
        QVERIFY(!fake.isRunning());
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(second)));
        QTRY_COMPARE_WITH_TIMEOUT(
            store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("path")),
            QVariant(second), 5000);
        store.endPreview();
    }
    // The generator ends its run when the library goes: no handler of the
    // library runs then, so the palette stays as it was.
    void destroyingTheLibraryDuringARunChangesNothing()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const auto image = sampleImage(dir, QStringLiteral("w.png"), QColor(0xe0, 0x40, 0x30));
        const QVariantMap tokens{{QStringLiteral("primary"), QStringLiteral("#123456")}};
        const QVariantMap old{{QStringLiteral("dark"), tokens},
                              {QStringLiteral("light"), tokens},
                              {QStringLiteral("path"), dir.filePath(QStringLiteral("old.png"))},
                              {QStringLiteral("scheme"), QStringLiteral("auto")},
                              {QStringLiteral("type"), QStringLiteral("tonal-spot")}};
        QVERIFY(store.setValue(QStringLiteral("wallpaperPalette"), old));
        FakeSchemeRunner fake;
        fake.delayMs = 150;
        {
            AppearanceLibrary library(&store, QString());
            library.setSchemeRunnerForTest(&fake);
            QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
            QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(image)));
            QTRY_VERIFY(fake.isRunning());
        }
        QTest::qWait(200);
        QCOMPARE(store.values().value(QStringLiteral("wallpaperPalette")).toMap(), old);
    }
    void failedGeneratorFallsBackToTheRampOnce()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        FakeSchemeRunner fake;
        fake.failNext = true;
        library.setSchemeRunnerForTest(&fake);
        const auto image = sampleImage(dir, QStringLiteral("w.png"), QColor(0xe0, 0x40, 0x30));
        // A palette of another wallpaper stays: it counts only for its own
        // wallpaper, and choosing that again needs no new run.
        const QVariantMap tokens{{QStringLiteral("primary"), QStringLiteral("#123456")}};
        const QVariantMap old{{QStringLiteral("dark"), tokens},
                              {QStringLiteral("light"), tokens},
                              {QStringLiteral("path"), dir.filePath(QStringLiteral("old.png"))},
                              {QStringLiteral("scheme"), QStringLiteral("auto")},
                              {QStringLiteral("type"), QStringLiteral("tonal-spot")}};
        QVERIFY(store.setValue(QStringLiteral("wallpaperPalette"), old));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("palette generator made no scheme")));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(image)));
        QTRY_COMPARE(fake.types, QStringList{QStringLiteral("tonal-spot")});
        QTRY_VERIFY(!fake.isRunning());
        QTest::qWait(50);
        QCOMPARE(store.values().value(QStringLiteral("wallpaperPalette")).toMap(), old);
        // The shell uses its ramp of the wallpaper colors, not the old roles.
        QVERIFY(store.roles().value(QStringLiteral("primary")).value<QColor>() != QColor(QStringLiteral("#123456")));
        // Other changes do not run the failed work again.
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QTest::qWait(100);
        QCOMPARE(fake.types.size(), 1);
    }
    // A run whose output has no scheme of both modes is a failure: it does
    // not run again, and it says so.
    void aRunWithoutBothModesIsAFailure()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        FakeSchemeRunner fake;
        fake.paletteOnly = true;
        library.setSchemeRunnerForTest(&fake);
        const auto image = sampleImage(dir, QStringLiteral("w.png"), QColor(0xe0, 0x40, 0x30));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("palette generator made no scheme")));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(image)));
        QTRY_COMPARE(fake.types.size(), 1);
        QTRY_VERIFY(!fake.isRunning());
        QTest::qWait(50);
        QVERIFY(store.values().value(QStringLiteral("wallpaperPalette")).toMap().isEmpty());
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QTest::qWait(100);
        QCOMPARE(fake.types.size(), 1);
    }
    // Custom non-Material tokens are filtered out before persisting to
    // wallpaperPalette.
    void customColorsAreLeftOut()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        FakeSchemeRunner fake;
        fake.m_modes = QVariantMap{
            {QStringLiteral("dark"),
             QVariantMap{{QStringLiteral("primary"), QColor(QStringLiteral("#85d2e7"))},
                         {QStringLiteral("Brand-Red"), QColor(QStringLiteral("#ff0000"))},
                         {QStringLiteral("brand_red"), QColor(QStringLiteral("#ff0000"))}}},
            {QStringLiteral("light"),
             QVariantMap{{QStringLiteral("primary"), QColor(QStringLiteral("#00687a"))},
                         {QStringLiteral("Brand-Red"), QColor(QStringLiteral("#aa0000"))},
                         {QStringLiteral("brand_red"), QColor(QStringLiteral("#aa0000"))}}},
        };
        library.setSchemeRunnerForTest(&fake);
        const auto image = sampleImage(dir, QStringLiteral("w.png"), QColor(0xe0, 0x40, 0x30));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(image)));
        QTRY_VERIFY(!store.values().value(QStringLiteral("wallpaperPalette")).toMap().isEmpty());
        const auto dark =
            store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("dark")).toMap();
        QCOMPARE(dark.keys(), QStringList{QStringLiteral("primary")});
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QTest::qWait(100);
        QCOMPARE(fake.types.size(), 1);
    }
    // A cache that the app writes in the background does not end a
    // wallpaper choice in flight.
    void aBackgroundWriteKeepsAWallpaperChoice()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        const auto image = sampleImage(dir, QStringLiteral("w.png"), QColor(0xe0, 0x40, 0x30));
        library.chooseWallpaper(image, QString(), QStringLiteral("fill"));
        QVERIFY(library.busy());
        QVERIFY(store.setValue(QStringLiteral("wallpaperTraits"),
                               QVariantMap{{QStringLiteral("path"), dir.filePath(QStringLiteral("other.png"))},
                                           {QStringLiteral("luminance"), 0.5}}));
        QVERIFY(library.busy());
        QTRY_COMPARE(store.primaryWallpaper(), image);
        // A new wallpaper of the user ends it. A change of another setting
        // does not (aChoiceLandsAfterAChangeOfAnotherSetting).
        const auto second = sampleImage(dir, QStringLiteral("b.png"), QColor(0x30, 0x60, 0xe0));
        const auto third = sampleImage(dir, QStringLiteral("c.png"), QColor(0x30, 0xc0, 0x60));
        library.chooseWallpaper(second, QString(), QStringLiteral("fill"));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(third)));
        QVERIFY(!library.busy());
        QTest::qWait(150);
        QCOMPARE(store.primaryWallpaper(), third);
    }
    // A scheme that the store cannot write (a full disk, a read-only folder)
    // runs again on the next change. Only a result that is not valid keeps
    // its key.
    void aSchemeThatCannotBeWrittenRunsAgain()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        QTemporaryDir dir;
        const auto folder = dir.filePath(QStringLiteral("config"));
        QVERIFY(QDir().mkpath(folder));
        AppearanceStore store(folder + QStringLiteral("/appearance.json"));
        AppearanceLibrary library(&store, QString());
        FakeSchemeRunner fake;
        fake.delayMs = 100;
        library.setSchemeRunnerForTest(&fake);
        const auto image = sampleImage(dir, QStringLiteral("a.png"), QColor(0xe0, 0x40, 0x30));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(image)));
        QTRY_VERIFY(store.values().contains(QStringLiteral("wallpaperTraits"))
                    && !store.values().value(QStringLiteral("wallpaperTraits")).toMap().isEmpty());
        ReadOnlyFolder locked(folder);
        QVERIFY(locked.isSet());
        QTRY_COMPARE_WITH_TIMEOUT(fake.images.size(), 1, 5000);
        QTRY_VERIFY(!library.error().isEmpty());
        QVERIFY(store.values().value(QStringLiteral("wallpaperPalette")).toMap().isEmpty());
        locked.restore();
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        QTRY_COMPARE_WITH_TIMEOUT(
            store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("path")),
            QVariant(image), 5000);
        QCOMPARE(fake.images.size(), 2);
    }
    // A handler of the traits write that chooses another wallpaper ends the
    // work of the first: the generator never runs for it.
    void aWallpaperChosenDuringTheTraitsWriteEndsTheFirstWork()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        FakeSchemeRunner fake;
        library.setSchemeRunnerForTest(&fake);
        const auto first = sampleImage(dir, QStringLiteral("a.png"), QColor(0xe0, 0x40, 0x30));
        const auto second = sampleImage(dir, QStringLiteral("b.png"), QColor(0x30, 0x60, 0xe0));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        bool switched = false;
        connect(&store, &AppearanceStore::changed, this, [&] {
            if (!switched
                && store.values().value(QStringLiteral("wallpaperTraits")).toMap().value(QStringLiteral("path"))
                    == first) {
                switched = true;
                QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(second)));
            }
        });
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(first)));
        QTRY_COMPARE_WITH_TIMEOUT(
            store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("path")),
            QVariant(second), 5000);
        QVERIFY(switched);
        QCOMPARE(fake.images, QStringList{second});
    }
    // A scheme setting chosen by a handler of the scheme write runs: the
    // write does not end the work of the new setting.
    void aSettingChosenDuringTheSchemeWriteRuns()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        FakeSchemeRunner fake;
        library.setSchemeRunnerForTest(&fake);
        const auto image = sampleImage(dir, QStringLiteral("a.png"), QColor(0xe0, 0x40, 0x30));
        QVERIFY(store.setValue(QStringLiteral("palette"), QStringLiteral("wallpaper")));
        bool switched = false;
        connect(&store, &AppearanceStore::changed, this, [&] {
            if (!switched && !store.values().value(QStringLiteral("wallpaperPalette")).toMap().isEmpty()) {
                switched = true;
                QVERIFY(store.setValue(QStringLiteral("wallpaperScheme"), QStringLiteral("vibrant")));
            }
        });
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(image)));
        QTRY_COMPARE_WITH_TIMEOUT(
            store.values().value(QStringLiteral("wallpaperPalette")).toMap().value(QStringLiteral("scheme")),
            QVariant(QStringLiteral("vibrant")), 5000);
        QVERIFY(switched);
    }
    // A look of an earlier version can hold the gap and the settings that no
    // longer exist. It loads with no message and leaves the gap alone.
    void aSavedLookOfAnEarlierVersionKeepsTheGap()
    {
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(directory));
        const QJsonObject saved{{QStringLiteral("id"), QStringLiteral("{8f1c2a3e-1d2b-4c5d-9e8f-0a1b2c3d4e5f}")},
                                {QStringLiteral("name"), QStringLiteral("Old look")},
                                {QStringLiteral("settings"),
                                 QJsonObject{{QStringLiteral("radius"), 12},
                                             {QStringLiteral("gap"), 22},
                                             {QStringLiteral("surfaceEffect"), QStringLiteral("none")},
                                             {QStringLiteral("surfacePacks"), QJsonArray{}},
                                             {QStringLiteral("desktopStyle"), true}}}};
        writeFile(
            directory + QStringLiteral("/presets.json"),
            QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("presets"), QJsonArray{saved}}})
                .toJson());
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QVERIFY(store.setValue(QStringLiteral("gap"), 14));
        AppearanceLibrary library(&store, directory);
        QVERIFY2(library.notice().isEmpty(), qPrintable(library.notice()));
        const auto look = library.presets().last().toMap();
        QCOMPARE(look.value(QStringLiteral("name")).toString(), QStringLiteral("Old look"));
        QVERIFY(library.previewPreset(look.value(QStringLiteral("id")).toString(), true, true));
        QCOMPARE(store.values().value(QStringLiteral("radius")).toInt(), 12);
        QCOMPARE(store.values().value(QStringLiteral("gap")).toInt(), 14);
    }
    // A copy that cannot be made does not stop the save of the looks, and
    // the notice says that the looks and values left out are lost.
    void aFailedCopyOfTheLooksDoesNotStopTheSave()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        QTemporaryDir dir;
        // presets.json is a link in a read-only folder: the copy goes next to
        // the link and fails, and the save goes to the target of the link.
        const QString directory = dir.filePath(QStringLiteral("library"));
        const QString real = dir.filePath(QStringLiteral("real"));
        QVERIFY(QDir().mkpath(directory) && QDir().mkpath(real));
        writeFile(real + QStringLiteral("/presets.json"), kLooksWithATypo);
        QVERIFY(QFile::link(real + QStringLiteral("/presets.json"), directory + QStringLiteral("/presets.json")));
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, directory);
        QVERIFY(library.notice().contains(QStringLiteral("Typo")));
        ReadOnlyFolder locked(directory);
        QVERIFY(locked.isSet());
        QSignalSpy notice(&library, &AppearanceLibrary::noticeChanged);
        QVERIFY2(library.savePreset(QStringLiteral("New"), false, false), qPrintable(library.error()));
        QCOMPARE(notice.count(), 1);
        QVERIFY2(library.notice().contains(QStringLiteral("could not be kept")), qPrintable(library.notice()));
        QVERIFY(QDir(directory).entryList({QStringLiteral("presets.json.*.bak")}).isEmpty());
        locked.restore();
        AppearanceLibrary reloaded(&store, directory);
        QStringList names;
        for (const QVariant& look : reloaded.presets())
            names.append(look.toMap().value(QStringLiteral("name")).toString());
        QVERIFY2(names.contains(QStringLiteral("New")), qPrintable(names.join(u',')));
        QVERIFY2(names.contains(QStringLiteral("Typo")), qPrintable(names.join(u',')));
    }
    // When the copy and the save of the looks both fail, the file keeps the
    // looks that were left out, and the next save tries the copy again.
    void aCopyAndASaveOfTheLooksThatFailTryTheCopyAgain()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(directory));
        writeFile(directory + QStringLiteral("/presets.json"), kLooksWithATypo);
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, directory);
        {
            ReadOnlyFolder locked(directory);
            QVERIFY(locked.isSet());
            QVERIFY(!library.savePreset(QStringLiteral("New"), false, false));
            QVERIFY2(library.notice().contains(QStringLiteral("tries the copy again")), qPrintable(library.notice()));
        }
        QVERIFY2(library.savePreset(QStringLiteral("New"), false, false), qPrintable(library.error()));
        const auto copies = QDir(directory).entryList({QStringLiteral("presets.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        QFile copy(directory + u'/' + copies.first());
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), QByteArray(kLooksWithATypo));
        QVERIFY(!library.notice().contains(QStringLiteral("could not be kept")));
    }
    // A copy that is made before a save of the looks that fails is in the
    // notice, with its signal.
    void aCopyBeforeAFailedSaveOfTheLooksIsInTheNotice()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        const QString real = dir.filePath(QStringLiteral("real"));
        QVERIFY(QDir().mkpath(directory) && QDir().mkpath(real));
        writeFile(real + QStringLiteral("/presets.json"), kLooksWithATypo);
        QVERIFY(QFile::link(real + QStringLiteral("/presets.json"), directory + QStringLiteral("/presets.json")));
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, directory);
        ReadOnlyFolder locked(real);
        QVERIFY(locked.isSet());
        QSignalSpy notice(&library, &AppearanceLibrary::noticeChanged);
        QVERIFY(!library.savePreset(QStringLiteral("New"), false, false));
        QCOMPARE(notice.count(), 1);
        const auto copies = QDir(directory).entryList({QStringLiteral("presets.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        QVERIFY2(library.notice().contains(directory + u'/' + copies.first()), qPrintable(library.notice()));
    }
    // The name of a look that is not valid comes from the file: the notice
    // shows a placeholder for it, not the text of the file.
    void aBadLookNameIsNotShownAsItIs()
    {
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(directory));
        writeFile(directory + QStringLiteral("/presets.json"),
                  QStringLiteral(R"({"version":1,"presets":[{"id":"bad","name":"%1","settings":{}}]})")
                      .arg(QString(80, u'q'))
                      .toUtf8());
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, directory);
        QVERIFY2(library.notice().contains(QStringLiteral("cannot be shown")), qPrintable(library.notice()));
        QVERIFY(!library.notice().contains(QString(41, u'q')));
    }
    // One bad look, or one bad value of a look, costs only that, and the
    // first write keeps the original file as a copy.
    void aBadLookCostsOnlyThatLook()
    {
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(directory));
        const QByteArray bytes = R"({"version":1,"presets":[
            {"id":"{6f1c2a3e-1d2b-4c5d-9e8f-0a1b2c3d4e5f}","name":"Good","settings":{"radius":12}},
            {"id":"{7f1c2a3e-1d2b-4c5d-9e8f-0a1b2c3d4e5f}","name":"Typo","settings":{"radius":99,"density":"compact"}},
            {"id":"not an id","name":"Broken","settings":{"radius":12}}]})";
        {
            QFile file(directory + QStringLiteral("/presets.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        }
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, directory);
        // The notice names the left-out look and the cleaned look apart.
        QVERIFY(library.error().isEmpty());
        QVERIFY(library.notice().contains(QStringLiteral("not shown: Broken.")));
        QVERIFY(library.notice().contains(QStringLiteral("which were reset: Typo.")));
        QStringList names;
        QVariantMap typo;
        for (const auto& value : library.presets()) {
            const auto look = value.toMap();
            if (!look.value(QStringLiteral("builtIn")).toBool() && look.contains(QStringLiteral("id"))
                && !QUuid(look.value(QStringLiteral("id")).toString()).isNull())
                names.append(look.value(QStringLiteral("name")).toString());
            if (look.value(QStringLiteral("name")) == QStringLiteral("Typo"))
                typo = look.value(QStringLiteral("settings")).toMap();
        }
        QCOMPARE(names, (QStringList{QStringLiteral("Good"), QStringLiteral("Typo")}));
        QCOMPARE(typo, (QVariantMap{{QStringLiteral("density"), QStringLiteral("compact")}}));
        QSignalSpy notice(&library, &AppearanceLibrary::noticeChanged);
        QVERIFY(library.savePreset(QStringLiteral("New"), false, false));
        QCOMPARE(notice.count(), 1);
        const auto copies = QDir(directory).entryList({QStringLiteral("presets.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        QVERIFY(library.notice().contains(directory + u'/' + copies.first()));
        QFile copy(directory + u'/' + copies.first());
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), bytes);
        AppearanceLibrary reloaded(&store, directory);
        QVERIFY2(reloaded.error().isEmpty(), qPrintable(reloaded.error()));
        QVERIFY(reloaded.notice().isEmpty());
        QCOMPARE(reloaded.presets().size(), library.presets().size());
    }
    // A folder at the path of the looks is no file of looks: the looks of
    // the library load, and a save reports the failure.
    void aFolderAtThePathOfTheLooksIsNotAFile()
    {
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(directory + QStringLiteral("/presets.json")));
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, directory);
        QVERIFY2(library.error().isEmpty(), qPrintable(library.error()));
        QVERIFY(!library.presets().isEmpty());
        QVERIFY(!library.savePreset(QStringLiteral("New"), false, false));
        QVERIFY(QFileInfo(directory + QStringLiteral("/presets.json")).isDir());
    }
    // A file of looks that cannot be read is not overwritten. When the user
    // fixes it, a new look goes onto its looks.
    void anUnreadableLooksFileIsNotOverwritten()
    {
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(directory));
        const QString path = directory + QStringLiteral("/presets.json");
        const auto write = [&path](const QByteArray& bytes) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(bytes);
        };
        write("{\"version\":1,\"presets\":[");
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, directory);
        QVERIFY(library.error().contains(path));
        const auto before = library.presets().size();
        // A read again that finds the same file changes no notice.
        QSignalSpy unchanged(&library, &AppearanceLibrary::noticeChanged);
        QVERIFY(!library.savePreset(QStringLiteral("New"), false, false));
        QVERIFY(!library.savePreset(QStringLiteral("New"), false, false));
        QCOMPARE(unchanged.count(), 0);
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), QByteArray("{\"version\":1,\"presets\":["));
        }
        // The fixed file has one bad look: the list still shows the good one
        // before the new look is saved.
        write(
            R"({"version":1,"presets":[{"id":"{6f1c2a3e-1d2b-4c5d-9e8f-0a1b2c3d4e5f}","name":"Kept","settings":{"radius":12}},
            {"id":"bad","name":"Bad","settings":{}}]})");
        QSignalSpy changed(&library, &AppearanceLibrary::presetsChanged);
        QVERIFY(library.savePreset(QStringLiteral("New"), false, false));
        QCOMPARE(changed.count(), 2);
        QVERIFY(library.notice().contains(QStringLiteral("Bad")));
        QCOMPARE(library.presets().size(), before + 2);
        AppearanceLibrary reloaded(&store, directory);
        QCOMPARE(reloaded.presets().size(), before + 2);
    }
    // An import names its bad value, and a value that a look does not apply
    // does not count.
    void anImportNamesItsBadValue()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        const auto file = dir.filePath(QStringLiteral("look.json"));
        const auto write = [&file](const QByteArray& bytes) {
            QFile f(file);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(bytes);
        };
        write(R"({"version":1,"settings":{"radius":99,"density":"compact"}})");
        QVERIFY(!library.inspectImport(QUrl::fromLocalFile(file)));
        QVERIFY(library.error().contains(QStringLiteral("radius")));
        // The message names the setting, not its key.
        write(R"({"version":1,"settings":{"surfaceTint":"loud"}})");
        QVERIFY(!library.inspectImport(QUrl::fromLocalFile(file)));
        QVERIFY2(library.error().contains(QStringLiteral("surface tint")), qPrintable(library.error()));
        write(R"({"version":1,"settings":{"radius":12,"wallpaperTraits":{"path":"x"}}})");
        QVERIFY2(library.inspectImport(QUrl::fromLocalFile(file)), qPrintable(library.error()));
    }
    void savedLooksOfAnEarlierVersionUpgrade()
    {
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        QVERIFY(QDir().mkpath(directory));
        QFile file(directory + QStringLiteral("/presets.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"({"version":1,"presets":[{"id":"{6f1c2a3e-1d2b-4c5d-9e8f-0a1b2c3d4e5f}","name":"Old look",
            "settings":{"accentIndex":2,"radius":12}},
            {"id":"{6f1c2a3e-1d2b-4c5d-9e8f-0a1b2c3d4e60}","name":"Old colors",
            "settings":{"palette":"ember","radius":12}}]})");
        file.close();
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, directory);
        QVERIFY2(library.error().isEmpty(), qPrintable(library.error()));
        // A look with a palette had the primary color as its accent.
        const auto colors = library.presets().last().toMap();
        QCOMPARE(colors.value(QStringLiteral("name")).toString(), QStringLiteral("Old colors"));
        QVERIFY(store.setValue(QStringLiteral("accent"), QStringLiteral("rose")));
        QVERIFY(library.previewPreset(colors.value(QStringLiteral("id")).toString(), true, true));
        QCOMPARE(store.values().value(QStringLiteral("accent")).toString(), QStringLiteral("blue"));
        store.endPreview();
        const auto saved = library.presets().at(library.presets().size() - 2).toMap();
        QCOMPARE(saved.value(QStringLiteral("name")).toString(), QStringLiteral("Old look"));
        QVERIFY(!saved.value(QStringLiteral("settings")).toMap().contains(QStringLiteral("accent")));
        QCOMPARE(saved.value(QStringLiteral("settings")).toMap().value(QStringLiteral("focusStop")).toInt(), 2);
        QVERIFY(!saved.value(QStringLiteral("settings")).toMap().contains(QStringLiteral("accentIndex")));
    }

    // The size is the one that shows: a photo can hold a turn.
    void theSizeOfAPictureIsTheOneThatShows()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("turned.jpg"));
        QImage image(32, 18, QImage::Format_RGB32);
        image.fill(Qt::darkGreen);
        QImageWriter writer(path);
        writer.setTransformation(QImageIOHandler::TransformationRotate90);
        QVERIFY2(writer.write(image), qPrintable(writer.errorString()));
        AppearanceStore store{QString()};
        AppearanceLibrary library(&store, dir.filePath(QStringLiteral("library")));
        QCOMPARE(library.imageSize(path), QStringLiteral("18 × 32"));
        QCOMPARE(library.imageSize(QString()), QString());
        QCOMPARE(library.imageSize(dir.filePath(QStringLiteral("none.png"))), QString());
    }

    void withoutADirectoryNothingIsWritten()
    {
        QTemporaryDir dir;
        QVERIFY(QDir::setCurrent(dir.path()));
        AppearanceStore store{QString()};
        AppearanceLibrary library(&store, QString());
        library.rescan();
        QVERIFY(!library.savePreset(QStringLiteral("Evening look"), false, false));
        QVERIFY(QDir(dir.path()).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
    }

    // Each choice tells its end to the one who asked, one time.
    void aChoiceTellsItsResult()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        const auto red = sampleImage(dir, QStringLiteral("red.png"), QColor(0xc0, 0x30, 0x30));
        const auto blue = sampleImage(dir, QStringLiteral("blue.png"), QColor(0x30, 0x40, 0xc0));
        const auto notAnImage = dir.filePath(QStringLiteral("notes.png"));
        writeFile(notAnImage, "not an image");
        using Results = QList<std::optional<WallpaperProblem>>;
        const auto choose = [&library](const QString& path, Results& results) {
            library.chooseWallpaper(path, QString(), QStringLiteral("fill"),
                                    [&results](const std::expected<void, PhosphorShellPicker::WallpaperError>& result) {
                                        QVERIFY(result || !result.error().message.isEmpty());
                                        results.append(result ? std::nullopt : std::optional(result.error().problem));
                                    });
        };
        // At the result, the store has the wallpaper.
        QVariantMap atResult;
        library.chooseWallpaper(red, QString(), QStringLiteral("fill"), [&store, &atResult](const auto& result) {
            QVERIFY(result);
            atResult = store.values().value(QStringLiteral("wallpapers")).toMap();
        });
        QTRY_COMPARE(atResult, wallpaperOf(red));

        // The file that is not an image leaves the choice before it alone.
        Results first, second, bad;
        choose(blue, first);
        QVERIFY(library.busy());
        choose(notAnImage, bad);
        QTRY_COMPARE(bad, Results{WallpaperProblem::NotAnImage});
        QTRY_COMPARE(first, Results{std::nullopt});
        QTRY_VERIFY(!library.busy());
        // The older choice does not clear the error of the newer one.
        QVERIFY(!library.error().isEmpty());
        // And the error of the older one does not come to the newer one.
        bad.clear();
        first.clear();
        choose(notAnImage, bad);
        choose(blue, first);
        QTRY_COMPARE(first, Results{std::nullopt});
        QTRY_COMPARE(bad.size(), 1);
        QCOMPARE(library.error(), QString());
        // A newer choice ends it, also while its file is not checked yet.
        choose(blue, second);
        QVERIFY(library.chooseWallpaper(red, QString(), QStringLiteral("fill")));
        QCOMPARE(second, Results{WallpaperProblem::Replaced});
        QTRY_COMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(red));
        // Of several at once, the last one stays, in each order of the checks.
        Results more, last;
        choose(blue, more);
        choose(red, more);
        choose(blue, more);
        choose(red, last);
        QTRY_COMPARE(last, Results{std::nullopt});
        QTRY_VERIFY(!library.busy());
        QCOMPARE(more.size(), 3);
        QCOMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(red));

        // A wallpaper that comes another way, and cancel().
        Results third, fourth;
        choose(red, third);
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(blue)));
        QCOMPARE(third, Results{WallpaperProblem::Replaced});
        choose(red, fourth);
        library.cancel();
        QCOMPARE(fourth, Results{WallpaperProblem::Replaced});
        // Nobody has to wait for the result.
        library.chooseWallpaper(red, QString(), QStringLiteral("fill"), nullptr);
        library.cancel();
        library.chooseWallpaper(notAnImage, QString(), QStringLiteral("fill"), nullptr);
        QTRY_VERIFY(!library.busy());

        // The store refuses a fit that does not exist.
        std::optional<WallpaperProblem> problem;
        library.chooseWallpaper(red, QString(), QStringLiteral("round"), [&problem](const auto& result) {
            QVERIFY(!result);
            problem = result.error().problem;
        });
        QTRY_COMPARE(problem, WallpaperProblem::NotSaved);
        // A file that is gone is told apart from one that is no image.
        QList<bool> isMissing;
        for (const QString& path : {notAnImage, dir.filePath(QStringLiteral("gone.png"))}) {
            library.chooseWallpaper(path, QString(), QStringLiteral("fill"), [&isMissing](const auto& result) {
                QVERIFY(!result && result.error().problem == WallpaperProblem::NotAnImage);
                isMissing.append(result.error().isMissing);
            });
            QTRY_VERIFY(!library.busy());
        }
        QCOMPARE(isMissing, (QList<bool>{false, true}));
        QCOMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(blue));
    }

    // The first picture comes into the settings while the file of the second one is checked.
    void anOlderChoiceDoesNotEndANewerOne()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const auto red = sampleImage(dir, QStringLiteral("red.png"), QColor(0xc0, 0x30, 0x30));
        const auto blue = sampleImage(dir, QStringLiteral("blue.png"), QColor(0x30, 0x40, 0xc0));
        std::unique_ptr<AppearanceLibrary> library;
        QList<bool> results;
        const auto choose = [&library, &results](const QString& path) {
            library->chooseWallpaper(path, QString(), QStringLiteral("fill"), [&results](const auto& result) {
                results.append(result.has_value());
            });
        };
        // Before the library, which hears of the change next.
        connect(
            &store, &AppearanceStore::changed, this,
            [&choose, &blue] {
                choose(blue);
            },
            Qt::SingleShotConnection);
        library = std::make_unique<AppearanceLibrary>(&store, QString());
        choose(red);
        QTRY_COMPARE(results, (QList<bool>{true, true}));
        QCOMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(blue));
    }

    // Each one at a moment at which the library still works with the change.
    void aLibraryThatGoesAwayWithAChange()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const auto red = sampleImage(dir, QStringLiteral("red.png"), QColor(0xc0, 0x30, 0x30));
        auto library = std::make_unique<AppearanceLibrary>(&store, QString());
        library->chooseWallpaper(red, QString(), QStringLiteral("fill"), [&library](const auto& result) {
            QVERIFY(!result && result.error().problem == WallpaperProblem::Replaced);
            library.reset();
        });
        QVERIFY(store.setValue(QStringLiteral("wallpapers"), wallpaperOf(QStringLiteral("/elsewhere.png"))));
        QVERIFY(!library);

        library = std::make_unique<AppearanceLibrary>(&store, QString());
        library->chooseWallpaper(red, QString(), QStringLiteral("fill"), [&library](const auto&) {
            library.reset();
        });
        QVERIFY(!library->clearWallpaper(QString(), {}));
        QVERIFY(!library);

        library = std::make_unique<AppearanceLibrary>(&store, QString());
        connect(
            &store, &AppearanceStore::changed, this,
            [&library] {
                library.reset();
            },
            Qt::SingleShotConnection);
        library->chooseWallpaper(red, QString(), QStringLiteral("fill"), nullptr);
        QTRY_VERIFY(!library);
        QCOMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(red));
    }

    void aWallpaperThatIsNotSavedTellsWhy()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        QTemporaryDir dir;
        const QString folder = dir.filePath(QStringLiteral("config"));
        QVERIFY(QDir().mkpath(folder));
        const auto red = sampleImage(dir, QStringLiteral("red.png"), QColor(0xc0, 0x30, 0x30));
        AppearanceStore store(folder + QStringLiteral("/appearance.json"));
        AppearanceLibrary library(&store, QString());
        ReadOnlyFolder locked(folder);
        QVERIFY(locked.isSet());
        std::optional<PhosphorShellPicker::WallpaperError> error;
        library.chooseWallpaper(red, QString(), QStringLiteral("fill"), [&error](const auto& result) {
            QVERIFY(!result);
            error = result.error();
        });
        QTRY_VERIFY(error);
        QCOMPARE(error->problem, WallpaperProblem::NotSaved);
        QCOMPARE(error->saveProblem, AppearanceStore::SaveProblem::NoPermission);
    }

    // Without `replace`, no look and no file that exists changes. With it, a look keeps its ID.
    void aLookAndItsFileAreReplacedOnlyOnRequest()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const QString directory = dir.filePath(QStringLiteral("library"));
        AppearanceLibrary library(&store, directory);
        const auto radiusOf = [&library](const QString& id) {
            for (const auto& value : library.presets()) {
                if (value.toMap().value(QStringLiteral("id")).toString() == id)
                    return value.toMap()
                        .value(QStringLiteral("settings"))
                        .toMap()
                        .value(QStringLiteral("radius"))
                        .toInt();
            }
            return -1;
        };
        const auto problemOf = [](const auto& result) {
            return result ? std::nullopt : std::optional(result.error().problem);
        };
        QVERIFY(store.setValue(QStringLiteral("radius"), 12));
        const auto saved = library.storePreset(QStringLiteral("Evening"), true, true, false);
        QVERIFY(saved);
        QCOMPARE(radiusOf(*saved), 12);

        const QString file = dir.filePath(QStringLiteral("evening.json"));
        QVERIFY(library.writePresetFile(*saved, file, false));
        const auto bytesOf = [&file] {
            QFile look(file);
            return look.open(QIODevice::ReadOnly) ? look.readAll() : QByteArray();
        };
        const QByteArray exported = bytesOf();
        QVERIFY(!exported.isEmpty());

        QVERIFY(store.setValue(QStringLiteral("radius"), 16));
        QCOMPARE(problemOf(library.storePreset(QStringLiteral("EVENING"), true, true, false)),
                 PresetProblem::NameTaken);
        QCOMPARE(radiusOf(*saved), 12);
        const auto replaced = library.storePreset(QStringLiteral("EVENING"), true, true, true);
        QVERIFY(replaced);
        QCOMPARE(*replaced, *saved);
        QCOMPARE(radiusOf(*saved), 16);
        QCOMPARE(library.presets().size(), 4);

        QCOMPARE(problemOf(library.writePresetFile(*saved, file, false)), PresetProblem::FileExists);
        QCOMPARE(bytesOf(), exported);
        QCOMPARE(problemOf(library.addPresetFile(file, false)), PresetProblem::NameTaken);
        QCOMPARE(radiusOf(*saved), 16);
        const auto added = library.addPresetFile(file, true);
        QVERIFY(added);
        QCOMPARE(*added, *saved);
        QCOMPARE(radiusOf(*saved), 12);
        QVERIFY(library.writePresetFile(QStringLiteral("ember"), file, true));
        QVERIFY(bytesOf() != exported);

        // The name and the ID of an included look stay, also with `replace`.
        QCOMPARE(problemOf(library.storePreset(QStringLiteral("ember"), true, true, true)), PresetProblem::Included);
        QCOMPARE(problemOf(library.addPresetFile(file, true)), PresetProblem::Included);
        QCOMPARE(problemOf(library.deletePreset(QStringLiteral("ember"))), PresetProblem::Included);
        QCOMPARE(problemOf(library.storePreset(QString(), true, true, true)), PresetProblem::NotValid);
        QCOMPARE(problemOf(library.addPresetFile(dir.path(), true)), PresetProblem::NotValid);
        QCOMPARE(problemOf(library.addPresetFile(dir.filePath(QStringLiteral("none.json")), true)),
                 PresetProblem::NotValid);
        QCOMPARE(problemOf(library.writePresetFile(*saved, dir.path(), true)), PresetProblem::NotValid);
        QCOMPARE(problemOf(library.writePresetFile(*saved, dir.filePath(QStringLiteral("none/look.json")), true)),
                 PresetProblem::NotSaved);
        for (const auto& id : {QStringLiteral("none"), QStringLiteral("imported")}) {
            QCOMPARE(problemOf(library.writePresetFile(id, file, true)), PresetProblem::NotFound);
            QCOMPARE(problemOf(library.deletePreset(id)), PresetProblem::NotFound);
        }
        // Appearance shows neither the reasons nor the look that was read.
        QVERIFY2(library.error().isEmpty(), qPrintable(library.error()));
        QVERIFY(library.imported().isEmpty());

        // A write that fails changes nothing.
        QVERIFY(store.setValue(QStringLiteral("radius"), 20));
        // A folder in the place of the file stops each write, also one of root.
        const QString looks = directory + QStringLiteral("/presets.json");
        QVERIFY(QFile::rename(looks, looks + QStringLiteral(".good")));
        QVERIFY(QDir().mkdir(looks));
        QCOMPARE(problemOf(library.storePreset(QStringLiteral("Evening"), true, true, true)), PresetProblem::NotSaved);
        QCOMPARE(problemOf(library.deletePreset(*saved)), PresetProblem::NotSaved);
        QCOMPARE(radiusOf(*saved), 12);
        QVERIFY(QDir().rmdir(looks));
        QVERIFY(QFile::rename(looks + QStringLiteral(".good"), looks));
        QVERIFY(library.deletePreset(*saved));
        QCOMPARE(library.presets().size(), 3);
    }

    // The new functions say that the saved looks cannot be read. After the user fixed the file, a function that then
    // refuses its work leaves no old error behind.
    void aFixedFileOfLooksIsReadByTheNextCommand()
    {
        QTemporaryDir dir;
        const QString directory = dir.filePath(QStringLiteral("library"));
        const QString file = directory + QStringLiteral("/presets.json");
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        QString id;
        {
            AppearanceLibrary before(&store, directory);
            const auto saved = before.storePreset(QStringLiteral("Evening"), true, true, false);
            QVERIFY(saved);
            id = *saved;
        }
        QVERIFY(QFile::rename(file, file + QStringLiteral(".good")));
        writeFile(file, "{");
        AppearanceLibrary library(&store, directory);
        QVERIFY(!library.error().isEmpty());
        const auto problemOf = [](const auto& result) {
            return result ? std::nullopt : std::optional(result.error().problem);
        };
        const QString target = dir.filePath(QStringLiteral("look.json"));
        QCOMPARE(problemOf(library.writePresetFile(id, target, false)), PresetProblem::NotSaved);
        QCOMPARE(problemOf(library.deletePreset(id)), PresetProblem::NotSaved);
        QCOMPARE(problemOf(library.storePreset(QStringLiteral("Night"), true, true, true)), PresetProblem::NotSaved);
        AppearanceLibrary reader(&store, directory);
        QCOMPARE(problemOf(reader.refreshPresets()), PresetProblem::NotSaved);
        const qsizetype included = reader.presets().size();
        QVERIFY(QFile::remove(file));
        QVERIFY(QFile::rename(file + QStringLiteral(".good"), file));
        QVERIFY(reader.refreshPresets());
        QCOMPARE(reader.presets().size(), included + 1);
        QCOMPARE(problemOf(library.storePreset(QStringLiteral("evening"), true, true, false)),
                 PresetProblem::NameTaken);
        QVERIFY2(library.error().isEmpty(), qPrintable(library.error()));
        QVERIFY(library.writePresetFile(id, target, false));
    }

    // A handler of busyChanged that chooses again gets the result of its own choice.
    void aChoiceFromAHandlerIsNotTheOneThatEnded()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        AppearanceLibrary library(&store, QString());
        const auto red = sampleImage(dir, QStringLiteral("red.png"), QColor(0xc0, 0x30, 0x30));
        const auto blue = sampleImage(dir, QStringLiteral("blue.png"), QColor(0x30, 0x40, 0xc0));
        QStringList results;
        const auto choose = [&library, &results](const QString& name, const QString& path) {
            library.chooseWallpaper(path, QString(), QStringLiteral("fill"), [&results, name](const auto& result) {
                results.append(name + (result ? QStringLiteral(" done") : QStringLiteral(" ended")));
            });
        };
        choose(QStringLiteral("red"), red);
        const auto once = connect(
            &library, &AppearanceLibrary::busyChanged, &library,
            [&] {
                if (!library.busy() && results.isEmpty())
                    choose(QStringLiteral("blue"), blue);
            },
            Qt::SingleShotConnection);
        QVERIFY(once);
        library.cancel();
        QTRY_COMPARE(results, (QStringList{QStringLiteral("red ended"), QStringLiteral("blue done")}));
        QCOMPARE(store.values().value(QStringLiteral("wallpapers")).toMap(), wallpaperOf(blue));
    }

    // The defaults of a settings file that was never read do not replace a look of the user.
    void aLookIsNotSavedFromAFileThatWasNeverRead()
    {
        QTemporaryDir dir;
        const QString settings = dir.filePath(QStringLiteral("appearance.json"));
        const QString directory = dir.filePath(QStringLiteral("library"));
        QVariantList before;
        {
            AppearanceStore store(settings);
            QVERIFY(store.setValue(QStringLiteral("radius"), 12));
            AppearanceLibrary library(&store, directory);
            QVERIFY(library.storePreset(QStringLiteral("Evening"), true, true, false));
            before = library.presets();
        }
        writeFile(settings, "{");
        AppearanceStore store(settings);
        QVERIFY(store.neverRead());
        AppearanceLibrary library(&store, directory);
        const auto saved = library.storePreset(QStringLiteral("Evening"), true, true, true);
        QVERIFY(!saved);
        QCOMPARE(saved.error().problem, PresetProblem::NotSaved);
        QCOMPARE(saved.error().message, store.error());
        QCOMPARE(library.presets(), before);
    }

    // The user edits the file while the library runs. A save goes onto the edit and does not lose it.
    void anEditOfTheFileOfLooksStays()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const QString directory = dir.filePath(QStringLiteral("library"));
        const QString file = directory + QStringLiteral("/presets.json");
        AppearanceLibrary library(&store, directory);
        QVERIFY(library.storePreset(QStringLiteral("Evening"), true, true, false));
        const auto bytesOf = [&file] {
            QFile looks(file);
            return looks.open(QIODevice::ReadOnly) ? looks.readAll() : QByteArray();
        };
        const auto namesOf = [](const AppearanceLibrary& from) {
            QStringList names;
            for (const auto& value : from.presets()) {
                if (!value.toMap().value(QStringLiteral("builtIn")).toBool())
                    names.append(value.toMap().value(QStringLiteral("name")).toString());
            }
            return names;
        };
        const QByteArray good = bytesOf();
        const QByteArray renamed = QByteArray(good).replace("Evening", "Night");
        QVERIFY(renamed != good);

        // A valid edit.
        writeFile(file, renamed);
        QSignalSpy changed(&library, &AppearanceLibrary::presetsChanged);
        QVERIFY(library.refreshPresets());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(namesOf(library), QStringList{QStringLiteral("Night")});
        QVERIFY(library.refreshPresets());
        QCOMPARE(changed.count(), 1);

        // A look with a mistake is left out. Its correction counts at the next save.
        writeFile(file, QByteArray(good).replace("Evening", ""));
        QVERIFY(library.refreshPresets());
        QCOMPARE(namesOf(library), QStringList{});
        QVERIFY(!library.notice().isEmpty());
        writeFile(file, renamed);
        QVERIFY(library.storePreset(QStringLiteral("Morning"), true, true, false));
        QCOMPARE(namesOf(library), (QStringList{QStringLiteral("Night"), QStringLiteral("Morning")}));
        QVERIFY2(library.notice().isEmpty(), qPrintable(library.notice()));
        AppearanceLibrary later(&store, directory);
        QCOMPARE(namesOf(later), namesOf(library));

        // A file that breaks is not written over, and the looks stay.
        writeFile(file, "{");
        const auto saved = library.storePreset(QStringLiteral("Noon"), true, true, false);
        QVERIFY(!saved);
        QCOMPARE(saved.error().problem, PresetProblem::NotSaved);
        QCOMPARE(bytesOf(), QByteArray("{"));
        QCOMPARE(namesOf(library).size(), 2);

        // Without the file, the next save writes the looks again.
        QVERIFY(QFile::remove(file));
        QVERIFY(library.storePreset(QStringLiteral("Noon"), true, true, false));
        AppearanceLibrary last(&store, directory);
        QCOMPARE(namesOf(last).size(), 3);
    }

    // An export has the look as it is in the file, and a look that the library has goes out while the file is broken.
    void anExportHasTheEditOfTheFile()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const QString directory = dir.filePath(QStringLiteral("library"));
        const QString file = directory + QStringLiteral("/presets.json");
        const QString target = dir.filePath(QStringLiteral("look.json"));
        AppearanceLibrary library(&store, directory);
        const auto id = library.storePreset(QStringLiteral("Evening"), true, true, false);
        QVERIFY(id);
        const auto read = [](const QString& path) {
            QFile from(path);
            return from.open(QIODevice::ReadOnly) ? from.readAll() : QByteArray();
        };
        writeFile(file, read(file).replace("Evening", "Night"));
        const QUrl dialogTarget = QUrl::fromLocalFile(dir.filePath(QStringLiteral("dialog.json")));
        QVERIFY(library.exportPreset(*id, dialogTarget));
        QVERIFY(read(dialogTarget.toLocalFile()).contains("Night"));
        writeFile(file, read(file).replace("Night", "Dusk"));
        QVERIFY(library.writePresetFile(*id, target, false));
        QVERIFY(read(target).contains("Dusk"));
        writeFile(file, "{");
        QVERIFY(library.writePresetFile(*id, target, true));
        QVERIFY(read(target).contains("Dusk"));
        QVERIFY(library.exportPreset(*id, dialogTarget));
        writeFile(file, R"({"version": 1, "presets": []})");
        const auto gone = library.writePresetFile(*id, target, true);
        QVERIFY(!gone);
        QCOMPARE(gone.error().problem, PresetProblem::NotFound);
        QVERIFY(!library.exportPreset(*id, dialogTarget));
    }

    // An edit of the file does not clear an error about something else.
    void anEditOfTheFileKeepsAnotherError()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const QString directory = dir.filePath(QStringLiteral("library"));
        AppearanceLibrary library(&store, directory);
        QVERIFY(library.storePreset(QStringLiteral("Evening"), true, true, false));
        QVERIFY(!library.previewPreset(QStringLiteral("no-look"), true, true));
        const QString error = library.error();
        QVERIFY(!error.isEmpty());
        writeFile(directory + QStringLiteral("/presets.json"), R"({"version": 1, "presets": []})");
        const auto withoutEvening = library.presets().size() - 1;
        QVERIFY(library.refreshPresets());
        QCOMPARE(library.presets().size(), withoutEvening);
        QCOMPARE(library.error(), error);

        // Also when the file was broken in between.
        writeFile(directory + QStringLiteral("/presets.json"), "{");
        QVERIFY(!library.refreshPresets());
        QVERIFY(library.error() != error);
        QVERIFY(!library.previewPreset(QStringLiteral("no-look"), true, true));
        writeFile(directory + QStringLiteral("/presets.json"), R"({"version": 1, "presets": []})");
        QVERIFY(library.refreshPresets());
        QCOMPARE(library.error(), error);

        // The error about the file goes away with its correction.
        writeFile(directory + QStringLiteral("/presets.json"), "{");
        QVERIFY(!library.refreshPresets());
        writeFile(directory + QStringLiteral("/presets.json"), R"({"version": 1, "presets": []})");
        QVERIFY(library.refreshPresets());
        QCOMPARE(library.error(), QString());
    }

    // The copy that the notice promises comes also when the user breaks and then removes the file.
    void theCopyOfBadLooksOutlivesTheFile()
    {
        QTemporaryDir dir;
        AppearanceStore store(dir.filePath(QStringLiteral("appearance.json")));
        const QString directory = dir.filePath(QStringLiteral("library"));
        const QString file = directory + QStringLiteral("/presets.json");
        const QByteArray bad = R"({"version": 1, "presets": [{"id": "wrong", "name": "Lost"}]})";
        QVERIFY(QDir().mkpath(directory));
        writeFile(file, bad);
        AppearanceLibrary library(&store, directory);
        const QString notice = library.notice();
        QVERIFY(!notice.isEmpty());
        writeFile(file, "{");
        QVERIFY(!library.storePreset(QStringLiteral("Evening"), true, true, false));
        QCOMPARE(library.notice(), notice);
        QVERIFY(QDir(directory).removeRecursively());
        QVERIFY(library.storePreset(QStringLiteral("Evening"), true, true, false));
        const QDir folder(directory);
        const auto copies = folder.entryList({QStringLiteral("presets.json.*.bak")});
        QCOMPARE(copies.size(), 1);
        QFile copy(folder.filePath(copies.constFirst()));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), bad);
    }
};
QTEST_MAIN(TestAppearanceLibrary)
#include "test_appearancelibrary.moc"
