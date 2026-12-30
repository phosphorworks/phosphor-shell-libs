// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The view and the places with the real folder model of phosphor-service-files,
// as a shell connects them. Only this test links both libraries.

#include "iconscene.h"
#include "testhome.h"

#include <PhosphorServiceFiles/PhosphorServiceFiles.h>
#include <PhosphorShell/PopupWindow.h>
#include <PhosphorShellDesktop/IconKind.h>

#include <QFile>
#include <QImage>
#include <QQmlComponent>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace PhosphorShellDesktop;
using namespace Qt::StringLiterals;
namespace Files = PhosphorServiceFiles;

// The two libraries do not know each other. These numbers are the contract.
static_assert(int(Files::EntryKind::Folder) == IconKind::Folder);
static_assert(int(Files::EntryKind::AppLink) == IconKind::AppLink);
static_assert(int(Files::EntryKind::LocationLink) == IconKind::LocationLink);
static_assert(int(Files::EntryKind::Picture) == IconKind::Picture);
static_assert(int(Files::EntryKind::File) == IconKind::File);

namespace {

/// A temporary home with a desktop folder.
class DesktopHome : public TestHome
{
public:
    DesktopHome()
        : folder(path(u"HOME/Desktop"_s))
    {
        // A path of the trash outside of this folder ends the program.
        qputenv("PHOSPHOR_SERVICE_FILES_TEST_ROOT", QFile::encodeName(path({})));
        qputenv("XDG_DESKTOP_DIR", QFile::encodeName(folder));
        write(path(u"XDG_CONFIG_HOME/user-dirs.dirs"_s), "XDG_DESKTOP_DIR=\"$HOME/Desktop\"\n");
        if (!QDir().mkpath(folder)) {
            qFatal("no desktop folder");
        }
    }

    static void write(const QString& path, const QByteArray& text)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size()) {
            qFatal("cannot write a file of the test");
        }
    }

    void add(const QString& name, const QByteArray& text = "text") const
    {
        write(folder + u'/' + name, text);
    }

    QString folder;
};

} // namespace

