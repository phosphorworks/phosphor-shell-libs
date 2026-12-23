// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// WallpaperSurface against a fake service with WallpaperService's method names:
// it follows the fake's effective path for its screen, crossfading only once
// the incoming image is Ready and dropping a request that fails. Also covers
// the Appearance pages: each of them changes the store and shows what it has.

#include <PhosphorShell/PanelWindow.h>
#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorShellPicker/ThemePresets.h>
#include <PhosphorPaths/SuiteDirectories.h>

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
        QCOMPARE(presets->count(), 4);
        QQmlExpression visible(engine.rootContext(), browser.get(), QStringLiteral("entries.length"));
        QCOMPARE(visible.evaluate().toInt(), 2);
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
        QCOMPARE(itemNamed(item, QStringLiteral("materialRow"))->property("options").toList().size(), 2);
        pick(QStringLiteral("paletteRow"), QStringLiteral("ember"));
        QCOMPARE(value("palette"), QStringLiteral("ember"));
        auto* gap = itemNamed(item, QStringLiteral("windowGapRow"));
        QVERIFY(gap);
        QVERIFY(!gap->isVisible());
        QVERIFY(page->setProperty("windowGapAvailable", true));
        QVERIFY(gap->isVisible());
        auto* swatch = itemNamed(item, QStringLiteral("focusSwatch2"));
        QVERIFY(swatch);
        QVERIFY(QMetaObject::invokeMethod(swatch, "clicked"));
        QCOMPARE(store->values().value(QStringLiteral("focusStop")).toInt(), 2);
        QVERIFY(swatch->property("chosen").toBool());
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
        QVERIFY2(warnings.isEmpty(), "the workspace emitted QML warnings");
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
    }

    void initTestCase()
    {
        // The picker's presets and committed palette sit in the app's data
        // folder, which a process names before anything reads a path.
        PhosphorPaths::setAppDirectoryName(QStringLiteral("phosphorshellpicker-test"));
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
};

QTEST_MAIN(TestPickerWallpaper)
#include "test_pickerwallpaper.moc"
