// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A list of the Appearance pages can change while the user has the focus of the keyboard in it: a file of a palette
// comes, another program saves a look or moves a widget, a screen or an app goes away. The focus stays with its entry,
// and goes to the next one when the entry goes away.

#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorShellPicker/AppearanceLibrary.h>
#include <PhosphorShellPicker/ThemePresets.h>
#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorTheme/PaletteStore.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <memory>

using namespace Qt::StringLiterals;

namespace {

// A visible item named `name` below `root`. The repeaters keep a row that goes away for a moment with no parent.
QQuickItem* itemNamed(QQuickItem* root, const QString& name)
{
    if (root->objectName() == name)
        return root;
    const QList<QQuickItem*> children = root->childItems();
    for (QQuickItem* const child : children) {
        if (QQuickItem* const found = itemNamed(child, name))
            return found;
    }
    return nullptr;
}

QVariantMap screen(const QString& name, int x)
{
    return {{u"value"_s, name}, {u"x"_s, x}, {u"y"_s, 0}, {u"width"_s, 1920}, {u"height"_s, 1080}};
}

QVariantMap app(const QString& key, const QString& text)
{
    return {{u"key"_s, key}, {u"text"_s, text}};
}

} // namespace

class TestListFocus : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        PhosphorPaths::setAppDirectoryName(u"phosphorshellpicker-test"_s);
        QVERIFY(m_library.isValid());
        PhosphorShellPicker::AppearanceLibrary::setSingletonDirectory(m_library.path());
        m_store = PhosphorTheme::AppearanceStore::create(nullptr, nullptr);
    }

    void init()
    {
        m_saved = m_store->values();
        QVERIFY(m_store->setValues(PhosphorTheme::AppearanceStore::defaults()));
        m_engine = std::make_unique<QQmlEngine>();
        m_warnings = std::make_unique<QSignalSpy>(m_engine.get(), &QQmlEngine::warnings);
        m_window = std::make_unique<QQuickWindow>();
        m_window->resize(900, 900);
        m_window->show();
        m_window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    }

    void cleanup()
    {
        QVERIFY2(m_warnings->isEmpty(), "the page emitted QML warnings");
        m_page.reset();
        m_window.reset();
        m_warnings.reset();
        m_engine.reset();
        m_store->setValues(m_saved);
    }

    void thePalettesKeepTheFocus()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QJsonObject tokens;
        const QVariantMap palette = PhosphorTheme::PaletteStore::defaultPalette();
        for (const auto& [name, color] : palette.asKeyValueRange())
            tokens.insert(name, color.value<QColor>().name(QColor::HexArgb));
        const QByteArray json = QJsonDocument(QJsonObject{{u"tokens"_s, tokens}}).toJson();
        const auto add = [&](const QString& name) {
            QFile file(directory.filePath(name + u".json"_s));
            return file.open(QIODevice::WriteOnly) && file.write(json) == json.size();
        };
        QVERIFY(add(u"One"_s));
        QVERIFY(add(u"Two"_s));
        load("AppearancePalettes { width: 900 }");
        auto* const presets = m_page->findChild<PhosphorShellPicker::ThemePresets*>();
        QVERIFY(presets);
        presets->setDirectory(directory.path());
        presets->rescan();
        QQuickItem* const tile = focus(u"palette-saved:One"_s);
        QVERIFY(tile);
        QVERIFY(add(u"Another"_s));
        presets->rescan();
        QVERIFY(named(u"palette-saved:Another"_s));
        QCOMPARE(m_window->activeFocusItem(), tile);
        QVERIFY(QFile::remove(directory.filePath(u"One.json"_s)));
        presets->rescan();
        QVERIFY(!named(u"palette-saved:One"_s));
        QCOMPARE(focusName(), u"palette-saved:Two"_s);
    }

    void theLooksKeepTheFocus()
    {
        auto* const library = PhosphorShellPicker::AppearanceLibrary::create(nullptr, nullptr);
        QStringList saved;
        const auto save = [&](const QString& name) {
            const bool isSaved = library->savePreset(name, false, false);
            saved += library->presets().last().toMap().value(u"id"_s).toString();
            return isSaved;
        };
        const auto remove = qScopeGuard([&] {
            for (const QString& id : std::as_const(saved))
                library->removePreset(id);
        });
        QVERIFY2(save(u"First"_s), qPrintable(library->error()));
        load("AppearancePresets { width: 900; controller: QtObject {} }");
        // The settings change, so that the look is not the one in use and its button is enabled.
        QVERIFY(m_store->setValue(u"density"_s, u"compact"_s));
        QQuickItem* const button = focus(u"apply-"_s + saved.first());
        QVERIFY(button);
        QVERIFY(save(u"Second"_s));
        QVERIFY(m_store->setValue(u"material"_s, u"solid"_s));
        QVERIFY(m_store->setValue(u"density"_s, u"comfortable"_s));
        QVERIFY(named(u"apply-"_s + saved.last()));
        QCOMPARE(m_window->activeFocusItem(), button);
        QVERIFY(library->removePreset(saved.first()));
        QVERIFY(!named(u"apply-"_s + saved.first()));
        QQuickItem* const next = named(u"preset-"_s + saved.last());
        QVERIFY(next && m_window->activeFocusItem() && next->isAncestorOf(m_window->activeFocusItem()));
    }

    // The dialog has the focus while the look goes away, and gives it back to a button that goes away too.
    void aDeletedLookGivesItsFocusToTheNext()
    {
        auto* const library = PhosphorShellPicker::AppearanceLibrary::create(nullptr, nullptr);
        QVERIFY2(library->savePreset(u"First"_s, false, false), qPrintable(library->error()));
        QVERIFY2(library->savePreset(u"Second"_s, false, false), qPrintable(library->error()));
        const QString first = library->presets().at(library->presets().size() - 2).toMap().value(u"id"_s).toString();
        const QString second = library->presets().last().toMap().value(u"id"_s).toString();
        const auto remove = qScopeGuard([&] {
            library->removePreset(first);
            library->removePreset(second);
        });
        loadLooks();
        QVERIFY(focus(u"delete-"_s + first));
        QVERIFY(QMetaObject::invokeMethod(m_window->activeFocusItem(), "clicked"));
        QVERIFY(confirm());
        QVERIFY(!named(u"preset-"_s + first));
        QQuickItem* const next = named(u"preset-"_s + second);
        QVERIFY(next);
        QVERIFY2(next->isAncestorOf(m_window->activeFocusItem()), qPrintable(focusName()));
        QVERIFY(m_window->activeFocusItem()->property("visualFocus").toBool());
    }

    // The button that applies a look is not enabled while the look is in use.
    void aLookThatAppliesKeepsTheFocus_data()
    {
        QTest::addColumn<bool>("byDialog");
        QTest::newRow("from the dialog") << true;
        QTest::newRow("from another program") << false;
    }

    void aLookThatAppliesKeepsTheFocus()
    {
        QFETCH(const bool, byDialog);
        auto* const library = PhosphorShellPicker::AppearanceLibrary::create(nullptr, nullptr);
        QVERIFY2(library->savePreset(u"First"_s, false, false), qPrintable(library->error()));
        const QString id = library->presets().last().toMap().value(u"id"_s).toString();
        const auto remove = qScopeGuard([&] {
            library->removePreset(id);
        });
        loadLooks();
        const QVariant density = m_store->values().value(u"density"_s);
        QVERIFY(m_store->setValue(u"density"_s, u"compact"_s));
        QQuickItem* const button = focus(u"apply-"_s + id);
        QVERIFY(button);
        if (byDialog) {
            QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
            QVERIFY(confirm());
        } else {
            QVERIFY(m_store->setValue(u"density"_s, density));
        }
        QVERIFY(!button->isEnabled());
        QCOMPARE(focusName(), u"export-"_s + id);
        QVERIFY(m_window->activeFocusItem()->property("visualFocus").toBool());
    }

    // The map of the screens goes away with the second screen.
    void theLastScreenGivesTheFocusToTheOptions()
    {
        loadWallpaper();
        auto* const controller = m_page->property("controller").value<QObject*>();
        const QVariantMap left = screen(u"LEFT"_s, 0);
        QVERIFY(controller->setProperty("screens", QVariantList{left, screen(u"RIGHT"_s, 1920)}));
        QVERIFY(focus(u"screen-RIGHT"_s));
        QVERIFY(controller->setProperty("screens", QVariantList{left}));
        QCOMPARE(focusName(), u"wallpaperOptions"_s);
        QVERIFY(m_window->activeFocusItem()->property("visualFocus").toBool());
    }

    // A look goes away while its question is open. The user cancels the question.
    void aLookThatGoesAwayBelowItsDialogGivesItsFocus()
    {
        auto* const library = PhosphorShellPicker::AppearanceLibrary::create(nullptr, nullptr);
        QVERIFY2(library->savePreset(u"First"_s, false, false), qPrintable(library->error()));
        QVERIFY2(library->savePreset(u"Second"_s, false, false), qPrintable(library->error()));
        const QString first = library->presets().at(library->presets().size() - 2).toMap().value(u"id"_s).toString();
        const QString second = library->presets().last().toMap().value(u"id"_s).toString();
        const auto remove = qScopeGuard([&] {
            library->removePreset(second);
        });
        loadLooks();
        QVERIFY(focus(u"delete-"_s + first));
        QVERIFY(QMetaObject::invokeMethod(m_window->activeFocusItem(), "clicked"));
        QCoreApplication::processEvents();
        QVERIFY(library->removePreset(first));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QQuickItem* const next = named(u"preset-"_s + second);
        QVERIFY(next);
        QVERIFY2(next->isAncestorOf(m_window->activeFocusItem()), qPrintable(focusName()));
        QVERIFY(m_window->activeFocusItem()->property("visualFocus").toBool());
    }

    // The user is in the window of another program, which makes the change. The focus is there when the user comes
    // back.
    void aChangeInAnInactiveWindowKeepsTheFocus_data()
    {
        QTest::addColumn<QString>("change");
        QTest::newRow("a look goes away") << u"remove"_s;
        QTest::newRow("a look applies") << u"apply"_s;
        QTest::newRow("one screen is left") << u"screen"_s;
    }

    void aChangeInAnInactiveWindowKeepsTheFocus()
    {
        QFETCH(const QString, change);
        auto* const library = PhosphorShellPicker::AppearanceLibrary::create(nullptr, nullptr);
        QStringList ids;
        const auto remove = qScopeGuard([&] {
            for (const QString& id : std::as_const(ids))
                library->removePreset(id);
        });
        const QVariantMap left = screen(u"LEFT"_s, 0);
        QObject* controller = nullptr;
        if (change == "screen"_L1) {
            loadWallpaper();
            controller = m_page->property("controller").value<QObject*>();
            QVERIFY(controller->setProperty("screens", QVariantList{left, screen(u"RIGHT"_s, 1920)}));
            QVERIFY(focus(u"screen-RIGHT"_s));
        } else {
            for (const QString& name : {u"First"_s, u"Second"_s}) {
                QVERIFY2(library->savePreset(name, false, false), qPrintable(library->error()));
                ids += library->presets().last().toMap().value(u"id"_s).toString();
            }
            loadLooks();
            QVERIFY(m_store->setValue(u"density"_s, u"compact"_s));
            QVERIFY(focus(u"apply-"_s + ids.first()));
        }
        QQuickWindow other;
        other.show();
        other.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&other));
        QTRY_VERIFY(!m_window->activeFocusItem());
        if (change == "screen"_L1)
            QVERIFY(controller->setProperty("screens", QVariantList{left}));
        else if (change == "apply"_L1)
            QVERIFY(m_store->setValues(PhosphorTheme::AppearanceStore::defaults()));
        else
            QVERIFY(library->removePreset(ids.first()));
        QVERIFY(!m_window->isActive());
        m_window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        QTRY_COMPARE(focusName(),
                     change == "screen"_L1      ? u"wallpaperOptions"_s
                         : change == "apply"_L1 ? u"export-"_s + ids.first()
                                                : u"apply-"_s + ids.last());
    }

    // The menu moves the last widget to another part. The next control shows the ring, as after a removal.
    void aWidgetThatMovesGivesItsRing()
    {
        loadBar();
        QVERIFY(QMetaObject::invokeMethod(m_page.get(), "showPart", Q_ARG(QString, u"center"_s)));
        const QStringList ids = widgets(u"center"_s);
        QVERIFY(!ids.isEmpty());
        QVERIFY(focus(u"move-"_s + ids.first()));
        QVERIFY(QMetaObject::invokeMethod(m_window->activeFocusItem(), "clicked"));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QCoreApplication::processEvents();
        QCOMPARE(focusName(), u"move-"_s + ids.first());
        QVERIFY(m_window->activeFocusItem()->property("visualFocus").toBool());
        QVERIFY(QMetaObject::invokeMethod(m_window->activeFocusItem(), "clicked"));
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(!widgets(u"center"_s).contains(ids.first()));
        QVERIFY(m_window->activeFocusItem());
        QVERIFY2(m_window->activeFocusItem()->property("visualFocus").toBool(), qPrintable(focusName()));
    }

    void theScreensKeepTheFocus()
    {
        load("LookScreens { height: 60 }");
        const QVariantMap left = screen(u"LEFT"_s, 0);
        const QVariantMap right = screen(u"RIGHT"_s, 1920);
        const QVariantMap third = screen(u"THIRD"_s, 3840);
        QVERIFY(m_page->setProperty("screens", QVariantList{left, right}));
        QQuickItem* const target = focus(u"screen-RIGHT"_s);
        QVERIFY(target);
        QVERIFY(m_page->setProperty("screens", QVariantList{left, right, third}));
        QCOMPARE(m_window->activeFocusItem(), target);
        QVERIFY(m_page->setProperty("screens", QVariantList{left, third}));
        QCOMPARE(focusName(), u"screen-THIRD"_s);
    }

    void theWidgetsOfTheBarKeepTheFocus()
    {
        loadBar();
        const QStringList ids = widgets(u"left"_s);
        QVERIFY(ids.size() >= 3);
        QQuickItem* const button = focus(u"remove-"_s + ids.at(1));
        QVERIFY(button);
        // Another program changes the bar.
        QVERIFY(m_store->moveWidget(ids.first(), QString(), -1));
        QVERIFY(!widgets(u"left"_s).contains(ids.first()));
        QCOMPARE(m_window->activeFocusItem(), button);
        QVERIFY(m_store->moveWidget(ids.at(1), QString(), -1));
        QCOMPARE(focusName(), u"remove-"_s + ids.at(2));
        // The user removes a widget.
        QVERIFY(QMetaObject::invokeMethod(m_window->activeFocusItem(), "clicked"));
        QVERIFY(!widgets(u"left"_s).contains(ids.at(2)));
        QCoreApplication::processEvents();
        QVERIFY(m_window->activeFocusItem());
        QVERIFY2(m_window->activeFocusItem()->isVisible() && m_window->activeFocusItem()->isEnabled(),
                 qPrintable(focusName()));
    }

    void theLastWidgetOfAPartGivesItsRing()
    {
        loadBar();
        QVERIFY(QMetaObject::invokeMethod(m_page.get(), "showPart", Q_ARG(QString, u"center"_s)));
        const QStringList ids = widgets(u"center"_s);
        QVERIFY(!ids.isEmpty());
        for (const QString& id : ids) {
            QVERIFY(focus(u"remove-"_s + id));
            QVERIFY(QMetaObject::invokeMethod(m_window->activeFocusItem(), "clicked"));
        }
        QCoreApplication::processEvents();
        QCOMPARE(focusName(), u"addWidget"_s);
        QVERIFY(m_window->activeFocusItem()->property("visualFocus").toBool());
    }

    // The switch of one app must not become the one of a different app below the next key.
    void theSwitchesOfTheTrayKeepTheirApp()
    {
        loadBar();
        QVERIFY(QMetaObject::invokeMethod(m_page.get(), "showPart", Q_ARG(QString, u"right"_s)));
        QVERIFY(m_page->setProperty("trayApps",
                                    QVariantList{app(u"a"_s, u"A"_s), app(u"b"_s, u"B"_s), app(u"c"_s, u"C"_s)}));
        QQuickItem* const row = named(u"tray-b"_s);
        QVERIFY(row);
        QVERIFY(row->isVisible());
        QQuickItem* const toggle = switchOf(row);
        QVERIFY(toggle);
        toggle->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(m_page->setProperty("trayApps",
                                    QVariantList{app(u"a"_s, u"A"_s), app(u"b"_s, u"B 2"_s), app(u"c"_s, u"C"_s)}));
        QCOMPARE(m_window->activeFocusItem(), toggle);
        QCOMPARE(row->property("text").toString(), u"B 2"_s);
        QVERIFY(m_page->setProperty("trayApps", QVariantList{app(u"b"_s, u"B"_s), app(u"c"_s, u"C"_s)}));
        QQuickItem* const after = named(u"tray-b"_s);
        QVERIFY(after);
        QVERIFY2(after->isAncestorOf(m_window->activeFocusItem()), "the focus is on the same app");
        QVERIFY(m_page->setProperty("trayApps", QVariantList{app(u"c"_s, u"C"_s)}));
        QVERIFY(named(u"tray-c"_s)->isAncestorOf(m_window->activeFocusItem()));
        QVERIFY(m_window->activeFocusItem()->property("visualFocus").toBool());
        QVERIFY(m_page->setProperty("trayApps", QVariantList()));
        QVERIFY(named(u"barPart"_s)->hasActiveFocus());
    }

    // The library takes the keys for its pictures, and no picture has the focus itself.
    void theLibraryOfPicturesKeepsTheFocus()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        auto* const library = PhosphorShellPicker::AppearanceLibrary::create(nullptr, nullptr);
        // Gives the path of the picture in the library.
        const auto add = [&](const QString& name, Qt::GlobalColor color) {
            QImage image(32, 18, QImage::Format_RGB32);
            image.fill(color);
            const QString path = directory.filePath(name);
            const qsizetype before = library->wallpapers().size();
            if (!image.save(path))
                return QString();
            library->importImages({QUrl::fromLocalFile(path)});
            if (!QTest::qWaitFor([&] {
                    return library->wallpapers().size() > before && !library->busy();
                }))
                return QString();
            for (const QVariant& wall : library->wallpapers()) {
                const QVariantMap entry = wall.toMap();
                if (entry.value(u"name"_s).toString().contains(QFileInfo(path).baseName(), Qt::CaseInsensitive))
                    return entry.value(u"path"_s).toString();
            }
            return QString();
        };
        const QString first = add(u"zzfirst.png"_s, Qt::darkGreen);
        QVERIFY(!first.isEmpty());
        loadWallpaper();
        QVERIFY(m_page->setProperty("view", u"library"_s));
        QTRY_VERIFY(named(u"picture-"_s + first));
        QQuickItem* const list = focus(u"wallpaperPictures"_s);
        QVERIFY(list);
        const QString second = add(u"zzsecond.png"_s, Qt::darkBlue);
        QVERIFY(!second.isEmpty());
        QTRY_VERIFY(named(u"picture-"_s + second));
        QTest::qWait(50);
        QCOMPARE(m_window->activeFocusItem(), list);
    }