class TestRealFolder : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theViewFollowsTheFolder()
    {
        const DesktopHome home;
        home.add(u"notes.txt"_s);
        home.add(u"server.desktop"_s, "[Desktop Entry]\nType=Link\nName=Studio server\nURL=sftp://example.org/\n");
        home.add(u"game.desktop"_s, "[Desktop Entry]\nType=Application\nName=Browser\nExec=true\nIcon=none\n");
        QVERIFY(QDir().mkdir(home.folder + u"/Projects"_s));
        QVERIFY(QFile::link(home.folder + u"/Projects"_s, home.folder + u"/Archive"_s));
        QImage picture(400, 300, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        QVERIFY(picture.save(home.folder + u"/coast.png"_s));

        Files::DesktopFolderModel files;
        const IconScene scene(&files);
        QTRY_COMPARE(files.state(), Files::FolderState::Ready);
        QCOMPARE(files.folder(), home.folder);
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 6);

        QCOMPARE(glyph(scene, "Projects"), u"folder"_s);
        QCOMPARE(glyph(scene, "Archive"), u"folder"_s);
        QCOMPARE(mark(scene, "Archive"), u"link"_s);
        QCOMPARE(glyph(scene, "server.desktop"), u"globe"_s);
        QCOMPARE(scene.icon("server.desktop")->property("label").toString(), u"Studio server"_s);
        // The file has no right to start, so it does not get the name that it wants.
        QCOMPARE(mark(scene, "game.desktop"), u"lock"_s);
        QCOMPARE(scene.icon("game.desktop")->property("label").toString(), u"game.desktop"_s);
        QCOMPARE(mark(scene, "notes.txt"), QString());
        QQuickItem* const preview = IconScene::part(scene.icon("coast.png"), u"preview"_s);
        QVERIFY(preview);
        QTRY_VERIFY(preview->property("ready").toBool());

        // Another program adds and removes a file.
        const QPointF place = placeOf(scene, "notes.txt");
        home.add(u"another.txt"_s);
        QTRY_VERIFY(scene.icon("another.txt"));
        QCOMPARE(placeOf(scene, "notes.txt"), place);
        scene.press("another.txt");
        QVERIFY(QFile::remove(home.folder + u"/another.txt"_s));
        QTRY_VERIFY(!scene.icon("another.txt"));
        QCOMPARE(scene.selected(), QByteArrayList());
        QCOMPARE(scene.warnings, QStringList());
    }

    /// The menu reads the roles of the real model, with their types.
    void theMenuKnowsTheFiles_data()
    {
        QTest::addColumn<QByteArrayList>("names");
        QTest::addColumn<QStringList>("labels");
        QTest::newRow("file") << QByteArrayList{"notes.txt"}
                              << QStringList{u"Open"_s, u"Open with"_s, u"Show in Files"_s, u"Cut"_s};
        QTest::newRow("folder link") << QByteArrayList{
            "Archive"} << QStringList{u"Open"_s, u"Open a terminal here"_s, u"Show the original"_s, u"Cut"_s};
        QTest::newRow("app") << QByteArrayList{"game.desktop"}
                             << QStringList{u"~Open"_s, u"Pin to launcher"_s, u"Allow launching"_s, u"Rename"_s};
        QTest::newRow("file and app") << QByteArrayList{"notes.txt", "game.desktop"}
                                      << QStringList{u"2 selected"_s, u"~Open all"_s, u"Move to the trash"_s,
                                                     u"Properties"_s};
    }

    void theMenuKnowsTheFiles()
    {
        QFETCH(const QByteArrayList, names);
        QFETCH(const QStringList, labels);
        const DesktopHome home;
        home.add(u"notes.txt"_s);
        home.add(u"game.desktop"_s, "[Desktop Entry]\nType=Application\nName=Browser\nExec=true\n");
        QVERIFY(QDir().mkdir(home.folder + u"/Projects"_s));
        QVERIFY(QFile::link(home.folder + u"/Projects"_s, home.folder + u"/Archive"_s));
        Files::DesktopFolderModel files;
        IconScene scene(&files);
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 4);
        QQmlComponent component(&scene.engine);
        component.setData("import Phosphor.Desktop\nIconMenu {}", {});
        const std::unique_ptr<QObject> menu(component.create());
        QVERIFY2(menu, qPrintable(component.errorString()));
        QVariantList selected;
        for (const QByteArray& name : names) {
            selected.append(name);
        }
        scene.selection->select(selected);
        QVERIFY(QMetaObject::invokeMethod(menu.get(), "openFor", Q_ARG(IconSelection*, scene.selection),
                                          Q_ARG(QPointF, QPointF())));
        QStringList found;
        const QVariantList entries = menu->property("entries").toList();
        for (const QVariant& entry : entries) {
            const QVariantMap values = entry.toMap();
            if (values.contains(u"label"_s)) {
                found.append((values.value(u"enabled"_s, true).toBool() ? QString() : u"~"_s)
                             + values.value(u"label"_s).toString());
            }
        }
        QCOMPARE(found.first(4), labels);
        QCOMPARE(menu->property("label").toString(), names.size() == 1 ? QString::fromUtf8(names.first()) : QString());
    }

    void theFieldRenamesAFile()
    {
        const DesktopHome home;
        home.add(u"notes.txt"_s);
        home.add(u"other.txt"_s);
        Files::DesktopFolderModel files;
        Files::FileActions actions;
        actions.setFolder(home.folder);
        IconScene scene(&files);
        // The app part: it answers each request of the view.
        int answers = 0;
        connect(&actions, &Files::FileActions::finished, &actions, [&](const Files::FileActionResult& result) {
            ++answers;
            QString error;
            if (result.error == Files::FileActionError::NoError) {
                scene.places->rename(scene.value(u"renameFrom"_s), result.fileName);
            } else {
                error = scene.first->property("nameTakenText").toString();
            }
            QMetaObject::invokeMethod(scene.first, "finishRename", Q_ARG(QVariant, scene.value(u"renameFrom"_s)),
                                      Q_ARG(QString, scene.value(u"renameTo"_s).toString()), Q_ARG(QString, error));
        });
        const auto submit = [&] {
            scene.key(Qt::Key_Return);
            const QByteArray name = scene.value(u"renameFrom"_s).toByteArray();
            const QString id =
                files.data(files.index(files.rowOf(name)), Files::DesktopFolderModel::FileIdRole).toString();
            actions.rename(name, id, scene.value(u"renameTo"_s).toString());
        };
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 2);
        const QPointF place = placeOf(scene, "notes.txt");
        scene.press("notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"other"_s);
        submit();
        QTRY_COMPARE(answers, 1);
        QCOMPARE(scene.field()->property("errorText").toString(), u"The desktop has a file with this name"_s);
        scene.type(u"2"_s);
        submit();
        QTRY_COMPARE(answers, 2);
        QTRY_VERIFY(!scene.field());
        QCOMPARE(QDir(home.folder).entryList(QDir::Files), (QStringList{u"other.txt"_s, u"other2.txt"_s}));
        QCOMPARE(placeOf(scene, "other2.txt"), place);
        QCOMPARE(scene.selected(), QByteArrayList{"other2.txt"});
        QVERIFY(scene.hasRing("other2.txt"));
        QCOMPARE(IconScene::icons(scene.first).size(), 2);

        // The file goes away while the user types its next name.
        scene.key(Qt::Key_F2);
        QVERIFY(scene.field());
        QVERIFY(QFile::remove(home.folder + u"/other2.txt"_s));
        QTRY_VERIFY(!scene.field());
        QVERIFY(scene.hasRing("other.txt"));
        QCOMPARE(scene.warnings, QStringList());
    }

    /// The approved example, with the real files and the undo.
    void theFieldRenamesSeveralFiles()
    {
        const DesktopHome home;
        QImage picture(4, 3, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        for (const QString& name : {u"Harbor.png"_s, u"Old town.png"_s, u"Trip 2.png"_s}) {
            QVERIFY(picture.save(home.folder + u'/' + name));
        }
        QVERIFY(QDir().mkdir(home.folder + u"/Recordings"_s));
        home.add(u"notes.txt"_s);
        Files::DesktopFolderModel files;
        Files::FileActions actions;
        actions.setFolder(home.folder);
        const IconScene scene(&files);
        QStringList errors;
        connect(&actions, &Files::FileActions::finished, &actions, [&](const Files::FileActionResult& result) {
            errors.append(result.reason);
            for (int i = 0; i < result.fileNames.size(); ++i) {
                scene.places->rename(result.oldNames[i], result.fileNames[i], result.fileIds[i]);
            }
            if (!result.isUndo) {
                QMetaObject::invokeMethod(
                    scene.first, "finishRename", Q_ARG(QVariant, scene.value(u"allNames"_s).toList().value(0)),
                    Q_ARG(QString, scene.value(u"allTo"_s).toString()), Q_ARG(QString, result.reason));
            }
        });
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 5);
        const QByteArrayList before{"Harbor.png", "Old town.png", "Recordings"};
        const QByteArrayList after{"Trip 1.png", "Trip 3.png", "Trip 4"};
        // The order of the desktop, and not of the names.
        QVERIFY(scene.places->move({"Harbor.png"_ba}, u"DP-1"_s, 2, 0));
        QVERIFY(scene.places->move({"Old town.png"_ba}, u"DP-1"_s, 2, 1));
        QVERIFY(scene.places->move({"Recordings"_ba}, u"DP-1"_s, 2, 2));
        IconScene::settle();
        QList<QPointF> places;
        for (const QByteArray& name : before) {
            places.append(placeOf(scene, name));
        }
        const auto isAt = [&](const QByteArrayList& names) {
            for (int i = 0; i < names.size(); ++i) {
                if (!scene.icon(names[i]) || placeOf(scene, names[i]) != places[i]) {
                    return false;
                }
            }
            return true;
        };
        // A load that still runs fails when its file gets another name.
        QTRY_VERIFY(hasPictures(scene, {"Harbor.png", "Old town.png", "Trip 2.png"}));
        scene.press("Recordings");
        scene.press("Old town.png", Qt::LeftButton, Qt::ControlModifier);
        scene.press("Harbor.png", Qt::LeftButton, Qt::ControlModifier);
        scene.key(Qt::Key_F2);
        scene.type(u"Trip"_s);
        scene.key(Qt::Key_Return);
        QByteArrayList names;
        const QVariantList asked = scene.value(u"allNames"_s).toList();
        for (const QVariant& name : asked) {
            names.append(name.toByteArray());
        }
        QCOMPARE(names, before);
        actions.renameAll(names, scene.value(u"allIds"_s).toStringList(), scene.value(u"allTo"_s).toString());
        QTRY_COMPARE(errors, QStringList{QString()});
        QTRY_COMPARE(scene.selected(), after);
        QTRY_VERIFY(!scene.field());
        QVERIFY(isAt(after));
        QVERIFY(scene.hasRing("Trip 1.png"));
        QVERIFY(QFile::exists(home.folder + u"/Trip 1.png"_s));

        QTRY_VERIFY(hasPictures(scene, {"Trip 1.png", "Trip 2.png", "Trip 3.png"}));
        actions.undo();
        QTRY_COMPARE(errors, (QStringList{QString(), QString()}));
        QTRY_COMPARE(scene.selected(), before);
        QVERIFY(isAt(before));
        QCOMPARE(IconScene::icons(scene.first).size(), 5);
        QTRY_VERIFY(hasPictures(scene, {"Harbor.png", "Old town.png", "Trip 2.png"}));
        QCOMPARE(scene.warnings, QStringList());
    }

    void aFolderThatGoesTakesTheIcons()
    {
        const DesktopHome home;
        home.add(u"notes.txt"_s);
        Files::DesktopFolderModel files;
        const IconScene scene(&files);
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 1);
        scene.press("notes.txt");
        QVERIFY(QDir(home.folder).removeRecursively());
        QTRY_COMPARE(files.state(), Files::FolderState::Missing);
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 0);
        QCOMPARE(scene.selected(), QByteArrayList());
    }

