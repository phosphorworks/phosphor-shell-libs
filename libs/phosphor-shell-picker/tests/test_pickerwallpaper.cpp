// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// WallpaperSurface against a fake service with WallpaperService's method names:
// it follows the fake's effective path for its screen, crossfading only once
// the incoming image is Ready and dropping a request that fails. Also covers
// the Appearance pages: each of them changes the store and shows what it has.

#include <PhosphorShell/PanelWindow.h>
#include <PhosphorShell/ShellEngine.h>
#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorShellPicker/AppearanceLibrary.h>
#include <PhosphorShellPicker/ThemePresets.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QAccessible>
#include <QDir>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QScreen>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

// WallpaperService's surface as WallpaperSurface sees it.
class FakeWallpaperService : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    Q_INVOKABLE QString effectivePath(const QString& screenName) const
    {
        const QString preview =
            m_preview.contains(screenName) ? m_preview.value(screenName) : m_preview.value(QString());
        if (!preview.isEmpty()) {
            return preview;
        }
        return m_configured.contains(screenName) ? m_configured.value(screenName) : m_configured.value(QString());
    }

    Q_INVOKABLE bool setPath(const QString& path, const QString& screenName)
    {
        if (screenName.isEmpty()) {
            m_configured.clear();
        }
        m_configured.insert(screenName, path);
        Q_EMIT effectivePathChanged(screenName);
        return true;
    }

    Q_INVOKABLE bool setPreview(const QString& path, const QString& screenName)
    {
        m_preview.insert(screenName, path);
        Q_EMIT effectivePathChanged(screenName);
        return true;
    }

    Q_INVOKABLE void clearPreview(const QString& screenName)
    {
        if (screenName.isEmpty()) {
            m_preview.clear();
        } else {
            m_preview.remove(screenName);
        }
        Q_EMIT effectivePathChanged(screenName);
    }

Q_SIGNALS:
    void effectivePathChanged(const QString& screenName);

private:
    QHash<QString, QString> m_configured;
    QHash<QString, QString> m_preview;
};

namespace {

// Builds one object from `source` under `import Phosphor.Picker`.
QObject* build(QQmlEngine& engine, const char* source)
{
    QQmlComponent component(&engine);
    component.setData(QByteArray("import Phosphor.Picker\n") + source, QUrl(QStringLiteral("qrc:/test.qml")));
    if (component.status() != QQmlComponent::Ready) {
        qWarning() << component.errorString();
        return nullptr;
    }
    return component.create();
}

// The item named `name` in the item tree under `root`: a delegate of a
// Repeater is a child item, not always a child object.
QQuickItem* itemNamed(QQuickItem* root, const QString& name)
{
    if (root->objectName() == name)
        return root;
    for (QQuickItem* child : root->childItems()) {
        if (QQuickItem* found = itemNamed(child, name))
            return found;
    }
    return nullptr;
}

} // namespace

