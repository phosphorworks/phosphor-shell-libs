// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The view and the places with the real folder model of phosphor-service-files,
// as a shell connects them. Only this test links both libraries.

#include "desktopdroparea.h"
#include "dragwatch.h"
#include "foreigndrag.h"
#include "iconfiles.h"
#include "iconscene.h"
#include "testhome.h"

#include <PhosphorServiceFiles/PhosphorServiceFiles.h>
#include <PhosphorShell/PopupWindow.h>
#include <PhosphorShellDesktop/IconKind.h>

#include <QBuffer>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QQmlComponent>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorShellDesktop;
using namespace Qt::StringLiterals;
namespace Files = PhosphorServiceFiles;

// The two libraries do not know each other. These numbers are the contract.
static_assert(int(Files::EntryKind::Folder) == IconKind::Folder);
static_assert(int(Files::EntryKind::AppLink) == IconKind::AppLink);
static_assert(int(Files::EntryKind::LocationLink) == IconKind::LocationLink);
static_assert(int(Files::EntryKind::Picture) == IconKind::Picture);
static_assert(int(Files::EntryKind::File) == IconKind::File);
static_assert(int(Files::EntryKind::Archive) == IconKind::Archive);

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

/// Counts the loads of the pictures in an icon. A picture from the cache is no load.
class LoadCounter
{
public:
    LoadCounter(QQmlEngine& engine, QQuickItem* icon)
        : m_component(&engine)
    {
        m_component.setData(R"(import QtQuick
            Connections {
                property int loads: 0
                property int _starts: 0
                function _count() {
                    loads += target.status === Image.Loading ? _starts : 0;
                    _starts = 0;
                }
                function onSourceChanged() {
                    _starts += target.source.toString() === "" ? 0 : 1;
                    Qt.callLater(_count);
                }
            })",
                            {});
        follow(IconScene::part(icon, u"preview"_s));
    }

    [[nodiscard]] int loads() const
    {
        int all = 0;
        for (const auto& counter : m_counters) {
            all += counter->property("loads").toInt();
        }
        return all;
    }

    /// The files that load now.
    [[nodiscard]] QStringList running() const
    {
        QStringList names;
        for (const auto& counter : m_counters) {
            const auto* const image = counter->property("target").value<QObject*>();
            if (image->property("status").toInt() == 2) {
                names.append(image->property("source").toUrl().fileName());
            }
        }
        return names;
    }

private:
    void follow(QQuickItem* item)
    {
        if (item->inherits("QQuickImage")) {
            const QVariant target = QVariant::fromValue<QObject*>(item);
            m_counters.emplace_back(m_component.createWithInitialProperties({{u"target"_s, target}}));
        }
        for (QQuickItem* const child : item->childItems()) {
            follow(child);
        }
    }

    QQmlComponent m_component;
    std::vector<std::unique_ptr<QObject>> m_counters;
};

/// Holds the thread that loads the pictures of an engine. That thread takes the
/// last picture first, so a gate also tells the end of each load that came after it.
/// Make the pictures of a test before it: a write of a picture waits for the gate too.
class PictureGate
{
public:
    PictureGate(QQmlEngine& engine, const QString& path)
        : m_path(QFile::encodeName(path))
    {
        if (::mkfifo(m_path.constData(), 0600) != 0) {
            qFatal("no gate");
        }
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nImage { asynchronous: true }", {});
        m_image.reset(component.create());
        m_image->setProperty("source", QUrl::fromLocalFile(path));
    }
    ~PictureGate()
    {
        open();
    }
    Q_DISABLE_COPY_MOVE(PictureGate)