private:
    static QPointF placeOf(const IconScene& scene, const QByteArray& name)
    {
        return scene.icon(name)->position();
    }
    /// Each of these icons shows the content of its file.
    static bool hasPictures(const IconScene& scene, const QByteArrayList& names)
    {
        return std::ranges::all_of(names, [&scene](const QByteArray& name) {
            QQuickItem* const icon = scene.icon(name);
            const QQuickItem* const preview = icon ? IconScene::part(icon, u"preview"_s) : nullptr;
            return preview && preview->property("ready").toBool();
        });
    }
    static QString glyph(const IconScene& scene, const QByteArray& name)
    {
        return IconScene::part(scene.icon(name), u"glyph"_s)->property("name").toString();
    }
    static QString mark(const IconScene& scene, const QByteArray& name)
    {
        const QQuickItem* const mark = IconScene::part(scene.icon(name), u"mark"_s);
        return mark ? mark->property("name").toString() : QString();
    }
};

int main(int argc, char** argv)
{
    // Each test gives a folder of its own, also when it runs without ctest.
    qputenv("PHOSPHOR_SERVICE_FILES_TEST_ROOT", "none");
    const TestHome home;
    QGuiApplication app(argc, argv);
    // ShellEngine registers PopupWindow, and no engine is here.
    qmlRegisterType<PhosphorShell::PopupWindow>("Phosphor.Shell", 1, 0, "PopupWindow");
    TestRealFolder test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_realfolder.moc"