class TestPickerWallpaper : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void paletteBrowserLoadsFixtureLibrary()
    {
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        std::unique_ptr<QObject> browser(build(engine, "AppearancePalettes { width: 900 }"));
        QVERIFY(browser);
        auto* presets = browser->findChild<PhosphorShellPicker::ThemePresets*>();
        QVERIFY(presets);
        presets->setDirectory(QDir(QStringLiteral(PHOSPHOR_PICKER_FIXTURES)).filePath(QStringLiteral("palettes")));
        presets->rescan();
        QCOMPARE(presets->count(), 7);
        QQmlExpression visible(engine.rootContext(), browser.get(), QStringLiteral("entries.length"));
        QCOMPARE(visible.evaluate().toInt(), 5);
        // The default palette is the current one, and each press makes its palette the current one.
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        const auto saved = store->values();
        const auto restore = qScopeGuard([store, saved] {
            store->setValues(saved);
        });
        QVERIFY(store->setValues(PhosphorTheme::AppearanceStore::defaults()));
        auto* page = qobject_cast<QQuickItem*>(browser.get());
        for (const auto& id : {QStringLiteral("spectrum"), QStringLiteral("midnight"), QStringLiteral("ember-bright"),
                               QStringLiteral("paper"), QStringLiteral("fjord")}) {
            auto* tile = itemNamed(page, QStringLiteral("palette-") + id);
            QVERIFY2(tile, qPrintable(id));
            QCOMPARE(tile->property("chosen").toBool(), id == QLatin1String("spectrum"));
        }
        // The colors of the Ember preset are in the list only while the shell uses them.
        QVERIFY(!itemNamed(page, QStringLiteral("palette-ember")));
        QVERIFY(store->applyPreset(QStringLiteral("ember")));
        QVERIFY(itemNamed(page, QStringLiteral("palette-ember"))->property("chosen").toBool());
        QVERIFY(QMetaObject::invokeMethod(itemNamed(page, QStringLiteral("palette-paper")), "clicked"));
        QCOMPARE(store->values().value(QStringLiteral("palette")).toString(), QStringLiteral("paper"));
        QVERIFY(store->light());
        QVERIFY(itemNamed(page, QStringLiteral("palette-paper"))->property("chosen").toBool());
        // A saved palette in use has a tile, also when its file is gone.
        QVERIFY(store->setLibraryPalette(QStringLiteral("Gone"),
                                         {{QStringLiteral("surface"), QStringLiteral("#101418")},
                                          {QStringLiteral("primary"), QStringLiteral("#8ab4f8")}}));
        auto* gone = itemNamed(page, QStringLiteral("palette-saved:Gone"));
        QVERIFY(gone);
        QVERIFY(gone->property("chosen").toBool());
        QVERIFY(presets->presets().first().toMap().value(QStringLiteral("builtIn")).toBool());
        QVERIFY(!presets->presets().last().toMap().value(QStringLiteral("builtIn")).toBool());
        QVERIFY2(warnings.isEmpty(), "palette browser emitted QML warnings");
    }

    // The swatches of the wallpaper page are the colors that the shell takes
    // from the shown wallpaper: the stops of the shell when it uses the
    // matugen palette of that wallpaper, else the roles of that palette.
    void wallpaperSwatchesAreTheStopsOfItsScheme()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("wall.png"));
        QImage image(32, 32, QImage::Format_RGB32);
        image.fill(QColor(QStringLiteral("#285e31")));
        QVERIFY(image.save(path));
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        const QVariantMap tokens{{QStringLiteral("background"), QStringLiteral("#0f1416")},
                                 {QStringLiteral("primary"), QStringLiteral("#85d2e7")},
                                 {QStringLiteral("secondary"), QStringLiteral("#b2cbd3")},
                                 {QStringLiteral("tertiary"), QStringLiteral("#bfc4eb")},
                                 {QStringLiteral("source_color"), QStringLiteral("#4c8b9b")},
                                 {QStringLiteral("on_surface"), QStringLiteral("#dee3e5")}};
        const auto restore = qScopeGuard([store, saved = store->values()] {
            store->setValues(saved);
        });
        auto values = store->values();
        values[QStringLiteral("wallpapers")] = QVariantMap{
            {QString(), QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("fit"), QStringLiteral("fill")}}}};
        values[QStringLiteral("palette")] = QStringLiteral("wallpaper");
        values[QStringLiteral("wallpaperColors")] = QVariantList{QStringLiteral("#ff0000"), QStringLiteral("#00ff00"),
                                                                 QStringLiteral("#0000ff"), QStringLiteral("#ffff00")};
        values[QStringLiteral("wallpaperPalette")] =
            QVariantMap{{QStringLiteral("dark"), tokens},
                        {QStringLiteral("light"), tokens},
                        {QStringLiteral("path"), path},
                        {QStringLiteral("scheme"), QStringLiteral("auto")},
                        {QStringLiteral("type"), QStringLiteral("tonal-spot")}};
        QVERIFY2(store->setValues(values), qPrintable(store->error()));

        QQmlEngine engine;
        std::unique_ptr<QObject> page(build(engine,
                                            "import QtQuick\n"
                                            "import Phosphor.Theme\n"
                                            "AppearanceWallpaper {\n"
                                            "    property var shellStops: Appearance.stops\n"
                                            "    property string primary: Appearance.primaryWallpaper\n"
                                            "    width: 900\n"
                                            "    controller: QtObject {\n"
                                            "        property string selectedScreen: \"\"\n"
                                            "        property bool linked: true\n"
                                            "        property string page: \"\"\n"
                                            "        property var screens: []\n"
                                            "        property bool desktopPreview: false\n"
                                            "    }\n"
                                            "}\n"));
        QVERIFY(page);
        const auto check = [&](const QByteArray& expression) {
            QQmlExpression e(engine.rootContext(), page.get(), QString::fromUtf8(expression));
            const bool result = e.evaluate().toBool();
            if (e.hasError())
                qWarning() << e.error();
            return result;
        };
        QVERIFY(check("colors.length === 4 && colors.every((c, i) => Qt.colorEqual(c, shellStops[i]))"));
        QVERIFY(check("!Qt.colorEqual(colors[0], \"#ff0000\")"));

        // Another palette shows the roles of the scheme.
        values[QStringLiteral("palette")] = QStringLiteral("spectrum");
        QVERIFY(store->setValues(values));
        QVERIFY(check("Qt.colorEqual(colors[0], \"#85d2e7\") && Qt.colorEqual(colors[3], \"#4c8b9b\")"));
        QVERIFY(check("primary === \"" + path.toUtf8() + "\""));

        // Without a scheme of this wallpaper, the colors of the image.
        values[QStringLiteral("wallpaperPalette")] = QVariantMap{};
        QVERIFY(store->setValues(values));
        QVERIFY(check("Qt.colorEqual(colors[0], \"#ff0000\")"));
    }

    // The two forms of the picture list show the same current picture. The check marks the picture that
    // the desktop has without the preview.
    void theWallpaperPageMovesThroughThePictures()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("mine.png"));
        QImage image(32, 18, QImage::Format_RGB32);
        image.fill(QColor(QStringLiteral("#285e31")));
        QVERIFY(image.save(path));
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        const auto saved = store->values();
        const auto restore = qScopeGuard([store, saved] {
            store->endPreview();
            store->setValues(saved);
        });
        QVERIFY(store->setValues(PhosphorTheme::AppearanceStore::defaults()));
        QVERIFY(store->setWallpaper(path, QString(), QStringLiteral("fill")));
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        QQuickWindow window;
        window.resize(700, 500);
        std::unique_ptr<QObject> page(build(engine,
                                            "import QtQuick\n"
                                            "AppearanceWallpaper {\n"
                                            "    width: 684\n"
                                            "    fallbackWallpaper: Component { Item {} }\n"
                                            "    controller: QtObject {\n"
                                            "        property string selectedScreen: \"A\"\n"
                                            "        property bool linked: true\n"
                                            "        property var screens: [\n"
                                            "            { value: \"A\", x: 0, y: 0, width: 1920, height: 1080 },\n"
                                            "            { value: \"B\", x: 1920, y: 0, width: 1280, height: 1024 }]\n"
                                            "    }\n"
                                            "}\n"));
        QVERIFY(page);
        auto* item = qobject_cast<QQuickItem*>(page.get());
        item->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto picture = [item](const QString& path) {
            return itemNamed(item, QStringLiteral("picture-") + path);
        };
        QCOMPARE(page->property("current").toString(), path);
        QVERIFY(picture(path) && picture(path)->property("chosen").toBool());
        QCOMPARE(itemNamed(item, QStringLiteral("wallpaperSize"))->property("text").toString(),
                 QStringLiteral("32 × 18"));
        // An arrow key previews the next picture, and the check stays.
        QVERIFY(store->beginPreview());
        auto* list = itemNamed(item, QStringLiteral("wallpaperPictures"));
        QVERIFY(list);
        list->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(&window, Qt::Key_Right);
        QTRY_VERIFY(!store->values()
                         .value(QStringLiteral("wallpapers"))
                         .toMap()
                         .value(QString())
                         .toMap()
                         .contains(QStringLiteral("path"))
                    || page->property("current").toString() != path);
        QVERIFY(picture(path)->property("chosen").toBool());
        QVERIFY(!picture(path)->property("isCurrent").toBool());
        store->revertPreview();
        QTRY_COMPARE(page->property("current").toString(), path);
        // The library has every picture, also the ones that a search finds. Down opens it and Up goes back.
        list->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(&window, Qt::Key_Down);
        QCOMPARE(page->property("view").toString(), QStringLiteral("library"));
        QTest::keyClick(&window, Qt::Key_Up);
        QCOMPARE(page->property("view").toString(), QStringLiteral("ribbon"));
        QVERIFY(QMetaObject::invokeMethod(itemNamed(item, QStringLiteral("wallpaperView")), "clicked"));
        QCOMPARE(page->property("view").toString(), QStringLiteral("library"));
        // A press on a screen chooses it, and the link gives each screen the same picture again.
        auto* controller = page->property("controller").value<QObject*>();
        QVERIFY(QMetaObject::invokeMethod(itemNamed(item, QStringLiteral("screen-B")), "clicked"));
        QVERIFY(!controller->property("linked").toBool());
        QCOMPARE(controller->property("selectedScreen").toString(), QStringLiteral("B"));
        // The options have the position and the colors.
        QVERIFY(QMetaObject::invokeMethod(itemNamed(item, QStringLiteral("wallpaperOptions")), "clicked"));
        QVERIFY(page->property("options").toBool());
        QVERIFY(QMetaObject::invokeMethod(itemNamed(item, QStringLiteral("colorsFromPicture")), "toggled",
                                          Q_ARG(bool, true)));
        QCOMPARE(store->values().value(QStringLiteral("palette")).toString(), QStringLiteral("wallpaper"));
        QVERIFY(QMetaObject::invokeMethod(itemNamed(item, QStringLiteral("colorsFromPicture")), "toggled",
                                          Q_ARG(bool, false)));
        QCOMPARE(store->values().value(QStringLiteral("palette")).toString(), QStringLiteral("spectrum"));
        // Escape goes back to the pictures and does not close the window.
        QTest::keyClick(&window, Qt::Key_Escape);
        QVERIFY(!page->property("options").toBool());
        QCOMPARE(store->values().value(QStringLiteral("palette")).toString(), QStringLiteral("spectrum"));
        QVERIFY(QMetaObject::invokeMethod(itemNamed(item, QStringLiteral("wallpaperBack")), "clicked"));
        QVERIFY(!page->property("options").toBool());
        QVERIFY2(warnings.isEmpty(), "the Wallpaper page emitted QML warnings");
    }

    // A preview shows the picture of the host only while it has no picture of
    // its own.
    void aPreviewWithNoPictureShowsTheOneOfTheHost()
    {
        QQmlEngine engine;
        std::unique_ptr<QObject> image(build(engine,
                                             "import QtQuick\n"
                                             "LookImage {\n"
                                             "    width: 60\n"
                                             "    height: 40\n"
                                             "    fallback: Component { Item { objectName: \"hostPicture\" } }\n"
                                             "}\n"));
        QVERIFY(image);
        auto* item = qobject_cast<QQuickItem*>(image.get());
        QVERIFY(item);
        QVERIFY(itemNamed(item, QStringLiteral("hostPicture")));
        QVERIFY(image->setProperty("path", QStringLiteral("/nonexistent/picture.png")));
        QTRY_VERIFY(!itemNamed(item, QStringLiteral("hostPicture")));
    }

    // The error of the system mode is of no use to a shell that does not
    // follow the system.
    void theSystemModeErrorShowsOnlyForThatMode()
    {
        QQmlEngine engine;
        QQuickWindow window;
        std::unique_ptr<QObject> page(
            build(engine,
                  "import QtQuick\n"
                  "AppearanceStyle {\n"
                  "    width: 900\n"
                  "    controller: QtObject {\n"
                  "        property string selectedScreen: \"\"\n"
                  "        property string page: \"style\"\n"
                  "    }\n"
                  "    property string mode: \"dark\"\n"
                  "    colorMode: ({ mode: mode, systemAvailable: false, error: \"No system mode\" })\n"
                  "}\n"));
        QVERIFY(page);
        auto* item = qobject_cast<QQuickItem*>(page.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        auto* error = itemNamed(item, QStringLiteral("colorModeError"));
        QVERIFY(error);
        QVERIFY(!error->isVisible());
        QVERIFY(page->setProperty("mode", QStringLiteral("system")));
        QVERIFY(error->isVisible());
    }

    // The Style page gives each of its settings to the store. The mode is not
    // the material, and the gap shows only for a compositor that has it.
    void theStylePageChangesTheSettings()
    {
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        const auto saved = store->values();
        const auto restore = qScopeGuard([store, saved] {
            store->setValues(saved);
        });
        QVERIFY(store->setValues(PhosphorTheme::AppearanceStore::defaults()));
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        std::unique_ptr<QObject> page(build(engine,
                                            "import QtQuick\n"
                                            "AppearanceStyle {\n"
                                            "    width: 700\n"
                                            "    controller: QtObject {\n"
                                            "        property string selectedScreen: \"\"\n"
                                            "        property string page: \"style\"\n"
                                            "    }\n"
                                            "}\n"));
        QVERIFY(page);
        auto* item = qobject_cast<QQuickItem*>(page.get());
        const auto value = [store](const char* key) {
            return store->values().value(QString::fromLatin1(key)).toString();
        };
        const auto pick = [item](const QString& row, const QVariant& choice) {
            auto* target = itemNamed(item, row);
            QVERIFY2(target, qPrintable(row));
            QVERIFY(QMetaObject::invokeMethod(target, "picked", Q_ARG(QVariant, choice)));
        };
        pick(QStringLiteral("colorModeRow"), QStringLiteral("light"));
        QCOMPARE(value("colorMode"), QStringLiteral("light"));
        QCOMPARE(value("material"), QStringLiteral("glass"));
        QCOMPARE(itemNamed(item, QStringLiteral("colorModeRow"))->property("value").toString(),
                 QStringLiteral("light"));
        // Without a host that follows the system, there are two modes. Paper
        // is no material.
        QCOMPARE(itemNamed(item, QStringLiteral("colorModeRow"))->property("options").toList().size(), 2);
        // The three materials. Paper is the opaque one of the light mode.
        const auto material = [item](const char* id) {
            return itemNamed(item, QStringLiteral("material-") + QString::fromLatin1(id));
        };
        QVERIFY(material("glass")->property("on").toBool());
        QVERIFY(QMetaObject::invokeMethod(material("solid"), "clicked"));
        QCOMPARE(value("material"), QStringLiteral("solid"));
        QCOMPARE(value("colorMode"), QStringLiteral("dark"));
        QVERIFY(material("solid")->property("on").toBool());
        QVERIFY(QMetaObject::invokeMethod(material("paper"), "clicked"));
        QCOMPARE(value("material"), QStringLiteral("solid"));
        QCOMPARE(value("colorMode"), QStringLiteral("light"));
        QVERIFY(material("paper")->property("on").toBool());
        QVERIFY(!material("solid")->property("on").toBool());
        QVERIFY(QMetaObject::invokeMethod(material("glass"), "clicked"));
        QCOMPARE(value("material"), QStringLiteral("glass"));
        QCOMPARE(value("colorMode"), QStringLiteral("light"));
        // The source of the palette. The library goes back to the palette that the user chose there.
        QSignalSpy savedPalettes(page.get(), SIGNAL(savedPalettesRequested()));
        QVERIFY(store->choosePalette(QStringLiteral("ember")));
        QCOMPARE(itemNamed(item, QStringLiteral("paletteRow"))->property("value").toString(),
                 QStringLiteral("library"));
        pick(QStringLiteral("paletteRow"), QStringLiteral("wallpaper"));
        QCOMPARE(value("palette"), QStringLiteral("wallpaper"));
        pick(QStringLiteral("paletteRow"), QStringLiteral("library"));
        QCOMPARE(value("palette"), QStringLiteral("ember"));
        // With no saved palette, Custom shows the list of them and changes nothing.
        pick(QStringLiteral("paletteRow"), QStringLiteral("custom"));
        QCOMPARE(savedPalettes.count(), 1);
        QCOMPARE(value("palette"), QStringLiteral("ember"));
        auto* accents = itemNamed(item, QStringLiteral("accentColors"));
        QVERIFY(accents);
        QVERIFY(QMetaObject::invokeMethod(itemNamed(accents, QStringLiteral("swatch-purple")), "clicked"));
        QCOMPARE(value("accent"), QStringLiteral("purple"));
        auto* gap = itemNamed(item, QStringLiteral("windowGapRow"));
        QVERIFY(gap);
        QVERIFY(!gap->isVisible());
        QVERIFY(page->setProperty("windowGapAvailable", true));
        QVERIFY(gap->isVisible());
        auto* swatch = itemNamed(itemNamed(item, QStringLiteral("focusColors")), QStringLiteral("swatch-2"));
        QVERIFY(swatch);
        QVERIFY(QMetaObject::invokeMethod(swatch, "clicked"));
        QCOMPARE(store->values().value(QStringLiteral("focusStop")).toInt(), 2);
        QVERIFY(swatch->property("on").toBool());
        QVERIFY2(warnings.isEmpty(), "the Style page emitted QML warnings");
    }

    // The Bar page changes the part of the bar that the user selected.
    void theBarPageMovesWidgets()
    {
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        const auto saved = store->values();
        const auto restore = qScopeGuard([store, saved] {
            store->setValues(saved);
        });
        QVERIFY(store->setValues(PhosphorTheme::AppearanceStore::defaults()));
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        std::unique_ptr<QObject> page(build(engine,
                                            "import QtQuick\n"
                                            "AppearanceBar {\n"
                                            "    width: 700\n"
                                            "    availableWidgets: [\"clock\", \"media\", \"power\", \"appstrip\"]\n"
                                            "    barPreview: Item { property string part: \"\"; objectName: \"bar\" }\n"
                                            "    controller: QtObject {\n"
                                            "        property string selectedScreen: \"\"\n"
                                            "        property string chosenWidget: \"\"\n"
                                            "        property var screens: []\n"
                                            "    }\n"
                                            "}\n"));
        QVERIFY(page);
        auto* item = qobject_cast<QQuickItem*>(page.get());
        const auto widgets = [&page](const QString& part) {
            QVariant result;
            QMetaObject::invokeMethod(page.get(), "widgetsOf", Q_RETURN_ARG(QVariant, result), Q_ARG(QString, part));
            return result.toStringList();
        };
        QCOMPARE(page->property("part").toString(), QStringLiteral("left"));
        auto* choice = itemNamed(item, QStringLiteral("barPart"));
        QVERIFY(choice);
        QVERIFY(QMetaObject::invokeMethod(choice, "picked", Q_ARG(QVariant, QStringLiteral("right"))));
        QCOMPARE(page->property("part").toString(), QStringLiteral("right"));
        // The picture of the bar marks the same part.
        auto* bar = itemNamed(item, QStringLiteral("bar"));
        QVERIFY(bar);
        QCOMPARE(bar->property("part").toString(), QStringLiteral("right"));
        QVERIFY(widgets(QStringLiteral("right")).contains(QLatin1String("power")));
        auto* remove = itemNamed(item, QStringLiteral("remove-power"));
        QVERIFY(remove);
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QVERIFY(!widgets(QStringLiteral("right")).contains(QLatin1String("power")));
        // The widget is in the list of the ones to add, and comes back at the end.
        auto* menu = itemNamed(item, QStringLiteral("addWidgetMenu"));
        QVERIFY(menu);
        QVERIFY(QMetaObject::invokeMethod(menu, "triggered", Q_ARG(QString, QStringLiteral("power")),
                                          Q_ARG(QVariant, QVariant())));
        QCOMPARE(widgets(QStringLiteral("right")).last(), QStringLiteral("power"));
        // A widget moves to another part, to the end of it.
        auto* move = itemNamed(item, QStringLiteral("move-power"));
        QVERIFY(move);
        QVERIFY(QMetaObject::invokeMethod(move, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(menu, "triggered", Q_ARG(QString, QStringLiteral("to-left")),
                                          Q_ARG(QVariant, QVariant())));
        QCOMPARE(widgets(QStringLiteral("left")).last(), QStringLiteral("power"));
        QVERIFY(!widgets(QStringLiteral("right")).contains(QLatin1String("power")));
        QCOMPARE(page->property("part").toString(), QStringLiteral("right"));
        // A move down by one place.
        const auto before = widgets(QStringLiteral("right"));
        auto* list = itemNamed(item, QStringLiteral("barWidgets"));
        QVERIFY(list);
        auto model = list->property("model").toList();
        model.move(0, 1);
        QVERIFY(list->setProperty("model", model));
        QVERIFY(QMetaObject::invokeMethod(list, "moved", Q_ARG(int, 0), Q_ARG(int, 1)));
        auto after = before;
        after.move(0, 1);
        QCOMPARE(widgets(QStringLiteral("right")), after);
        // The settings of a widget are with the part that has it.
        auto* status = itemNamed(item, QStringLiteral("statusCard"));
        QVERIFY(status && status->property("visible").toBool());
        const auto policy = [store](const char* setting, const char* key) {
            return store->values()
                .value(QString::fromLatin1(setting))
                .toMap()
                .value(QString::fromLatin1(key))
                .toString();
        };
        // Off and on again gives the default of the icon back.
        const QString bluetooth = policy("statusVisibility", "bluetooth");
        for (const bool on : {false, true})
            QVERIFY(QMetaObject::invokeMethod(itemNamed(item, QStringLiteral("status-bluetooth")), "toggled",
                                              Q_ARG(bool, on)));
        QCOMPARE(bluetooth, QStringLiteral("auto"));
        QCOMPARE(policy("statusVisibility", "bluetooth"), bluetooth);
        QVERIFY(
            QMetaObject::invokeMethod(itemNamed(item, QStringLiteral("status-wifi")), "toggled", Q_ARG(bool, false)));
        QCOMPARE(policy("statusVisibility", "wifi"), QStringLiteral("hidden"));
        auto* tray = itemNamed(item, QStringLiteral("trayCard"));
        QVERIFY(tray && !tray->property("visible").toBool());
        QVERIFY(page->setProperty("trayApps",
                                  QVariantList{QVariantMap{{QStringLiteral("key"), QStringLiteral("steam")},
                                                           {QStringLiteral("text"), QStringLiteral("Steam")}}}));
        QVERIFY(tray->property("visible").toBool());
        QVERIFY(
            QMetaObject::invokeMethod(itemNamed(item, QStringLiteral("tray-steam")), "toggled", Q_ARG(bool, false)));
        QCOMPARE(policy("trayVisibility", "steam"), QStringLiteral("hidden"));
        auto* numbers = itemNamed(item, QStringLiteral("numbersRow"));
        QVERIFY(QMetaObject::invokeMethod(numbers, "picked", Q_ARG(QString, QStringLiteral("memory"))));
        QCOMPARE(store->values().value(QStringLiteral("statsMetrics")).toStringList(),
                 QStringList(QStringLiteral("memory")));
        QVERIFY(QMetaObject::invokeMethod(choice, "picked", Q_ARG(QVariant, QStringLiteral("left"))));
        QVERIFY(!status->property("visible").toBool());
        QVERIFY2(warnings.isEmpty(), "the Bar page emitted QML warnings");
    }

    // Each page of the workspace loads, and the footer shows only during a
    // preview that changes something.
    void theFooterShowsOnlyDuringAPreview()
    {
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        const auto saved = store->values();
        const auto restore = qScopeGuard([store, saved] {
            store->endPreview();
            store->setValues(saved);
        });
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        QQuickWindow window;
        window.resize(1100, 800);
        std::unique_ptr<QObject> page(build(engine,
                                            "import QtQuick\n"
                                            "AppearanceWorkspace {\n"
                                            "    width: 1060\n"
                                            "    height: 760\n"
                                            "    controller: QtObject {\n"
                                            "        property string selectedScreen: \"\"\n"
                                            "        property string chosenWidget: \"\"\n"
                                            "        property bool linked: true\n"
                                            "        property var screens: []\n"
                                            "        property string page: \"wallpaper\"\n"
                                            "        property var scrollPositions: ({})\n"
                                            "        property bool desktopPreview: false\n"
                                            "        property bool closePending: false\n"
                                            "        function hide() {}\n"
                                            "        function apply() {}\n"
                                            "    }\n"
                                            "}\n"));
        QVERIFY(page);
        auto* item = qobject_cast<QQuickItem*>(page.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* controller = page->property("controller").value<QObject*>();
        auto* title = itemNamed(item, QStringLiteral("appearanceTitle"));
        auto* nav = itemNamed(item, QStringLiteral("appearanceNav"));
        auto* footer = itemNamed(item, QStringLiteral("appearanceFooter"));
        QVERIFY(title && nav && footer);
        QStringList titles;
        for (const auto& id : {QStringLiteral("wallpaper"), QStringLiteral("style"), QStringLiteral("palettes"),
                               QStringLiteral("bar"), QStringLiteral("dock"), QStringLiteral("presets")}) {
            QVERIFY(QMetaObject::invokeMethod(nav, "picked", Q_ARG(QString, id)));
            QCOMPARE(controller->property("page").toString(), id);
            QCoreApplication::processEvents();
            QVERIFY(!titles.contains(title->property("text").toString()));
            titles.append(title->property("text").toString());
        }
        QVERIFY(store->beginPreview());
        QVERIFY(!footer->isVisible());
        QVERIFY(store->setValue(QStringLiteral("radius"), 11));
        QVERIFY(footer->isVisible());
        // The preview can end while a button of the footer has the focus.
        auto* button = footer->nextItemInFocusChain(true);
        QVERIFY(button && footer->isAncestorOf(button));
        button->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(footer->hasFocus());
        store->revertPreview();
        QVERIFY(!footer->isVisible());
        QVERIFY(!footer->hasFocus());
        QVERIFY(nav->hasFocus());
        // "Colors from the picture" off goes back to the saved palette, also after another page showed.
        QVERIFY(store->setLibraryPalette(QStringLiteral("Mine"),
                                         {{QStringLiteral("surface"), QStringLiteral("#101420")},
                                          {QStringLiteral("primary"), QStringLiteral("#88aaff")}}));
        QVERIFY(store->choosePaletteSource(QStringLiteral("wallpaper")));
        QVERIFY(QMetaObject::invokeMethod(nav, "picked", Q_ARG(QString, QStringLiteral("dock"))));
        QVERIFY(QMetaObject::invokeMethod(nav, "picked", Q_ARG(QString, QStringLiteral("wallpaper"))));
        auto* colors = itemNamed(item, QStringLiteral("colorsFromPicture"));
        QVERIFY(colors && colors->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(colors, "toggled", Q_ARG(bool, false)));
        QCOMPARE(store->values().value(QStringLiteral("palette")).toString(), QStringLiteral("library"));
        QVERIFY2(warnings.isEmpty(), "the workspace emitted QML warnings");
    }

    // Escape asks about the changes, and the user still holds the key when the question has the focus.
    void aHeldEscapeAsksOnce()
    {
        // It loads no shell. Its rule for a held Escape applies to each window of the program.
        const PhosphorShell::ShellEngine shell({});
        QQmlEngine engine;
        QQuickWindow window;
        window.resize(1100, 800);
        std::unique_ptr<QObject> page(build(engine,
                                            "import QtQuick\n"
                                            "AppearanceWorkspace {\n"
                                            "    width: 1060\n"
                                            "    height: 760\n"
                                            "    controller: QtObject {\n"
                                            "        property string selectedScreen: \"\"\n"
                                            "        property string chosenWidget: \"\"\n"
                                            "        property bool linked: true\n"
                                            "        property var screens: []\n"
                                            "        property string page: \"style\"\n"
                                            "        property var scrollPositions: ({})\n"
                                            "        property bool desktopPreview: false\n"
                                            "        property bool closePending: false\n"
                                            "        property int asked: 0\n"
                                            "        property int kept: 0\n"
                                            "        function hide() { asked++; closePending = true; }\n"
                                            "        function keepEditing() { kept++; closePending = false; }\n"
                                            "        function apply() {}\n"
                                            "    }\n"
                                            "}\n"));
        QVERIFY(page);
        auto* item = qobject_cast<QQuickItem*>(page.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        item->forceActiveFocus();
        auto* controller = page->property("controller").value<QObject*>();
        const auto send = [&window](QEvent::Type type, bool isRepeat) {
            QKeyEvent event(type, Qt::Key_Escape, Qt::NoModifier, {}, isRepeat);
            QCoreApplication::sendEvent(&window, &event);
        };
        const auto hold = [&send, &window] {
            const QQuickItem* const before = window.activeFocusItem();
            send(QEvent::KeyPress, false);
            // The focus moves to the question, or back to the page.
            const bool moved = QTest::qWaitFor([&window, before] {
                return window.activeFocusItem() && window.activeFocusItem() != before;
            });
            for (int i = 0; i < 4; ++i) {
                send(QEvent::KeyRelease, true);
                send(QEvent::KeyPress, true);
                QCoreApplication::processEvents();
            }
            send(QEvent::KeyRelease, false);
            return moved;
        };
        QVERIFY(hold());
        QCOMPARE(controller->property("asked").toInt(), 1);
        QCOMPARE(controller->property("kept").toInt(), 0);
        QVERIFY(controller->property("closePending").toBool());
        // A second hold closes the question, and does not ask again.
        QVERIFY(hold());
        QCOMPARE(controller->property("asked").toInt(), 1);
        QCOMPARE(controller->property("kept").toInt(), 1);
        QVERIFY(!controller->property("closePending").toBool());
    }

    // "Colors from the picture" off goes back to the saved palette, also when the window opened after the change.
    void theSavedPaletteComesBackInANewWindow()
    {
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        const auto saved = store->values();
        const auto restore = qScopeGuard([store, saved] {
            store->setValues(saved);
        });
        QVERIFY(store->setLibraryPalette(QStringLiteral("Mine"),
                                         {{QStringLiteral("surface"), QStringLiteral("#101420")},
                                          {QStringLiteral("primary"), QStringLiteral("#88aaff")}}));
        QVERIFY(store->choosePaletteSource(QStringLiteral("wallpaper")));
        QQmlEngine engine;
        std::unique_ptr<QObject> page(build(engine,
                                            "import QtQuick\n"
                                            "AppearanceWorkspace {\n"
                                            "    width: 1060\n"
                                            "    height: 760\n"
                                            "    controller: QtObject {\n"
                                            "        property string selectedScreen: \"\"\n"
                                            "        property string chosenWidget: \"\"\n"
                                            "        property bool linked: true\n"
                                            "        property var screens: []\n"
                                            "        property string page: \"wallpaper\"\n"
                                            "        property var scrollPositions: ({})\n"
                                            "        property bool desktopPreview: false\n"
                                            "        property bool closePending: false\n"
                                            "        function hide() {}\n"
                                            "        function apply() {}\n"
                                            "    }\n"
                                            "}\n"));
        QVERIFY(page);
        auto* colors = itemNamed(qobject_cast<QQuickItem*>(page.get()), QStringLiteral("colorsFromPicture"));
        QVERIFY(colors && colors->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(colors, "toggled", Q_ARG(bool, false)));
        QCOMPARE(store->values().value(QStringLiteral("palette")).toString(), QStringLiteral("library"));
    }

    // A look of the shell applies at once and marks its card.
    void aLookOfTheShellApplies()
    {
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        const auto saved = store->values();
        const auto restore = qScopeGuard([store, saved] {
            store->setValues(saved);
        });
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        std::unique_ptr<QObject> page(
            build(engine, "import QtQuick\nAppearancePresets { width: 900; controller: QtObject {} }\n"));
        QVERIFY(page);
        auto* item = qobject_cast<QQuickItem*>(page.get());
        for (const auto& id : {QStringLiteral("paper"), QStringLiteral("ember"), QStringLiteral("phosphor")}) {
            auto* apply = itemNamed(item, QStringLiteral("apply-") + id);
            QVERIFY(apply);
            QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
            QCOMPARE(store->currentPreset(), id);
            QVERIFY(itemNamed(item, QStringLiteral("preset-") + id)->property("chosen").toBool());
        }
        // A saved look with the palette of the wallpaper keeps the saved palette of the user, and marks its card.
        QVERIFY(store->setLibraryPalette(QStringLiteral("Old"),
                                         {{QStringLiteral("surface"), QStringLiteral("#101420")},
                                          {QStringLiteral("primary"), QStringLiteral("#88aaff")}}));
        QVERIFY(store->choosePaletteSource(QStringLiteral("wallpaper")));
        auto* library = PhosphorShellPicker::AppearanceLibrary::create(nullptr, nullptr);
        QVERIFY(library->savePreset(QStringLiteral("Wall look"), false, false));
        const auto id = library->presets().last().toMap().value(QStringLiteral("id")).toString();
        const auto remove = qScopeGuard([library, id] {
            library->removePreset(id);
        });
        const auto chosen = [&item, &id] {
            auto* card = itemNamed(item, QStringLiteral("preset-") + id);
            return card && card->property("chosen").toBool();
        };
        QVERIFY(chosen());
        QVERIFY(store->setLibraryPalette(QStringLiteral("New"),
                                         {{QStringLiteral("surface"), QStringLiteral("#181b29")},
                                          {QStringLiteral("primary"), QStringLiteral("#e6a361")}}));
        QVERIFY(!chosen());
        QVERIFY(library->previewPreset(id, false, false));
        QCOMPARE(store->values().value(QStringLiteral("libraryPaletteName")).toString(), QStringLiteral("New"));
        QVERIFY(chosen());
        // A look that uses its saved palette is in use only with that palette.
        QVERIFY(store->choosePaletteSource(QStringLiteral("custom")));
        QVERIFY(library->savePreset(QStringLiteral("Own look"), false, false));
        const auto own = library->presets().last().toMap().value(QStringLiteral("id")).toString();
        const auto removeOwn = qScopeGuard([library, own] {
            library->removePreset(own);
        });
        const auto ownChosen = [&item, &own] {
            auto* card = itemNamed(item, QStringLiteral("preset-") + own);
            return card && card->property("chosen").toBool();
        };
        QVERIFY(ownChosen());
        QVERIFY(store->setLibraryPalette(QStringLiteral("Other"),
                                         {{QStringLiteral("surface"), QStringLiteral("#101420")},
                                          {QStringLiteral("primary"), QStringLiteral("#88aaff")}}));
        QVERIFY(!ownChosen());
        QVERIFY(library->previewPreset(own, false, false));
        QCOMPARE(store->values().value(QStringLiteral("libraryPaletteName")).toString(), QStringLiteral("New"));
        QVERIFY(ownChosen());
        QVERIFY2(warnings.isEmpty(), "the Presets page emitted QML warnings");
    }

    // The slider of a look range gives the store its value at the end of a
    // step, and follows a change of the store after it.
    void aLookRangeKeepsWithTheStore()
    {
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        const auto saved = store->values();
        const auto restore = qScopeGuard([store, saved] {
            store->setValues(saved);
        });
        QVERIFY(store->setValue(QStringLiteral("radius"), 12));
        QQmlEngine engine;
        QQuickWindow window;
        window.resize(700, 200);
        std::unique_ptr<QObject> range(
            build(engine, "LookRange { width: 600; text: \"Radius\"; setting: \"radius\"; minimum: 4 }"));
        QVERIFY(range);
        auto* item = qobject_cast<QQuickItem*>(range.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* slider = itemNamed(item, QStringLiteral("lookRangeSlider"));
        QVERIFY(slider);
        slider->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(&window, Qt::Key_Right);
        QCOMPARE(store->values().value(QStringLiteral("radius")).toInt(), 13);
        QVERIFY(store->setValue(QStringLiteral("radius"), 20));
        QCOMPARE(slider->property("value").toInt(), 20);

        // The action of a screen reader is one step, as a key.
        QAccessibleInterface* face = QAccessible::queryAccessibleInterface(slider);
        QVERIFY(face && face->actionInterface());
        face->actionInterface()->doAction(QAccessibleActionInterface::increaseAction());
        QCOMPARE(store->values().value(QStringLiteral("radius")).toInt(), 21);
        // And it can set a value.
        QVERIFY(face->valueInterface());
        face->valueInterface()->setCurrentValue(16);
        QCOMPARE(store->values().value(QStringLiteral("radius")).toInt(), 16);
        QVERIFY(store->setValue(QStringLiteral("radius"), 20));
        QCOMPARE(slider->property("value").toInt(), 20);
    }

    void initTestCase()
    {
        // The picker's presets and committed palette sit in the app's data
        // folder, which a process names before anything reads a path.
        PhosphorPaths::setAppDirectoryName(QStringLiteral("phosphorshellpicker-test"));
        QVERIFY(m_library.isValid());
        PhosphorShellPicker::AppearanceLibrary::setSingletonDirectory(m_library.path());
        // ShellEngine registers PanelWindow into Phosphor.Shell at
        // construction; there is no engine here, so the surface's base
        // type is registered by hand under the same name.
        qmlRegisterType<PhosphorShell::PanelWindow>("Phosphor.Shell", 1, 0, "PanelWindow");
    }

    void surfaceFollowsItsScreenAndCrossfadesWhenReady()
    {
        QQmlEngine engine;
        FakeWallpaperService wallpaper;
        std::unique_ptr<QObject> surfaceObject(build(engine, "WallpaperSurface {}"));
        QVERIFY(surfaceObject);
        auto* surface = qobject_cast<PhosphorShell::PanelWindow*>(surfaceObject.get());
        QVERIFY(surface);

        // The Background-layer, full-screen, click-through recipe.
        QCOMPARE(surface->panelLayer(), PhosphorShell::PanelWindow::LayerBackground);
        QCOMPARE(surface->alignment(), PhosphorShell::PanelWindow::Fill);
        QVERIFY(!surface->exclusiveZoneEnabled());
        QCOMPARE(surface->keyboardFocus(), PhosphorShell::PanelWindow::None);
        QVERIFY(surface->hasExplicitInputRegion());
        QVERIFY(surface->inputRegion().toList().isEmpty());

        QScreen* screen = QGuiApplication::primaryScreen();
        QVERIFY(screen);
        surface->setScreen(screen);
        QCOMPARE(surface->thickness(), screen->geometry().height());
        const QString mine = screen->name();

        QTemporaryDir images;
        QVERIFY(images.isValid());
        QImage pixels(4, 4, QImage::Format_RGBA8888);
        pixels.fill(Qt::red);
        const QString alpha = QDir(images.path()).filePath(QStringLiteral("alpha.png"));
        const QString beta = QDir(images.path()).filePath(QStringLiteral("beta.png"));
        QVERIFY(pixels.save(alpha));
        QVERIFY(pixels.save(beta));
        wallpaper.setPath(alpha, QString());
        surface->setProperty("service", QVariant::fromValue<QObject*>(&wallpaper));
        QTRY_COMPARE(surface->property("shownPath").toString(), alpha);

        // Another output's preview is not this surface's business.
        wallpaper.setPreview(beta, QStringLiteral("not-") + mine);
        QCOMPARE(surface->property("pendingPath").toString(), QString());
        QCOMPARE(surface->property("shownPath").toString(), alpha);

        // Its own: loads behind, then swaps.
        wallpaper.setPreview(beta, mine);
        QTRY_COMPARE(surface->property("shownPath").toString(), beta);
        QCOMPARE(surface->property("pendingPath").toString(), QString());

        // Clearing returns to the configured path.
        wallpaper.clearPreview(mine);
        QTRY_COMPARE(surface->property("shownPath").toString(), alpha);

        // A filename with a space, which is the common case for a wallpaper
        // the user chose and the one every fixture above avoids. The surface
        // compares the Image's reported `source` against the URL it built, and
        // QUrl's toString decodes %20 back to a space while keeping %23/%3F —
        // so an encoded string compared against a raw one never matches and
        // the crossfade silently stops swapping. Covers `#` and `?` too, which
        // break the load itself rather than the comparison.
        const QString spaced = QDir(images.path()).filePath(QStringLiteral("my wall #1?x.png"));
        QVERIFY(pixels.save(spaced));
        wallpaper.setPreview(spaced, mine);
        QTRY_COMPARE(surface->property("shownPath").toString(), spaced);
        QCOMPARE(surface->property("pendingPath").toString(), QString());
        wallpaper.clearPreview(mine);
        QTRY_COMPARE(surface->property("shownPath").toString(), alpha);

        // A path that cannot load is dropped and the front stays.
        wallpaper.setPreview(QDir(images.path()).filePath(QStringLiteral("missing.png")), QString());
        QTRY_COMPARE(surface->property("pendingPath").toString(), QString());
        QCOMPARE(surface->property("shownPath").toString(), alpha);

        // No service: the ground alone.
        surface->setProperty("service", QVariant::fromValue<QObject*>(nullptr));
        QCOMPARE(surface->property("shownPath").toString(), QString());
    }

    /// With content the surface takes the pointer and, on demand, the keyboard. Without it, it is click-through.
    void theContentShowsOnTheWallpaper()
    {
        using PhosphorShell::PanelWindow;
        QQmlEngine engine;
        std::unique_ptr<QObject> surfaceObject(build(engine, "WallpaperSurface { width: 300; height: 200 }"));
        QVERIFY(surfaceObject);
        auto* surface = qobject_cast<PanelWindow*>(surfaceObject.get());
        QVERIFY(surface);
        const QSignalSpy keyboard(surface, &PanelWindow::keyboardFocusChanged);
        const QSignalSpy region(surface, &PanelWindow::inputRegionChanged);

        QQmlComponent content(&engine);
        content.setData("import QtQuick\nRectangle { objectName: 'icons'; focus: true }\n", {});
        QVERIFY2(content.isReady(), qPrintable(content.errorString()));
        for (int pass = 0; pass < 2; ++pass) {
            surface->setProperty("content", QVariant::fromValue(&content));
            QCOMPARE(surface->keyboardFocus(), PanelWindow::OnDemand);
            QVERIFY(!surface->hasExplicitInputRegion());
            auto* const icons = surface->findChild<QQuickItem*>(QStringLiteral("icons"));
            QVERIFY(icons);
            QCOMPARE(icons->size(), QSizeF(300, 200));
            // On top of the wallpaper.
            const QQuickItem* const holder = icons->parentItem();
            for (const QQuickItem* const sibling : holder->parentItem()->childItems()) {
                QVERIFY(sibling == holder || sibling->z() < holder->z());
            }

            surface->setProperty("content", QVariant::fromValue<QQmlComponent*>(nullptr));
            QCOMPARE(surface->keyboardFocus(), PanelWindow::None);
            QVERIFY(surface->hasExplicitInputRegion());
            QVERIFY(surface->inputRegion().toList().isEmpty());
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QVERIFY(!surface->findChild<QQuickItem*>(QStringLiteral("icons")));
        }
        QCOMPARE(keyboard.size(), 4);
        QCOMPARE(region.size(), 4);
    }

    /// The content gets the keys of the window, with no press before.
    void theContentHasTheKeys()
    {
        QQmlEngine engine;
        std::unique_ptr<QObject> surfaceObject(build(engine, R"(
            import QtQuick
            WallpaperSurface {
                width: 300
                height: 200
                content: Item {
                    property int count: 0

                    objectName: "icons"
                    focus: true
                    Keys.onPressed: ++count
                }
            }
        )"));
        QVERIFY(surfaceObject);
        auto* surface = qobject_cast<QQuickItem*>(surfaceObject.get());
        QQuickWindow window;
        surface->setParentItem(window.contentItem());
        window.show();
        window.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        QTest::keyClick(&window, Qt::Key_Right);
        QCOMPARE(surface->findChild<QQuickItem*>(QStringLiteral("icons"))->property("count").toInt(), 1);
        surface->setParentItem(nullptr);
    }

private:
    QTemporaryDir m_library;
};

QTEST_MAIN(TestPickerWallpaper)
#include "test_pickerwallpaper.moc"