    /// Waits until the thread is at the gate. The thread then waits for `open()`.
    void reach()
    {
        m_end = ::open(m_path.constData(), O_WRONLY | O_CLOEXEC);
        if (m_end < 0) {
            qFatal("no end of the gate");
        }
    }
    void open()
    {
        if (m_end >= 0) {
            ::close(std::exchange(m_end, -1));
        }
    }

private:
    QByteArray m_path;
    std::unique_ptr<QObject> m_image;
    int m_end = -1;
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
        home.add(u"old-layouts.zip"_s);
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
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 7);

        QCOMPARE(glyph(scene, "old-layouts.zip"), u"package"_s);
        QCOMPARE(glyph(scene, "notes.txt"), u"file"_s);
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

    /// The picture is away while the view loads it, and back before the model looks at the folder.
    void aPictureThatWasAwayForAMoment()
    {
        const DesktopHome home;
        const QString away = home.path(u"away.png"_s);
        const QString path = home.folder + u"/a.png"_s;
        QImage picture(4, 3, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        QVERIFY(picture.save(away));
        Files::DesktopFolderModel files;
        IconScene scene(&files);
        PictureGate before(scene.engine, home.path(u"before.png"_s));
        before.reach();
        PictureGate after(scene.engine, home.path(u"after.png"_s));
        QVERIFY(QFile::rename(away, path));
        QTRY_VERIFY(scene.icon("a.png"));
        IconScene::settle();
        QVERIFY(isLoading(scene, "a.png"));

        // No event of the folder comes to the model until the picture is back.
        QVERIFY(QFile::rename(path, away));
        before.open();
        after.reach(); // the load failed
        QVERIFY(QFile::rename(away, path));
        after.open();
        QTRY_VERIFY(hasPictures(scene, {"a.png"}));
        // None when this thread was so slow that the model saw the folder without the picture.
        QCOMPARE_LE(scene.warnings.filter(u"a.png"_s).size(), 1);
    }

    /// No view tries again without a change of the file.
    void aPictureThatCannotLoad()
    {
        const DesktopHome home;
        home.add(u"broken.png"_s);
        home.add(u"gone.png"_s);
        const QString broken = home.folder + u"/broken.png"_s;
        Files::DesktopFolderModel files;
        IconScene scene(&files);
        QTRY_COMPARE(scene.warnings.size(), 2);
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 2);
        QCOMPARE(glyph(scene, "broken.png"), u"image"_s);
        const LoadCounter counter(scene.engine, scene.icon("broken.png"));
        PictureGate gate(scene.engine, home.path(u"gate.png"_s));
        gate.reach();

        // A change of another file reads the folder again.
        QVERIFY(QFile::remove(home.folder + u"/gone.png"_s));
        QTRY_VERIFY(!scene.icon("gone.png"));
        home.add(u"notes.txt"_s);
        QTRY_VERIFY(scene.icon("notes.txt"));
        IconScene::settle();
        QCOMPARE(counter.loads(), 0);
        gate.open();

        QImage picture(4, 3, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        QVERIFY(picture.save(broken));
        QTRY_VERIFY(hasPictures(scene, {"broken.png"}));
    }

    /// The user must not see the symbol of a picture file for a picture that loads again.
    void aPictureThatChanges_data()
    {
        QTest::addColumn<QString>("change");
        QTest::addColumn<int>("loads");
        QTest::addColumn<QColor>("during");
        QTest::addColumn<QColor>("after");
        const QColor symbol;
        QTest::newRow("a new content") << u"content"_s << 1 << QColor(Qt::red) << QColor(Qt::blue);
        QTest::newRow("a broken content") << u"broken"_s << 1 << QColor(Qt::red) << symbol;
        QTest::newRow("another file with the name") << u"other"_s << 1 << symbol << QColor(Qt::blue);
        QTest::newRow("new rights") << u"rights"_s << 0 << QColor(Qt::red) << QColor(Qt::red);
        QTest::newRow("a new hard link") << u"link"_s << 0 << QColor(Qt::red) << QColor(Qt::red);
    }
    void aPictureThatChanges()
    {
        QFETCH(const QString, change);
        QFETCH(const int, loads);
        QFETCH(const QColor, during);
        QFETCH(const QColor, after);
        const DesktopHome home;
        const QString path = home.folder + u"/a.png"_s;
        home.add(u"a.png"_s, pictureOf(Qt::red));
        const QByteArray blue = pictureOf(Qt::blue);
        Files::DesktopFolderModel files;
        IconScene scene(&files);
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        const LoadCounter counter(scene.engine, scene.icon("a.png"));
        const qint64 before = changedOf(files);

        PictureGate gate(scene.engine, home.path(u"gate.png"_s));
        gate.reach();
        if (change == u"content") {
            home.add(u"a.png"_s, blue);
        } else if (change == u"broken") {
            home.add(u"a.png"_s, "text");
        } else if (change == u"other") {
            const QString other = home.path(u"other.png"_s);
            DesktopHome::write(other, blue);
            QCOMPARE(::rename(QFile::encodeName(other).constData(), QFile::encodeName(path).constData()), 0);
        } else if (change == u"rights") {
            QVERIFY(QFile::setPermissions(path, QFile::ReadOwner));
        } else {
            // Only a change in the folder makes the model look again.
            QCOMPARE(::link(QFile::encodeName(path).constData(), QFile::encodeName(home.folder + u"/.b"_s).constData()),
                     0);
        }
        // No frame before the model has the change can show it.
        QTRY_VERIFY(changedOf(files) != before);
        for (int i = 0; i < 5; ++i) {
            IconScene::settle();
            QCOMPARE(colorOf(scene, "a.png"), during);
        }
        gate.open();
        QElapsedTimer timer;
        timer.start();
        QColor now;
        do {
            IconScene::settle();
            now = colorOf(scene, "a.png");
            QVERIFY2(now == during || now == after, qPrintable(now.name()));
        } while (now != after && timer.elapsed() < 5000);
        QCOMPARE(now, after);
        QCOMPARE(counter.loads(), loads);
        QCOMPARE(scene.warnings.filter(u"a.png"_s).size(), change == u"broken" ? 1 : 0);
    }

    /// The shell renames a picture, so the icon stays, and so does its picture.
    void aPictureWithANewName()
    {
        const DesktopHome home;
        home.add(u"a.png"_s, pictureOf(Qt::red));
        Files::DesktopFolderModel files;
        Files::FileActions actions;
        actions.setFolder(home.folder);
        IconScene scene(&files);
        int answers = 0;
        connect(&actions, &Files::FileActions::finished, &actions, [&](const Files::FileActionResult& result) {
            scene.places->rename(QByteArray("a.png"), result.fileName);
            ++answers;
        });
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        const QQuickItem* const icon = scene.icon("a.png");
        const LoadCounter counter(scene.engine, scene.icon("a.png"));
        const QString id = files.index(0).data(Files::DesktopFolderModel::FileIdRole).toString();

        PictureGate gate(scene.engine, home.path(u"gate.png"_s));
        gate.reach();
        actions.rename("a.png", id, u"b.png"_s);
        QElapsedTimer timer;
        timer.start();
        const auto isTold = [&files](const QByteArray& name) {
            return files.rowOf(name) >= 0;
        };
        while ((answers < 1 || !isTold("b.png")) && timer.elapsed() < 5000) {
            IconScene::settle();
            const QByteArray name = scene.icon("a.png") ? "a.png" : "b.png";
            QCOMPARE(colorOf(scene, name), QColor(Qt::red));
        }
        IconScene::settle();
        QCOMPARE(scene.icon("b.png"), icon);
        QCOMPARE(colorOf(scene, "b.png"), QColor(Qt::red));
        QVERIFY(!hasPictures(scene, {"b.png"})); // it is the picture of the old name
        gate.open();
        QTRY_VERIFY(hasPictures(scene, {"b.png"}));
        QTRY_COMPARE(counter.loads(), 1);
        for (int i = 0; i < 5; ++i) {
            IconScene::settle();
            QCOMPARE(colorOf(scene, "b.png"), QColor(Qt::red));
        }
        QCOMPARE(counter.loads(), 1);
        QCOMPARE(scene.warnings.filter(QRegularExpression(u"[ab]\\.png"_s)), QStringList());
    }

    /// The load of the new name fails, because the file has its old name again or is broken. The view
    /// cannot tell which of the two it is until the model looks at the folder.
    void aNewNameThatFails_data()
    {
        QTest::addColumn<bool>("isBroken");
        QTest::addColumn<QColor>("after");
        QTest::newRow("the old name comes back") << false << QColor(Qt::red);
        QTest::newRow("a broken content") << true << QColor();
    }
    void aNewNameThatFails()
    {
        QFETCH(const bool, isBroken);
        QFETCH(const QColor, after);
        const DesktopHome home;
        home.add(u"a.png"_s, pictureOf(Qt::red));
        const QString oldPath = home.folder + u"/a.png"_s;
        const QString newPath = home.folder + u"/b.png"_s;
        Files::DesktopFolderModel files;
        IconScene scene(&files);
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        const LoadCounter counter(scene.engine, scene.icon("a.png"));
        PictureGate before(scene.engine, home.path(u"before.png"_s));
        before.reach();
        PictureGate last(scene.engine, home.path(u"last.png"_s));
        QVERIFY(QFile::rename(oldPath, newPath));
        scene.places->rename(QByteArray("a.png"), QByteArray("b.png"));
        QTRY_COMPARE(counter.running(), QStringList{u"b.png"_s});

        // No event comes to the view until the load has failed.
        if (isBroken) {
            home.add(u"b.png"_s, "text");
        } else {
            QVERIFY(QFile::rename(newPath, oldPath));
            scene.places->rename(QByteArray("b.png"), QByteArray("a.png"));
        }
        before.open();
        last.reach();
        const QByteArray name = isBroken ? "b.png" : "a.png";
        const auto isTold = [&scene, &name](const QStringList& running) {
            return scene.warnings.filter(u"b.png"_s).size() == 1 && running == QStringList{QString::fromUtf8(name)};
        };
        QElapsedTimer timer;
        timer.start();
        while (!isTold(counter.running()) && timer.elapsed() < 5000) {
            IconScene::settle();
            QCOMPARE(colorOf(scene, name), QColor(Qt::red));
        }
        QVERIFY(isTold(counter.running())); // the load failed, and the next one waits
        last.open();
        QTRY_COMPARE(counter.running(), QStringList());
        QTRY_COMPARE(colorOf(scene, name), after);
        QCOMPARE(hasPictures(scene, {name}), !isBroken);
        QCOMPARE(scene.warnings.filter(QRegularExpression(u"[ab]\\.png"_s)).size(), isBroken ? 2 : 1);
    }

    /// Several changes come while a load runs.
    void theLastContentShows()
    {
        const DesktopHome home;
        const QString path = home.folder + u"/a.png"_s;
        home.add(u"a.png"_s, pictureOf(Qt::red));
        const QByteArray blue = pictureOf(Qt::blue);
        IconFile file{.fileName = "a.png", .kind = IconKind::Picture, .path = path};
        IconFilesModel files({file});
        IconScene scene(&files);
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        PictureGate gate(scene.engine, home.path(u"gate.png"_s));
        gate.reach();
        for (int i = 2; i < 5; ++i) {
            home.add(u"a.png"_s, i == 4 ? blue : "text"_ba);
            file.modified = file.changed = i;
            files.change("a.png", file);
            IconScene::settle();
            QCOMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        }
        gate.open();
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::blue));
        QCOMPARE(scene.warnings.filter(u"a.png"_s), QStringList());
    }

    /// The file is back, and the model tells it before the load fails.
    void aLoadThatFailsAfterTheChange()
    {
        const DesktopHome home;
        const QByteArray blue = pictureOf(Qt::blue);
        IconFile file{.fileName = "a.png", .kind = IconKind::Picture, .path = home.folder + u"/a.png"_s};
        IconFilesModel files({});
        IconScene scene(&files);
        PictureGate before(scene.engine, home.path(u"before.png"_s));
        before.reach();
        PictureGate after(scene.engine, home.path(u"after.png"_s));
        files.add(file);
        IconScene::settle();
        const LoadCounter counter(scene.engine, scene.icon("a.png"));
        file.changed = 2;
        files.change("a.png", file);
        IconScene::settle();
        QCOMPARE(counter.loads(), 0); // the first one still waits
        before.open();
        after.reach(); // it failed
        home.add(u"a.png"_s, blue);
        after.open();
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::blue));
        QCOMPARE(scene.warnings.filter(u"a.png"_s).size(), 1);
    }

    /// The icon gets the row of another file. The old picture must not show with the new name.
    void anotherFileForTheIcon_data()
    {
        QTest::addColumn<bool>("hasIds");
        QTest::addColumn<bool>("isSamePath");
        QTest::addColumn<double>("changed");
        QTest::newRow("another path") << true << false << 2.0;
        QTest::newRow("the same path") << true << true << 2.0;
        // Nothing tells if it is the same file.
        QTest::newRow("no ids, another path") << false << false << 2.0;
        QTest::newRow("no ids, the same path") << false << true << 2.0;
        QTest::newRow("no ids, only another time") << false << true << 1.0;
    }
    void anotherFileForTheIcon()
    {
        QFETCH(const bool, hasIds);
        QFETCH(const bool, isSamePath);
        QFETCH(const double, changed);
        const DesktopHome home;
        home.add(u"a.png"_s, pictureOf(Qt::red));
        home.add(u"b.png"_s, pictureOf(Qt::blue));
        const QByteArray blue = pictureOf(Qt::blue);
        IconFile file{.fileName = "a.png", .kind = IconKind::Picture, .path = home.folder + u"/a.png"_s, .id = u"1"_s};
        IconFilesModel files({file});
        files.hasIds = hasIds;
        IconScene scene(&files);
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        PictureGate gate(scene.engine, home.path(u"gate.png"_s));
        gate.reach();
        if (isSamePath) {
            home.add(u"a.png"_s, blue);
        } else {
            file.path = home.folder + u"/b.png"_s;
        }
        file.modified = 2;
        file.changed = changed;
        file.id = u"2"_s;
        files.change("a.png", file);
        QCOMPARE(colorOf(scene, "a.png"), QColor());
        IconScene::settle();
        QCOMPARE(colorOf(scene, "a.png"), QColor());
        gate.open();
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::blue));
        QCOMPARE(scene.warnings.filter(QRegularExpression(u"[ab]\\.png"_s)), QStringList());
    }

    /// The icon has the row of another file for a moment.
    void theOldRowComesBack()
    {
        const DesktopHome home;
        home.add(u"a.png"_s, pictureOf(Qt::red));
        home.add(u"b.png"_s, pictureOf(Qt::blue));
        const IconFile file{.fileName = "a.png",
                            .kind = IconKind::Picture,
                            .path = home.folder + u"/a.png"_s,
                            .id = u"1"_s};
        IconFile other = file;
        other.path = home.folder + u"/b.png"_s;
        other.id = u"2"_s;
        IconFilesModel files({file});
        IconScene scene(&files);
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        files.change("a.png", other);
        files.change("a.png", file);
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
    }

    /// A new size loads the picture again. The old name can be the name of another file by now.
    void aNewSizeAndANewName()
    {
        const DesktopHome home;
        const QByteArray red = pictureOf(Qt::red);
        const QByteArray blue = pictureOf(Qt::blue);
        home.add(u"a.png"_s, red);
        IconFile file{.fileName = "a.png", .kind = IconKind::Picture, .path = home.folder + u"/a.png"_s};
        IconFilesModel files({file});
        IconScene scene(&files);
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        PictureGate first(scene.engine, home.path(u"first.png"_s));
        first.reach();
        PictureGate second(scene.engine, home.path(u"second.png"_s));
        home.add(u"a.png"_s, blue);
        home.add(u"b.png"_s, red);
        file.path = home.folder + u"/b.png"_s;
        files.change("a.png", file);
        IconScene::settle();
        QCOMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        scene.first->setProperty("iconSize", 2);
        IconScene::settle();
        const LoadCounter counter(scene.engine, scene.icon("a.png"));
        QCOMPARE(counter.running(), QStringList{u"b.png"_s});
        first.open();
        second.reach();
        second.open();
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        QCOMPARE(scene.warnings.filter(QRegularExpression(u"[ab]\\.png"_s)), QStringList());
    }

    /// The picture in this size is in the cache, so it is there before the view asks for it.
    void anOldSizeComesBack()
    {
        const DesktopHome home;
        home.add(u"a.png"_s, pictureOf(Qt::red));
        const IconFile file{.fileName = "a.png", .kind = IconKind::Picture, .path = home.folder + u"/a.png"_s};
        IconFile twin = file;
        twin.fileName = "b.png";
        IconFilesModel files({file, twin});
        const IconScene scene(&files);
        const auto hasBoth = [&scene] {
            return showsPicture(scene, "a.png", "a.png") && showsPicture(scene, "b.png", "a.png");
        };
        QTRY_VERIFY(hasBoth());
        for (const int size : {2, 1, 0, 1, 2}) {
            scene.first->setProperty("iconSize", size);
            QTRY_VERIFY(hasBoth());
            QCOMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
            QCOMPARE(colorOf(scene, "b.png"), QColor(Qt::red));
        }
        // Two sizes in one step end with the size that already shows.
        scene.first->setProperty("iconSize", 0);
        scene.first->setProperty("iconSize", 2);
        QTRY_VERIFY(hasBoth());
    }

    /// The picture shows, and then nobody can read its file any more.
    void aNewSizeForAPictureThatIsGone()
    {
        const DesktopHome home;
        home.add(u"a.png"_s, pictureOf(Qt::red));
        IconFile file{.fileName = "a.png", .kind = IconKind::Picture, .path = home.folder + u"/a.png"_s};
        IconFilesModel files({file});
        IconScene scene(&files);
        QTRY_COMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        QVERIFY(QFile::remove(file.path));
        file.changed = 2;
        files.change("a.png", file);
        IconScene::settle();
        QCOMPARE(colorOf(scene, "a.png"), QColor(Qt::red));
        const LoadCounter counter(scene.engine, scene.icon("a.png"));
        scene.first->setProperty("iconSize", 2);
        QTRY_VERIFY(!scene.warnings.filter(u"a.png"_s).isEmpty());
        IconScene::settle();
        QCOMPARE(counter.running(), QStringList());
        QCOMPARE(counter.loads(), 0);
        QCOMPARE(scene.warnings.filter(u"a.png"_s).size(), 1);
    }

    // The view calls the service of the other library by the names of its methods. There is no portal here.
    void theFilesForASandbox()
    {
        const DesktopHome home;
        home.add(u"a.txt"_s);
        home.add(u"app.txt"_s);
        const QByteArray odd = QFile::encodeName(home.folder) + "/b\xff.txt";
        const int file = ::open(odd.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        QVERIFY(file >= 0);
        ::close(file);
        const auto clean = qScopeGuard([&odd] {
            ::unlink(odd.constData());
        });
        Files::DesktopFolderModel files;
        Files::FileShare share;
        share.setFolder(home.folder);
        IconScene scene(&files);
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 3);
        scene.object->setProperty("givesLists", true);
        scene.object->setProperty("list", "file:///d/a\r\n"_ba);
        scene.object->setProperty("fileShare", QVariant::fromValue<QObject*>(&share));
        DragWatch watch;
        const QPoint from = IconScene::centerOf(scene.icon("a.txt"));
        scene.selection->select({"a.txt"_ba, "app.txt"_ba});
        scene.drag(from, from + QPoint(60, 60));
        QTRY_COMPARE(watch.count, 1);
        scene.release(from + QPoint(60, 60));
        QCOMPARE(
            watch.formats,
            (QStringList{u"application/x-desktop-icons"_s, u"text/uri-list"_s, u"application/vnd.portal.files"_s}));
        // One name that is not UTF-8, and the service refuses them all.
        const QPoint next = IconScene::centerOf(scene.icon("app.txt"));
        scene.selection->select({"b\xff.txt"_ba, "app.txt"_ba});
        scene.drag(next, next + QPoint(60, 60));
        QTRY_COMPARE(watch.count, 2);
        scene.release(next + QPoint(60, 60));
        QCOMPARE(watch.formats, (QStringList{u"application/x-desktop-icons"_s, u"text/uri-list"_s}));
        QCOMPARE(scene.warnings, QStringList());
        // The other names, which no call reached here.
        const QMetaObject& meta = Files::FileShare::staticMetaObject;
        for (const char* const method : {"share(quint64)", "waitForKey(quint64,int)", "end(quint64)"}) {
            QVERIFY2(meta.indexOfMethod(QMetaObject::normalizedSignature(method).constData()) >= 0, method);
        }
        QVERIFY(meta.indexOfSignal(QMetaObject::normalizedSignature("keyReady(quint64,QByteArray)").constData()) >= 0);
    }

    // A file manager gets each file with its exact name, and moves it away itself. The icon goes with the file, and an
    // undo of an earlier action finds no file and changes nothing.
    void aFileManagerTakesTheFiles()
    {
        const DesktopHome home;
        const QByteArray folder = QFile::encodeName(home.folder);
        const QByteArray away = QFile::encodeName(home.path(u"HOME/away"_s));
        const QByteArrayList odd{"b\xff.txt", "100% #1?;'.txt", "\xc3\xa4 \n b", "%41"};
        // QTemporaryDir cannot remove a name that is not UTF-8.
        const auto clean = qScopeGuard([&folder, &away] {
            for (const QByteArray& place : {folder, away}) {
                const QByteArray path = place + "/b\xff.txt";
                ::unlink(path.constData());
            }
        });
        for (const QByteArray& name : odd) {
            const QByteArray path = folder + '/' + name;
            const int file = ::open(path.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
            QVERIFY(file >= 0);
            ::close(file);
        }
        home.add(u"old.txt"_s);
        Files::DesktopFolderModel files;
        Files::FileActions actions;
        actions.setFolder(home.folder);
        IconScene scene(&files);
        QSignalSpy finished(&actions, &Files::FileActions::finished);
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 5);
        actions.rename("old.txt", scene.places->iconData("old.txt", "fileId").toString(), u"new.txt"_s);
        QTRY_COMPARE(finished.size(), 1);
        QTRY_VERIFY(scene.icon("new.txt"));

        QVariantList all;
        for (const QByteArray& name : odd) {
            all.append(name);
        }
        scene.selection->select(all << "new.txt"_ba);
        QByteArrayList paths;
        for (const QByteArray& name : scene.selection->names()) {
            paths.append(folder + '/' + name);
        }
        const QByteArray list = Files::writeClipboardFiles({paths, false}).value(u"text/uri-list"_s);
        scene.object->setProperty("givesLists", true);
        scene.object->setProperty("list", list);
        DragWatch watch;
        const QPoint from = IconScene::centerOf(scene.icon("new.txt"));
        scene.drag(from, from + QPoint(60, 60));
        QTRY_COMPARE(watch.count, 1);
        scene.release(from + QPoint(60, 60));
        const auto got = Files::readClipboardFiles({{u"text/uri-list"_s, watch.list}});
        QVERIFY(got);
        QCOMPARE(got->paths, paths);
        QVERIFY(!got->isCut);
        QVERIFY(watch.list.contains("/b%FF.txt\r\n") && watch.list.contains("/%2541\r\n"));
        QCOMPARE(watch.actions, Qt::CopyAction | Qt::MoveAction);
        // The drag itself changes no file. Nobody took it here.
        QCOMPARE(namesIn(folder), sorted(scene.selection->names()));
        QCOMPARE(namesIn(folder).size(), 5);

        QVERIFY(::mkdir(away.constData(), 0700) == 0);
        for (const QByteArray& path : std::as_const(got->paths)) {
            const QByteArray target = away + path.mid(path.lastIndexOf('/'));
            QVERIFY(::rename(path.constData(), target.constData()) == 0);
        }
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 0);
        QCOMPARE(scene.selected(), QByteArrayList());

        actions.undo();
        QTRY_COMPARE(finished.size(), 2);
        const auto result = finished[1][0].value<Files::FileActionResult>();
        QCOMPARE(result.error, Files::FileActionError::SourceMissing);
        QCOMPARE(namesIn(folder), QByteArrayList());
        QCOMPARE(namesIn(away).size(), 5);
        QCOMPARE(scene.warnings, QStringList());
    }

    /// Another program drops files with odd names. The source stays whole until the app starts the action, and only a
    /// move removes it.
    void filesOfAnotherProgram_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
    }
    void filesOfAnotherProgram()
    {
        QFETCH(const bool, isMove);
        const DesktopHome home;
        const QByteArray folder = QFile::encodeName(home.folder);
        const QByteArray away = QFile::encodeName(home.path(u"HOME/away"_s));
        const QByteArrayList odd{"b\xff.txt", "100% #1?;'.txt", "\xc3\xa4 \n b", "%41", "gnp\xe2\x80\xae.exe"};
        const auto clean = qScopeGuard([&folder, &away] {
            for (const QByteArray& place : {folder, away}) {
                const QByteArray path = place + "/b\xff.txt";
                ::unlink(path.constData());
            }
        });
        QVERIFY(::mkdir(away.constData(), 0700) == 0);
        QByteArrayList paths;
        for (const QByteArray& name : odd) {
            paths.append(away + '/' + name);
            const int file = ::open(paths.last().constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
            QVERIFY(file >= 0);
            const auto written = ::write(file, name.constData(), size_t(name.size()));
            ::close(file);
            QCOMPARE(written, name.size());
        }
        Files::DesktopFolderModel files;
        Files::FileActions actions;
        actions.setFolder(home.folder);
        const IconScene scene(&files);
        QSignalSpy finished(&actions, &Files::FileActions::finished);
        QTRY_COMPARE(files.state(), Files::FolderState::Ready);
        scene.object->setProperty("acceptsFiles", true);
        const QByteArray list = Files::writeClipboardFiles({paths, false}).value(u"text/uri-list"_s);
        const auto got = Files::readClipboardFiles({{u"text/uri-list"_s, list}});
        QVERIFY(got);
        QCOMPARE(got->paths, paths);
        dropFiles(scene, list, got->paths, {300, 200}, isMove);
        QVERIFY(!QTest::currentTestFailed());

        // The view only asks.
        QCOMPARE(namesIn(away), sorted(odd));
        QCOMPARE(namesIn(folder), QByteArrayList());
        const QVariantList asked = scene.value(u"drops[0]"_s).toList();
        QCOMPARE(asked.value(2).toBool(), isMove);
        QByteArrayList dropped;
        const QVariantList all = asked.value(1).toList();
        for (const QVariant& path : all) {
            dropped.append(path.toByteArray());
        }
        QCOMPARE(dropped, paths);
        scene.places->expect(odd.first(), u"DP-1"_s, asked.value(3).toDouble(), asked.value(4).toDouble());
        isMove ? actions.moveHere(dropped) : actions.copyHere(dropped);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished[0][0].value<Files::FileActionResult>().error, Files::FileActionError::NoError);
        QCOMPARE(namesIn(folder), sorted(odd));
        QCOMPARE(namesIn(away), isMove ? QByteArrayList() : sorted(odd));
        for (const QByteArray& name : odd) {
            const QByteArray path = folder + '/' + name;
            std::ifstream file(path.constData(), std::ios::binary);
            const std::string content{std::istreambuf_iterator<char>(file), {}};
            QCOMPARE(QByteArray::fromStdString(content), name);
        }
        QTRY_COMPARE(IconScene::icons(scene.first).size(), odd.size());
        QCOMPARE(scene.icon(odd.first())->property("column").toInt(), 2);
        QCOMPARE(scene.icon(odd.first())->property("row").toInt(), 1);
        QCOMPARE(scene.warnings, QStringList());
    }

    /// The signal has what the app needs to find the folder, also for a link. The view itself changes nothing.
    void filesIntoARealFolder_data()
    {
        QTest::addColumn<QByteArray>("icon");
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy into a folder") << "Projects"_ba << false;
        QTest::newRow("move into a folder") << "Projects"_ba << true;
        QTest::newRow("copy into the folder of a link") << "Link"_ba << false;
        QTest::newRow("move into the folder of a link") << "Link"_ba << true;
    }
    void filesIntoARealFolder()
    {
        QFETCH(const QByteArray, icon);
        QFETCH(const bool, isMove);
        const DesktopHome home;
        const QByteArray folder = QFile::encodeName(home.folder);
        const QByteArray away = QFile::encodeName(home.path(u"HOME/away"_s));
        const QByteArray work = QFile::encodeName(home.path(u"HOME/work"_s));
        const QByteArray projects = folder + "/Projects";
        const QByteArray link = folder + "/Link";
        const QByteArray target = icon == "Link" ? work : projects;
        for (const QByteArray& path : {away, work, projects}) {
            QVERIFY(::mkdir(path.constData(), 0700) == 0);
        }
        QVERIFY(::symlink(work.constData(), link.constData()) == 0);
        const QByteArrayList names{"a.txt", "b.txt"};
        QByteArrayList paths;
        for (const QByteArray& name : names) {
            paths.append(away + '/' + name);
            DesktopHome::write(QFile::decodeName(paths.last()), name);
        }
        Files::DesktopFolderModel files;
        const IconScene scene(&files);
        QTRY_COMPARE(IconScene::icons(scene.first).size(), 2);
        scene.object->setProperty("acceptsFiles", true);
        const QByteArray list = Files::writeClipboardFiles({paths, false}).value(u"text/uri-list"_s);
        dropFiles(scene, list, paths, IconScene::centerOf(scene.icon(icon)), isMove);
        QVERIFY(!QTest::currentTestFailed());

        QCOMPARE(namesIn(away), names);
        QCOMPARE(namesIn(target), QByteArrayList());
        QCOMPARE(scene.value(u"drops.length"_s).toInt(), 1);
        const QVariantList asked = scene.value(u"drops[0]"_s).toList();
        QCOMPARE(asked.value(0).toString(), u"filesInto"_s);
        QCOMPARE(asked.value(2).toBool(), isMove);
        QCOMPARE(asked.value(3).toByteArray(), icon);
        const int row = files.index(0, 0).data(files.roleNames().key("fileName")).toByteArray() == icon ? 0 : 1;
        QCOMPARE(files.index(row, 0).data(files.roleNames().key("fileName")).toByteArray(), icon);
        const QString id = files.index(row, 0).data(files.roleNames().key("fileId")).toString();
        QVERIFY(!id.isEmpty());
        QCOMPARE(asked.value(4).toString(), id);

        Files::FileActions actions;
        actions.setFolder(QFile::decodeName(folder + '/' + asked.value(3).toByteArray()));
        QSignalSpy finished(&actions, &Files::FileActions::finished);
        QByteArrayList dropped;
        const QVariantList all = asked.value(1).toList();
        for (const QVariant& path : all) {
            dropped.append(path.toByteArray());
        }
        QCOMPARE(dropped, paths);
        isMove ? actions.moveHere(dropped) : actions.copyHere(dropped);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished[0][0].value<Files::FileActionResult>().error, Files::FileActionError::NoError);
        QCOMPARE(namesIn(target), names);
        QCOMPARE(namesIn(away), isMove ? QByteArrayList() : names);
        QCOMPARE(scene.warnings, QStringList());
    }

    /// One entry on another computer refuses the whole list.
    void aListWithAFileElsewhere()
    {
        const auto got = Files::readClipboardFiles(
            {{u"text/uri-list"_s, "file:///d/a\r\nfile://example.org/d/b\r\nfile:///d/c\r\n"_ba}});
        QVERIFY(!got);
        QCOMPARE(got.error(), Files::FilePasteError::NotLocal);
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
    /// Another program drags `list`, the app gives `paths` for it, and the user releases them at `at`.
    static void dropFiles(const IconScene& scene, const QByteArray& list, const QByteArrayList& paths, QPoint at,
                          bool isMove)
    {
        auto source = std::make_unique<FakeLists>();
        FakeLists* const lists = source.get();
        scene.first->findChild<DesktopDropArea*>()->setListSource(std::move(source));
        const ForeignData data;
        const Qt::KeyboardModifiers keys = isMove ? Qt::ShiftModifier : Qt::NoModifier;
        const auto moveTo = [&] {
            QDragMoveEvent move(EventPoint(at), Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, keys);
            QCoreApplication::sendEvent(scene.window, &move);
            IconScene::settle();
            return move.isAccepted();
        };
        QDragEnterEvent enter(EventPoint(at), Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, keys);
        QCoreApplication::sendEvent(scene.window, &enter);
        QVERIFY(!moveTo());
        Q_EMIT lists->finished(lists->last, list);
        QCOMPARE(scene.value(u"lists[0][1]"_s).toByteArray(), list);
        QVERIFY(QMetaObject::invokeMethod(scene.first, "setDragList",
                                          Q_ARG(double, scene.value(u"lists[0][0]"_s).toDouble()),
                                          Q_ARG(QVariantList, QVariantList(paths.begin(), paths.end())),
                                          Q_ARG(QString, QString()), Q_ARG(QVariantList, QVariantList())));
        QVERIFY(moveTo());
        QDropEvent drop(at, Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, keys);
        QCoreApplication::sendEvent(scene.window, &drop);
        QVERIFY(drop.isAccepted());
        QCOMPARE(drop.dropAction(), Qt::CopyAction);
    }
    static QByteArrayList sorted(QByteArrayList names)
    {
        std::ranges::sort(names);
        return names;
    }
    /// The exact names in a folder. QDir leaves out a name that is not UTF-8.
    static QByteArrayList namesIn(const QByteArray& folder)
    {
        QByteArrayList names;
        std::error_code fault;
        for (const auto& entry : std::filesystem::directory_iterator(folder.toStdString(), fault)) {
            names.append(QByteArray::fromStdString(entry.path().filename().native()));
        }
        return sorted(names);
    }
    static QPointF placeOf(const IconScene& scene, const QByteArray& name)
    {
        return scene.icon(name)->position();
    }
    /// Each of these icons shows the content of its file.
    static QByteArray pictureOf(Qt::GlobalColor color)
    {
        QImage picture(4, 3, QImage::Format_RGB32);
        picture.fill(color);
        QByteArray bytes;
        QBuffer buffer(&bytes);
        return buffer.open(QIODevice::WriteOnly) && picture.save(&buffer, "PNG") ? bytes : QByteArray();
    }
    static qint64 changedOf(const Files::DesktopFolderModel& files)
    {
        return files.index(0).data(files.roleNames().key("changed")).toLongLong();
    }
    /// What a frame has in the middle of the picture. Not valid for the symbol.
    static QColor colorOf(const IconScene& scene, const QByteArray& name)
    {
        QQuickItem* const icon = scene.icon(name);
        QQuickItem* const preview = icon ? IconScene::part(icon, u"preview"_s) : nullptr;
        if (!preview) {
            return {};
        }
        const QImage frame = scene.window->grabWindow();
        const QPointF middle = preview->mapToScene(QPointF(preview->width() / 2, preview->height() / 2));
        const QColor color = frame.pixelColor((middle * frame.devicePixelRatio()).toPoint());
        return color == QColor(Qt::red) || color == QColor(Qt::blue) ? color : QColor();
    }
    static bool isLoading(IconScene& scene, const QByteArray& name)
    {
        const LoadCounter counter(scene.engine, scene.icon(name));
        return !counter.running().isEmpty();
    }
    /// The icon `name` shows the picture of `file`. While a file loads again under a new name, the
    /// icon is ready too, with the picture that it loaded under the old name.
    static bool showsPicture(const IconScene& scene, const QByteArray& name, const QByteArray& file)
    {
        QQuickItem* const icon = scene.icon(name);
        const QQuickItem* const preview = icon ? IconScene::part(icon, u"preview"_s) : nullptr;
        return preview && preview->property("ready").toBool()
            && preview->property("source").toUrl().fileName(QUrl::FullyDecoded) == QFile::decodeName(file);
    }
    static bool hasPictures(const IconScene& scene, const QByteArrayList& names)
    {
        return std::ranges::all_of(names, [&scene](const QByteArray& name) {
            return showsPicture(scene, name, name);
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
