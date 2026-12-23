// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// WallpaperSurface against a fake service with WallpaperService's method names:
// it follows the fake's effective path for its screen, crossfading only once
// the incoming image is Ready and dropping a request that fails. Also covers
// AppearancePalettes loading a fixture palette library.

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

    // The control of the gap shows only when the host has a compositor that
    // keeps it.
    void theWindowGapShowsOnlyWithACompositorThatHasIt()
    {
        QQmlEngine engine;
        QQuickWindow window;
        std::unique_ptr<QObject> page(build(engine,
                                            "import QtQuick\n"
                                            "AppearanceStyle {\n"
                                            "    width: 900\n"
                                            "    controller: QtObject {\n"
                                            "        property string selectedScreen: \"\"\n"
                                            "        property string page: \"style\"\n"
                                            "    }\n"
                                            "}\n"));
        QVERIFY(page);
        auto* item = qobject_cast<QQuickItem*>(page.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        auto* gap = itemNamed(item, QStringLiteral("windowGap"));
        QVERIFY(gap);
        QVERIFY(!gap->isVisible());
        QVERIFY(page->setProperty("windowGapAvailable", true));
        QVERIFY(gap->isVisible());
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

    // The chosen material keeps its accent border when it has keyboard
    // focus, and the focus is a ring outside it.
    void aChosenMaterialKeepsItsBorderWithFocus()
    {
        auto* store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
        // The store is shared by the tests: its material comes back.
        const QString material = store->values().value(QStringLiteral("material")).toString();
        const auto restore = qScopeGuard([store, material] {
            store->setValue(QStringLiteral("material"), material);
        });
        QVERIFY(store->setValue(QStringLiteral("material"), QStringLiteral("glass")));
        QQmlEngine engine;
        QQuickWindow window;
        window.resize(960, 900);
        std::unique_ptr<QObject> page(build(engine,
                                            "import QtQuick\n"
                                            "AppearanceStyle {\n"
                                            "    width: 900\n"
                                            "    controller: QtObject {\n"
                                            "        property string selectedScreen: \"\"\n"
                                            "        property string page: \"style\"\n"
                                            "    }\n"
                                            "}\n"));
        QVERIFY(page);
        auto* item = qobject_cast<QQuickItem*>(page.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* glass = itemNamed(item, QStringLiteral("material-glass"));
        QVERIFY(glass);
        auto* background = glass->property("background").value<QQuickItem*>();
        QVERIFY(background);
        const auto border = [background] {
            return background->property("border").value<QObject*>()->property("color").value<QColor>();
        };
        const QColor chosen = border();
        QQuickItem* ring = nullptr;
        for (QQuickItem* child : background->childItems()) {
            if (child->property("control").value<QQuickItem*>() == glass)
                ring = child;
        }
        QVERIFY(ring);
        QVERIFY(!ring->isVisible());
        glass->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(glass->property("visualFocus").toBool());
        QCOMPARE(border(), chosen);
        QVERIFY(ring->isVisible());
        QVERIFY(ring->x() < 0);
        // Another material has the plain outline.
        auto* solid = itemNamed(item, QStringLiteral("material-solid"));
        QVERIFY(solid);
        QVERIFY(
            solid->property("background").value<QQuickItem*>()->property("border").value<QObject*>()->property("color")
            != QVariant(chosen));
    }

    // A page button of the workspace shows keyboard focus with a ring
    // outside it, and its border does not change.
    void aPageButtonShowsFocusWithARing()
    {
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
                                            "        property string page: \"style\"\n"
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
        auto* nav = itemNamed(item, QStringLiteral("appearance-nav-palettes"));
        QVERIFY(nav);
        auto* background = nav->property("background").value<QQuickItem*>();
        QVERIFY(background);
        const auto border = [background] {
            return background->property("border").value<QObject*>()->property("color").value<QColor>();
        };
        const QColor before = border();
        QQuickItem* ring = nullptr;
        for (QQuickItem* child : background->childItems()) {
            if (child->property("control").value<QQuickItem*>() == nav)
                ring = child;
        }
        QVERIFY(ring);
        QVERIFY(!ring->isVisible());
        nav->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(nav->property("visualFocus").toBool());
        QCOMPARE(border(), before);
        QVERIFY(ring->isVisible());
        QVERIFY(ring->x() < 0);
    }

    // The knob of a look range shows keyboard focus with a ring outside it.
    void theKnobOfALookRangeHasARing()
    {
        QQmlEngine engine;
        QQuickWindow window;
        window.resize(400, 200);
        std::unique_ptr<QObject> range(build(engine, "LookRange { width: 300; label: \"Gap\"; setting: \"gap\" }"));
        QVERIFY(range);
        auto* item = qobject_cast<QQuickItem*>(range.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* slider = itemNamed(item, QStringLiteral("lookRangeSlider"));
        QVERIFY(slider);
        auto* handle = slider->property("handle").value<QQuickItem*>();
        QVERIFY(handle);
        QQuickItem* ring = nullptr;
        for (QQuickItem* child : handle->childItems()) {
            if (child->property("control").value<QQuickItem*>() == slider)
                ring = child;
        }
        QVERIFY(ring);
        QVERIFY(!ring->isVisible());
        slider->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(slider->property("visualFocus").toBool());
        QVERIFY(ring->isVisible());
        QVERIFY(ring->x() < 0 && ring->width() > handle->width());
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