private:
    void load(const char* source)
    {
        QQmlComponent component(m_engine.get());
        component.setData(QByteArray("import QtQuick\nimport Phosphor.Picker\n") + source, QUrl(u"qrc:/test.qml"_s));
        m_page.reset(qobject_cast<QQuickItem*>(component.create()));
        QVERIFY2(m_page, qPrintable(component.errorString()));
        m_page->setParentItem(m_window->contentItem());
    }

    void loadWallpaper()
    {
        load(
            "AppearanceWallpaper {\n"
            "    width: 900\n"
            "    controller: QtObject {\n"
            "        property bool linked: false\n"
            "        property string selectedScreen: \"\"\n"
            "        property var screens: []\n"
            "    }\n"
            "}\n");
    }

    // The looks with the dialog of their window.
    void loadLooks()
    {
        load(
            "FocusScope {\n"
            "    width: 900\n"
            "    height: 900\n"
            "    focus: true\n"
            "    AppearancePresets {\n"
            "        width: parent.width\n"
            "        controller: dialogs.controller\n"
            "        onDialogRequested: (mode, preset) => dialogs.show(mode, preset)\n"
            "    }\n"
            "    AppearanceDialogs {\n"
            "        id: dialogs\n"
            "        controller: QtObject {\n"
            "            property bool closePending: false\n"
            "            function keepEditing() {}\n"
            "        }\n"
            "    }\n"
            "}\n");
    }

    // Presses the main button of the open dialog, when the dialog has the focus. True when the dialog closed.
    bool confirm()
    {
        QCoreApplication::processEvents();
        QQuickItem* content = m_window->activeFocusItem();
        while (content && !content->inherits("QQuickPopupItem"))
            content = content->parentItem();
        if (!content)
            return false;
        QQuickItem* const button = mainButton(content);
        if (!button)
            return false;
        button->forceActiveFocus(Qt::TabFocusReason);
        QMetaObject::invokeMethod(button, "clicked");
        QCoreApplication::processEvents();
        return !content->isVisible();
    }

    static QQuickItem* mainButton(const QQuickItem* root)
    {
        const QList<QQuickItem*> children = root->childItems();
        for (QQuickItem* const child : children) {
            if (child->property("highlighted").toBool())
                return child;
            if (QQuickItem* const found = mainButton(child))
                return found;
        }
        return nullptr;
    }

    void loadBar()
    {
        load(
            "AppearanceBar {\n"
            "    width: 700\n"
            "    availableWidgets: [\"clock\", \"media\", \"power\", \"appstrip\"]\n"
            "    controller: QtObject {\n"
            "        property string selectedScreen: \"\"\n"
            "        property string chosenWidget: \"\"\n"
            "        property var screens: []\n"
            "    }\n"
            "}\n");
    }

    QStringList widgets(const QString& part)
    {
        QVariant result;
        QMetaObject::invokeMethod(m_page.get(), "widgetsOf", Q_RETURN_ARG(QVariant, result), Q_ARG(QString, part));
        return result.toStringList();
    }

    QQuickItem* named(const QString& name)
    {
        return itemNamed(m_page.get(), name);
    }

    // The item named `name`, with the focus as after a key.
    QQuickItem* focus(const QString& name)
    {
        QQuickItem* const item = named(name);
        if (!item)
            return nullptr;
        item->forceActiveFocus(Qt::TabFocusReason);
        return item->hasActiveFocus() ? item : nullptr;
    }

    QString focusName() const
    {
        const QQuickItem* const item = m_window->activeFocusItem();
        return item ? item->objectName() : QString();
    }

    static QQuickItem* switchOf(QQuickItem* row)
    {
        const QList<QQuickItem*> children = row->findChildren<QQuickItem*>();
        for (QQuickItem* const child : children) {
            if (child->inherits("QQuickSwitch"))
                return child;
        }
        return nullptr;
    }

    QTemporaryDir m_library;
    PhosphorTheme::AppearanceStore* m_store = nullptr;
    QVariantMap m_saved;
    std::unique_ptr<QQmlEngine> m_engine;
    std::unique_ptr<QSignalSpy> m_warnings;
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<QQuickItem> m_page;
};

QTEST_MAIN(TestListFocus)
#include "test_listfocus.moc"
