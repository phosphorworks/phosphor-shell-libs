// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Dragging the icons of the desktop. The offscreen platform starts no real drag, so the tests send its events.

#include "dragwatch.h"
#include "icondrag.h"
#include "iconfiles.h"
#include "iconscene.h"
#include "testhome.h"

#include <PhosphorShell/PopupWindow.h>

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QQmlProperty>
#include <QQuickItemGrabResult>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSharedPointer>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>

#include <algorithm>
#include <functional>
#include <memory>

namespace IconKind = PhosphorShellDesktop::IconKind;
using PhosphorShellDesktop::IconDragData;
using namespace Qt::StringLiterals;

namespace {

std::vector<IconFile> sampleFiles()
{
    return {
        {.fileName = "Projects", .kind = IconKind::Folder},
        {.fileName = "Notes.txt"},
        {.fileName = "b\xff", .label = u"b?"_s},
        {.fileName = "browser.desktop", .kind = IconKind::AppLink, .mayLaunch = true, .label = u"Browser"_s},
        {.fileName = "mail.desktop", .kind = IconKind::AppLink, .label = u"Mail"_s},
        {.fileName = "server.desktop", .kind = IconKind::LocationLink, .label = u"Studio server"_s},
        {.fileName = "Archive", .kind = IconKind::Folder},
        {.fileName = "Trash", .kind = IconKind::Trash},
    };
}

const QPoint kFree(465, 465);
/// The picture of three or more files.
constexpr QSizeF kStack(44, 44);

// Qt 6.12 has these events with a QPointF, and it warns about the older ones.
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
using EventPoint = QPointF;
#else
using EventPoint = QPoint;
#endif

/// The desktop with an app that copies and moves files, and a drag above it.
class DragScene : public IconScene
{
public:
    explicit DragScene(IconFilesModel& model)
        : IconScene(&model)
        , files(model)
    {
        object->setProperty("acceptsFiles", true);
        object->setProperty("sameDisk", QVariantList{"Projects"_ba});
        settle();
    }

    /// The user drags these icons, and holds the one with the number `grabbed`.
    void take(const QByteArrayList& names, int grabbed = 0)
    {
        std::vector<PhosphorShellDesktop::DraggedIcon> icons;
        for (const QByteArray& name : names) {
            icons.push_back({name, files.hasIds ? files.idOf(name) : QString()});
        }
        selection->select(QVariantList(names.begin(), names.end()));
        data = std::make_unique<IconDragData>(icons, grabbed);
        isInside = false;
    }

    /// True when the desktop takes the drag here.
    bool moveTo(QPoint at, Qt::KeyboardModifiers modifiers = {})
    {
        if (!isInside) {
            QDragEnterEvent enter(EventPoint(at), kActions, data.get(), Qt::LeftButton, modifiers);
            QCoreApplication::sendEvent(window, &enter);
            isInside = true;
        }
        QDragMoveEvent move(EventPoint(at), kActions, data.get(), Qt::LeftButton, modifiers);
        QCoreApplication::sendEvent(window, &move);
        settle();
        answer = move.isAccepted() ? move.dropAction() : Qt::IgnoreAction;
        return move.isAccepted();
    }
    bool moveTo(const QByteArray& name, Qt::KeyboardModifiers modifiers = {})
    {
        return moveTo(centerOf(icon(name)), modifiers);
    }

    void leave()
    {
        QDragLeaveEvent event;
        QCoreApplication::sendEvent(window, &event);
        isInside = false;
        settle();
    }

    bool drop(QPoint at, Qt::KeyboardModifiers modifiers = {})
    {
        QDropEvent event(at, kActions, data.get(), Qt::LeftButton, modifiers);
        QCoreApplication::sendEvent(window, &event);
        isInside = false;
        settle();
        return event.isAccepted();
    }

    /// The text at the pointer, or an empty one when none shows.
    [[nodiscard]] QString text() const
    {
        for (QQuickItem* const view : {first, second}) {
            const QQuickItem* const plate = part(view, u"dropText"_s);
            if (plate->isVisible()) {
                return plate->property("text").toString();
            }
        }
        return {};
    }
    [[nodiscard]] QRectF plate(QQuickItem* view) const
    {
        const QQuickItem* const item = part(view, u"dropText"_s);
        return {item->position(), item->size()};
    }

    [[nodiscard]] QByteArrayList framed() const
    {
        QByteArrayList names;
        for (QQuickItem* const view : {first, second}) {
            const QList<QQuickItem*> all = icons(view);
            for (const QQuickItem* const item : all) {
                if (item->property("dropTarget").toBool()) {
                    names.append(nameOf(item));
                }
            }
        }
        return names;
    }

    [[nodiscard]] QPointF cell(const QByteArray& name) const
    {
        const QQuickItem* const item = icon(name);
        return {item->property("column").toDouble(), item->property("row").toDouble()};
    }

    /// What the app was asked, for example ("moveInto", names, ids, folder, id).
    [[nodiscard]] QVariantList drops() const
    {
        return value(u"drops"_s).toList();
    }

    static constexpr Qt::DropActions kActions = Qt::CopyAction | Qt::MoveAction;

    IconFilesModel& files;
    std::unique_ptr<QMimeData> data;
    bool isInside = false;
    Qt::DropAction answer = Qt::IgnoreAction;
};

QVariantList asList(const QByteArrayList& names)
{
    return {names.begin(), names.end()};
}

} // namespace

class TestIconDrag : public QObject
{
    Q_OBJECT

public Q_SLOTS:
    void listed()
    {
        if (m_whenListed) {
            m_whenListed();
        }
    }

private:
    /// This picture is asked for last, so the picture of an earlier drag is there when it is.
    static bool waitForPicture(const DragScene& scene)
    {
        const QSharedPointer<QQuickItemGrabResult> later = scene.first->grabToImage();
        QSignalSpy isThere(later.data(), &QQuickItemGrabResult::ready);
        const bool came = QTest::qWaitFor([&isThere] {
            return isThere.count() == 1;
        });
        IconScene::settle();
        return came;
    }

    std::function<void()> m_whenListed;

private Q_SLOTS:
    void initTestCase()
    {
        // The app does this for the menus.
        qmlRegisterType<PhosphorShell::PopupWindow>("Phosphor.Shell", 1, 0, "PopupWindow");
    }

    void iconsGoToAnotherPlace()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        const QPointF distance = scene.cell("b\xff") - scene.cell("Notes.txt");
        scene.take({"Notes.txt", "b\xff"});
        QVERIFY(scene.moveTo(QPoint(300, 200)));
        QCOMPARE(scene.answer, Qt::MoveAction);
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        QVERIFY(scene.drop({300, 200}));
        // The icon in the hand is below the pointer.
        QCOMPARE(scene.cell("Notes.txt"), QPointF(2, 1));
        QCOMPARE(scene.cell("b\xff") - scene.cell("Notes.txt"), distance);
        QCOMPARE(scene.drops(), QVariantList());
        QCOMPARE(scene.warnings, QStringList());
    }

    void theIconInTheHandIsBelowThePointer()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        const QPointF distance = scene.cell("Notes.txt") - scene.cell("b\xff");
        scene.take({"Notes.txt", "b\xff"}, 1);
        QVERIFY(scene.moveTo(QPoint(300, 300)));
        QVERIFY(scene.drop({300, 300}));
        QCOMPARE(scene.cell("b\xff"), QPointF(2, 2));
        QCOMPARE(scene.cell("Notes.txt") - scene.cell("b\xff"), distance);
    }

    // A folder never goes into itself, and the trash not into the trash.
    void ontoItself_data()
    {
        QTest::addColumn<QByteArrayList>("names");
        QTest::addColumn<QByteArray>("target");
        QTest::newRow("a folder") << QByteArrayList{"Projects"} << "Projects"_ba;
        QTest::newRow("a folder and a file") << QByteArrayList{"Notes.txt", "Projects"} << "Projects"_ba;
        QTest::newRow("the trash") << QByteArrayList{"Trash"} << "Trash"_ba;
        QTest::newRow("the trash and a file") << QByteArrayList{"Notes.txt", "Trash"} << "Trash"_ba;
    }
    void ontoItself()
    {
        QFETCH(const QByteArrayList, names);
        QFETCH(const QByteArray, target);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        const QPointF before = scene.cell(target);
        scene.take(names, int(names.size()) - 1);
        QVERIFY(scene.moveTo(target));
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        QVERIFY(scene.drop(IconScene::centerOf(scene.icon(target))));
        QCOMPARE(scene.drops(), QVariantList());
        QCOMPARE(scene.cell(target), before);
    }

    void iconsGoToAnotherMonitor()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.object->setProperty("secondWidth", 500);
        IconScene::settle();
        scene.take({"Notes.txt"});
        QVERIFY(scene.moveTo(QPoint(300, 200)));
        QVERIFY(scene.moveTo(QPoint(700, 200)));
        QVERIFY(scene.drop({700, 200}));
        QVERIFY(IconScene::icons(scene.second).size() == 1);
        QCOMPARE(scene.cell("Notes.txt"), QPointF(1, 1));
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
    }

    // An icon that takes no files is as a taken cell: the nearest free one counts.
    void ontoAnIconThatTakesNoFiles()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.take({"Notes.txt"});
        for (const char* const name : {"b\xff", "browser.desktop", "server.desktop"}) {
            QVERIFY(scene.moveTo(name));
            QCOMPARE(scene.text(), QString());
            QCOMPARE(scene.framed(), QByteArrayList());
        }
        // The app onto a folder is the same.
        scene.leave();
        const QPointF folder = scene.cell("Projects");
        scene.take({"browser.desktop"});
        QVERIFY(scene.moveTo("Projects"));
        QCOMPARE(scene.framed(), QByteArrayList());
        QVERIFY(scene.drop(IconScene::centerOf(scene.icon("Projects"))));
        QCOMPARE(scene.cell("Projects"), folder);
        QVERIFY(scene.cell("browser.desktop") != folder);
        QCOMPARE(scene.drops(), QVariantList());
    }

    void theTexts_data()
    {
        QTest::addColumn<QByteArrayList>("names");
        QTest::addColumn<QByteArray>("target");
        QTest::addColumn<int>("modifiers");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("asked");
        const QByteArrayList one{"Notes.txt"};
        const QByteArrayList three{"Notes.txt", "b\xff", "server.desktop"};
        const int ctrl = int(Qt::ControlModifier);
        const int shift = int(Qt::ShiftModifier);
        const auto row = [](const char* name, const QByteArrayList& names, const char* target, int modifiers,
                            const char* text, const char* asked) {
            QTest::newRow(name) << names << QByteArray(target) << modifiers << QString::fromUtf8(text)
                                << QString::fromUtf8(asked);
        };
        row("one into a folder", one, "Projects", 0, "Move Notes.txt to Projects", "moveInto");
        row("three into a folder", three, "Projects", 0, "Move 3 items to Projects", "moveInto");
        row("Ctrl into a folder", three, "Projects", ctrl, "Copy 3 items to Projects", "copyInto");
        row("another disk", three, "Archive", 0, "Copy 3 items to Archive", "copyInto");
        row("Shift to another disk", three, "Archive", shift, "Move 3 items to Archive", "moveInto");
        row("Ctrl on the desktop", three, "", ctrl, "Copy 3 items to the desktop", "copyHere");
        row("one to the trash", one, "Trash", 0, "Move Notes.txt to the trash", "trash");
        row("three to the trash", three, "Trash", 0, "Move 3 items to the trash", "trash");
        row("a folder to the trash", {"Projects"}, "Trash", 0, "Move Projects to the trash", "trash");
        row("one app to the trash", {"browser.desktop"}, "Trash", 0, "Remove Browser from desktop", "remove");
        row("two apps to the trash", {"browser.desktop", "mail.desktop"}, "Trash", 0, "Remove 2 items from desktop",
            "remove");
        row("a file and an app to the trash", {"Notes.txt", "browser.desktop"}, "Trash", 0, "Move 2 items to the trash",
            "trash");
    }
    void theTexts()
    {
        QFETCH(const QByteArrayList, names);
        QFETCH(const QByteArray, target);
        QFETCH(const int, modifiers);
        QFETCH(const QString, text);
        QFETCH(const QString, asked);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.take(names);
        const QPoint at = target.isEmpty() ? kFree : IconScene::centerOf(scene.icon(target));
        const auto keys = Qt::KeyboardModifiers(modifiers);
        QVERIFY(scene.moveTo(at, keys));
        QCOMPARE(scene.text(), text);
        QCOMPARE(scene.framed(), target.isEmpty() ? QByteArrayList() : QByteArrayList{target});
        QCOMPARE(scene.answer, text.startsWith(u"Copy"_s) ? Qt::CopyAction : Qt::MoveAction);
        QCOMPARE(scene.drops(), QVariantList());
        const QPointF before = scene.cell(names.first());

        QVERIFY(scene.drop(at, keys));
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        QCOMPARE(scene.drops().size(), 1);
        const QVariantList what = scene.drops()[0].toList();
        QCOMPARE(what[0].toString(), asked);
        QCOMPARE(what[1].toList(), asList(names));
        QStringList ids;
        for (const QByteArray& name : names) {
            ids.append(files.idOf(name));
        }
        if (asked == "copyInto"_L1) {
            QCOMPARE(what[2].toByteArray(), target);
            QCOMPARE(what[3].toString(), files.idOf(target));
        } else if (asked == "copyHere"_L1) {
            QCOMPARE(what[2].toDouble(), (465 - 16 - 48) / 100.0);
            QCOMPARE(what[3].toDouble(), (465 - 16 - 53) / 110.0);
        } else {
            QCOMPARE(what[2].toStringList(), ids);
        }
        if (asked == "moveInto"_L1) {
            QCOMPARE(what[3].toByteArray(), target);
            QCOMPARE(what[4].toString(), files.idOf(target));
        }
        // The view starts no file action, and no icon goes away or to another place.
        QCOMPARE(scene.cell(names.first()), before);
        QCOMPARE(scene.warnings, QStringList());
    }

    void whatTheDesktopRefuses_data()
    {
        QTest::addColumn<QByteArrayList>("names");
        QTest::addColumn<QByteArray>("target");
        QTest::addColumn<int>("modifiers");
        const int ctrl = int(Qt::ControlModifier);
        QTest::newRow("Ctrl to the trash") << QByteArrayList{"Notes.txt"} << "Trash"_ba << ctrl;
        QTest::newRow("Ctrl with an app") << QByteArrayList{"Notes.txt", "browser.desktop"} << ""_ba << ctrl;
        QTest::newRow("Ctrl with an app to the trash") << QByteArrayList{"browser.desktop"} << "Trash"_ba << ctrl;
        QTest::newRow("Ctrl with the trash") << QByteArrayList{"Trash"} << "Projects"_ba << ctrl;
        QTest::newRow("a file and an app into a folder")
            << QByteArrayList{"Notes.txt", "browser.desktop"} << "Projects"_ba << 0;
        QTest::newRow("a file and the trash into a folder")
            << QByteArrayList{"Notes.txt", "Trash"} << "Projects"_ba << 0;
    }
    void whatTheDesktopRefuses()
    {
        QFETCH(const QByteArrayList, names);
        QFETCH(const QByteArray, target);
        QFETCH(const int, modifiers);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.take(names);
        const QPointF before = scene.cell(names.first());
        const QPoint at = target.isEmpty() ? kFree : IconScene::centerOf(scene.icon(target));
        QVERIFY(!scene.moveTo(at, Qt::KeyboardModifiers(modifiers)));
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        scene.drop(at, Qt::KeyboardModifiers(modifiers));
        QCOMPARE(scene.drops(), QVariantList());
        QCOMPARE(scene.cell(names.first()), before);
        // The next move can be above a place that takes it.
        scene.isInside = false;
        QVERIFY(!scene.moveTo(at, Qt::KeyboardModifiers(modifiers)));
        QVERIFY(scene.moveTo(kFree));
    }

    // The menu entry and the drop do the same with the same files.
    void anAppOntoTheTrashIsTheMenuEntry_data()
    {
        QTest::addColumn<QByteArrayList>("names");
        QTest::addColumn<QByteArray>("request");
        QTest::newRow("one app") << QByteArrayList{"browser.desktop"} << "remove"_ba;
        QTest::newRow("two apps") << QByteArrayList{"mail.desktop", "browser.desktop"} << "remove"_ba;
        QTest::newRow("a file and two apps")
            << QByteArrayList{"mail.desktop", "Notes.txt", "browser.desktop"} << "trash"_ba;
        QTest::newRow("a file") << QByteArrayList{"Notes.txt"} << "trash"_ba;
    }
    void anAppOntoTheTrashIsTheMenuEntry()
    {
        QFETCH(const QByteArrayList, names);
        QFETCH(const QByteArray, request);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        QQmlComponent component(&scene.engine);
        component.setData("import Phosphor.Desktop\nIconMenu { anchors.fill: parent }", QUrl());
        const std::unique_ptr<QObject> menu(
            component.createWithInitialProperties({{u"parent"_s, QVariant::fromValue(scene.first)}}));
        QVERIFY2(menu, qPrintable(component.errorString()));
        QSignalSpy remove(menu.get(), SIGNAL(removeRequested()));
        QSignalSpy trash(menu.get(), SIGNAL(trashRequested()));

        scene.take(names);
        QMetaObject::invokeMethod(menu.get(), "openFor", Q_ARG(PhosphorShellDesktop::IconSelection*, scene.selection),
                                  Q_ARG(QPointF, QPointF(100, 100)));
        // The entry with the key Delete.
        const QVariantList entries = menu->property("entries").toList();
        const auto entry = std::ranges::find_if(entries, [](const QVariant& one) {
            return one.toMap().value(u"shortcut"_s).toString() == "Del"_L1;
        });
        QVERIFY(entry != entries.end());
        entry->toMap().value(u"run"_s).value<QJSValue>().call();
        QCOMPARE(remove.count(), request == "remove" ? 1 : 0);
        QCOMPARE(trash.count(), request == "trash" ? 1 : 0);
        // The app takes the selected icons for an entry of the menu.
        const QByteArrayList fromMenu = scene.selection->names();
        QMetaObject::invokeMethod(menu.get(), "close");

        QVERIFY(scene.moveTo("Trash"));
        const bool isRemove = scene.text().startsWith(u"Remove "_s) && scene.text().endsWith(u" from desktop"_s);
        QCOMPARE(isRemove, request == "remove");
        QVERIFY(scene.drop(IconScene::centerOf(scene.icon("Trash"))));
        QCOMPARE(scene.drops().size(), 1);
        QCOMPARE(scene.drops()[0].toList()[0].toByteArray(), request);
        QCOMPARE(scene.drops()[0].toList()[1].toList(), asList(fromMenu));
    }

    void lockedPlaces()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.places->setLocked(true);
        const QPointF before = scene.cell("Notes.txt");
        scene.take({"Notes.txt"});
        QVERIFY(!scene.moveTo(kFree));
        QCOMPARE(scene.text(), QString());
        QVERIFY(scene.moveTo("Projects"));
        QCOMPARE(scene.text(), u"Move Notes.txt to Projects"_s);
        QVERIFY(scene.moveTo(kFree, Qt::ControlModifier));
        QCOMPARE(scene.text(), u"Copy Notes.txt to the desktop"_s);
        QVERIFY(scene.moveTo("Trash"));
        // The user locks them while the pointer rests above a free place.
        scene.places->setLocked(false);
        QVERIFY(scene.moveTo(kFree));
        scene.places->setLocked(true);
        scene.drop(kFree);
        QCOMPARE(scene.cell("Notes.txt"), before);
        QCOMPARE(scene.drops(), QVariantList());
    }

    // An app that does nothing with files gets no request, and the user sees no text that is not true.
    void anAppThatTakesNoFiles()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.object->setProperty("acceptsFiles", false);
        scene.take({"Notes.txt"});
        for (const char* const name : {"Projects", "Trash"}) {
            QVERIFY(scene.moveTo(name));
            QCOMPARE(scene.text(), QString());
            QCOMPARE(scene.framed(), QByteArrayList());
            QVERIFY(!scene.moveTo(name, Qt::ControlModifier));
        }
        QVERIFY(scene.moveTo("Trash"));
        scene.drop(IconScene::centerOf(scene.icon("Trash")));
        QCOMPARE(scene.drops(), QVariantList());
    }

    // The drop does what the last text said, or nothing.
    void aChangeBeforeTheDrop_data()
    {
        QTest::addColumn<QString>("change");
        for (const char* const change :
             {"the folder goes away", "another folder takes its name", "the folder has a new name", "a file goes away",
              "another file takes its name", "a file has a new name", "the folder becomes a file",
              "the disk of the folder changes", "the icons hide"}) {
            QTest::newRow(change) << QString::fromLatin1(change);
        }
    }
    void aChangeBeforeTheDrop()
    {
        QFETCH(const QString, change);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.take({"Notes.txt", "b\xff"});
        const QPoint at = IconScene::centerOf(scene.icon("Projects"));
        QVERIFY(scene.moveTo(at));
        QCOMPARE(scene.text(), u"Move 2 items to Projects"_s);
        if (change == "the folder goes away"_L1) {
            files.remove("Projects");
        } else if (change == "another folder takes its name"_L1) {
            files.replace("Projects");
        } else if (change == "the folder has a new name"_L1) {
            files.rename("Projects", "Work");
        } else if (change == "a file goes away"_L1) {
            files.remove("b\xff");
        } else if (change == "another file takes its name"_L1) {
            files.replace("b\xff");
        } else if (change == "a file has a new name"_L1) {
            files.rename("b\xff", "c");
        } else if (change == "the folder becomes a file"_L1) {
            files.change("Projects", {.fileName = "Projects"});
        } else if (change == "the disk of the folder changes"_L1) {
            scene.object->setProperty("sameDisk", QVariantList());
        } else {
            scene.object->setProperty("shown", false);
        }
        IconScene::settle();
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        // The source waits for a long time when the desktop takes a drag and refuses its drop.
        QVERIFY(scene.drop(at));
        QCOMPARE(scene.drops(), QVariantList());
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        QCOMPARE(scene.warnings, QStringList());
    }

    // The desktop follows the files a moment later. A drop in that moment looks at them itself.
    void aChangeInTheMomentOfTheDrop()
    {
        for (const char* const changed : {"Projects", "Notes.txt"}) {
            IconFilesModel files(sampleFiles());
            DragScene scene(files);
            scene.take({"Notes.txt"});
            const QPoint at = IconScene::centerOf(scene.icon("Projects"));
            QVERIFY(scene.moveTo(at));
            QCOMPARE(scene.text(), u"Move Notes.txt to Projects"_s);
            files.replace(changed);
            QVERIFY(scene.drop(at));
            QCOMPARE(scene.drops(), QVariantList());
        }
    }

    // The text goes at once, and the next move tells what is true then.
    void aFileThatGoesDuringTheDrag()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.take({"b\xff", "Notes.txt"});
        QVERIFY(scene.moveTo("Projects"));
        QCOMPARE(scene.text(), u"Move 2 items to Projects"_s);
        files.remove("b\xff");
        IconScene::settle();
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        QVERIFY(scene.moveTo("Projects"));
        QCOMPARE(scene.text(), u"Move Notes.txt to Projects"_s);
        // An unrelated file changes nothing.
        files.add({.fileName = "new"});
        IconScene::settle();
        QCOMPARE(scene.text(), u"Move Notes.txt to Projects"_s);
        files.remove("Notes.txt");
        IconScene::settle();
        QVERIFY(!scene.moveTo("Projects"));
        QVERIFY(!scene.moveTo(kFree));
        scene.drop(kFree);
        QCOMPARE(scene.drops(), QVariantList());
    }

    void aSourceWithNoIds()
    {
        IconFilesModel files(sampleFiles());
        files.hasIds = false;
        DragScene scene(files);
        scene.take({"Notes.txt"});
        QVERIFY(scene.moveTo("Projects"));
        QVERIFY(scene.drop(IconScene::centerOf(scene.icon("Projects"))));
        QCOMPARE(scene.drops().size(), 1);
        QCOMPARE(scene.drops()[0].toList()[2].toStringList(), QStringList{QString()});
    }

    // The keys count at the last move. The user saw the text for them.
    void anotherKeyAtTheDrop()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.take({"Notes.txt"});
        const QPoint at = IconScene::centerOf(scene.icon("Projects"));
        QVERIFY(scene.moveTo(at, Qt::ControlModifier));
        QCOMPARE(scene.text(), u"Copy Notes.txt to Projects"_s);
        QVERIFY(scene.drop(at));
        QCOMPARE(scene.drops().size(), 1);
        QCOMPARE(scene.drops()[0].toList()[0].toString(), u"copyInto"_s);
    }

    // Escape, and a drag that goes to another window.
    void aDragThatLeaves()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.take({"Notes.txt"});
        QVERIFY(scene.moveTo("Projects"));
        scene.leave();
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        QCOMPARE(scene.drops(), QVariantList());
        QVERIFY(scene.moveTo("Projects"));
        QCOMPARE(scene.text(), u"Move Notes.txt to Projects"_s);
    }

    void theMonitorGoesDuringTheDrag()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.object->setProperty("secondWidth", 500);
        IconScene::settle();
        QVERIFY(scene.places->move({"Projects"_ba}, u"DP-2"_s, 0, 0));
        IconScene::settle();
        scene.take({"Notes.txt"});
        const QPoint at = IconScene::centerOf(scene.icon("Projects"));
        QVERIFY(scene.moveTo(at));
        QCOMPARE(scene.text(), u"Move Notes.txt to Projects"_s);
        scene.object->setProperty("secondWidth", 0);
        IconScene::settle();
        QCOMPARE(scene.text(), QString());
        scene.drop(at);
        QCOMPARE(scene.drops(), QVariantList());
        QCOMPARE(scene.warnings, QStringList());
    }

    // The desktop takes no files from another program, and says so with no text.
    void aDragOfAnotherProgram()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        auto data = std::make_unique<QMimeData>();
        data->setUrls({QUrl(u"file:///tmp/a"_s)});
        data->setData(u"application/x-desktop-icons"_s, {});
        scene.data = std::move(data);
        QVERIFY(!scene.moveTo("Projects"));
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        scene.drop(IconScene::centerOf(scene.icon("Projects")));
        QCOMPARE(scene.drops(), QVariantList());
    }

    // The text stays on the monitor and beside the pointer, and the verb and the number stay readable.
    void thePlaceOfTheText()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.take({"Notes.txt", "b\xff"});
        const QRectF area(16, 16, 468, 468);
        QVERIFY(scene.moveTo(QPoint(200, 300), Qt::ControlModifier));
        QCOMPARE(scene.plate(scene.first).topLeft(), QPointF(252, 312));
        for (const QPoint at : {QPoint(20, 300), QPoint(480, 300), QPoint(480, 480), QPoint(20, 480), QPoint(250, 490),
                                QPoint(498, 300), QPoint(250, 498), QPoint(499, 499)}) {
            QVERIFY(scene.moveTo(at, Qt::ControlModifier));
            QVERIFY2(area.contains(scene.plate(scene.first)), qPrintable(u"%1, %2"_s.arg(at.x()).arg(at.y())));
            QVERIFY(!scene.plate(scene.first).intersects(QRectF(at, kStack)));
        }
    }

    // Neither side of the pointer has room for the whole text. The picture of the drag still covers none of it.
    void aLongTextBesideTheStack_data()
    {
        QTest::addColumn<double>("textScale");
        QTest::newRow("100 %") << 1.0;
        QTest::newRow("125 %") << 1.25;
    }
    void aLongTextBesideTheStack()
    {
        QFETCH(const double, textScale);
        const QByteArray longFile = QByteArray(200, 'm') + ".txt";
        const QByteArray longFolder(200, 'w');
        IconFilesModel files({{.fileName = longFile},
                              {.fileName = longFolder, .kind = IconKind::Folder},
                              {.fileName = "Projects", .kind = IconKind::Folder}});
        DragScene scene(files);
        auto* const metrics = scene.engine.singletonInstance<QObject*>("Phosphor.Design", "Metrics");
        QVERIFY(metrics);
        const QVariant before = metrics->property("textScale");
        const auto restore = qScopeGuard([&] {
            metrics->setProperty("textScale", before);
        });
        QVERIFY(metrics->setProperty("textScale", textScale));
        scene.window->resize(1080, 500);
        scene.object->setProperty("firstWidth", 1080);
        IconScene::settle();
        const QRectF area(16, 16, 1048, 468);
        scene.take({longFile});
        for (int column = 0; column < 10; ++column) {
            scene.places->move({longFolder}, u"DP-1"_s, column, 1);
            IconScene::settle();
            QCOMPARE(scene.cell(longFolder), QPointF(column, 1));
            const QPoint at = IconScene::centerOf(scene.icon(longFolder));
            QVERIFY(scene.moveTo(at));
            const QByteArray where = QByteArray::number(at.x()) + ": " + scene.text().toUtf8();
            QVERIFY2(scene.text().startsWith(u"Copy mmm"_s), where.constData());
            QVERIFY2(scene.text().contains(u"m\u2026 to www"_s), where.constData());
            QVERIFY2(area.contains(scene.plate(scene.first)), where.constData());
            QVERIFY2(!scene.plate(scene.first).intersects(QRectF(at, kStack)), where.constData());
        }
        scene.take({longFile, "Projects"});
        QVERIFY(scene.moveTo(longFolder));
        QVERIFY(scene.text().startsWith(u"Copy 2 items to www"_s));
    }

    void longNames()
    {
        const QByteArray longFile = QByteArray(200, 'm') + ".txt";
        const QByteArray longFolder(200, 'w');
        IconFilesModel files({{.fileName = longFile},
                              {.fileName = "a"},
                              {.fileName = longFolder, .kind = IconKind::Folder},
                              {.fileName = "Projects", .kind = IconKind::Folder},
                              {.fileName = "%2", .label = u"%2"_s}});
        DragScene scene(files);
        const QRectF area(16, 16, 468, 468);
        scene.take({longFile});
        QVERIFY(scene.moveTo("Projects", Qt::ControlModifier));
        QVERIFY(scene.text().startsWith(u"Copy mmmmmmmm"_s));
        QVERIFY(scene.text().endsWith(u"\u2026 to Projects"_s));
        QVERIFY(area.contains(scene.plate(scene.first)));
        QVERIFY(scene.moveTo(longFolder));
        QVERIFY(scene.text().contains(u"mmmm\u2026 to wwww"_s));
        QVERIFY(scene.text().endsWith(u"w\u2026"_s));
        QVERIFY(area.contains(scene.plate(scene.first)));
        scene.leave();
        scene.take({longFile, "a"});
        QVERIFY(scene.moveTo(longFolder));
        QVERIFY(scene.text().startsWith(u"Copy 2 items to wwwwww"_s));
        QVERIFY(area.contains(scene.plate(scene.first)));
        // A wide monitor has no text from one side to the other.
        scene.window->resize(3000, 500);
        scene.object->setProperty("firstWidth", 3000);
        IconScene::settle();
        QVERIFY(scene.moveTo(longFolder));
        QVERIFY(scene.plate(scene.first).width() <= 620);
        QVERIFY(scene.plate(scene.first).width() > 500);
        // A name is no place for another name.
        scene.leave();
        scene.take({"%2"});
        QVERIFY(scene.moveTo("Projects", Qt::ControlModifier));
        QCOMPARE(scene.text(), u"Copy %2 to Projects"_s);
        QCOMPARE(scene.warnings, QStringList());
    }

    void theStartOfADrag()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        DragWatch watch;
        const QPoint from = IconScene::centerOf(scene.icon("Notes.txt"));
        scene.press("b\xff");
        scene.drag(from, from + QPoint(40, 40));
        QTRY_COMPARE(watch.count, 1);
        scene.release(from + QPoint(40, 40));
        // An icon that was not selected goes alone.
        QCOMPARE(watch.names, QByteArrayList{"Notes.txt"});
        QCOMPARE(watch.ids, QStringList{files.idOf("Notes.txt")});
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
        // The pointer holds the corner of the picture of one file.
        QCOMPARE(watch.hotSpot, QPoint());
        QCOMPARE(watch.picture.deviceIndependentSize(), QSizeF(32, 32));
        const QImage image = watch.picture.toImage();
        QCOMPARE(image.pixelColor(0, 0).alpha(), 0);
        QCOMPARE(image.pixelColor(image.width() / 2, 3).alpha(), 255);
        // Another program gets no name of a file.
        QCOMPARE(watch.formats, QStringList{u"application/x-desktop-icons"_s});

        // The selected icons go together.
        scene.press("b\xff", Qt::LeftButton, Qt::ControlModifier);
        scene.press("Trash", Qt::LeftButton, Qt::ControlModifier);
        scene.press("Archive", Qt::LeftButton, Qt::ControlModifier);
        scene.drag(IconScene::centerOf(scene.icon("Trash")), kFree);
        QTRY_COMPARE(watch.count, 2);
        scene.release(kFree);
        QCOMPARE(watch.names, scene.selection->names());
        QCOMPARE(watch.names.size(), 4);
        QCOMPARE(watch.grabbed, "Trash"_ba);
        QCOMPARE(watch.picture.deviceIndependentSize(), QSizeF(44, 44));
        QCOMPARE(scene.warnings, QStringList());
    }

    // Another program can copy or move the files. The offscreen platform gives no answer of another program.
    void theListForOtherPrograms()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        DragWatch watch;
        const QByteArray list = "file:///d/Notes.txt\r\nfile:///d/b%FF\r\n";
        scene.object->setProperty("givesLists", true);
        scene.object->setProperty("list", list);
        scene.selection->select({"Notes.txt"_ba, "b\xff"_ba});
        const QByteArrayList names = scene.selection->names();
        scene.drag(IconScene::centerOf(scene.icon("Notes.txt")), kFree);
        QTRY_COMPARE(watch.count, 1);
        scene.release(kFree);
        QCOMPARE(watch.list, list);
        QCOMPARE(watch.formats, (QStringList{u"application/x-desktop-icons"_s, u"text/uri-list"_s}));
        QVERIFY(!watch.offersPortal);
        QCOMPARE(watch.actions, DragScene::kActions);
        QCOMPARE(watch.names, names);
        // The app gave the list one time, for the icons of the drag.
        QCOMPARE(scene.value(u"listed"_s).toList(), (QVariantList{QVariant(asList(names))}));
        QCOMPARE(scene.drops(), QVariantList());
        QCOMPARE(scene.warnings, QStringList());

        // The own desktop still knows its icons.
        scene.data = std::make_unique<IconDragData>(
            std::vector<PhosphorShellDesktop::DraggedIcon>{{"Notes.txt", files.idOf("Notes.txt")}}, 0, list);
        QVERIFY(scene.moveTo("Projects"));
        QCOMPARE(scene.text(), u"Move Notes.txt to Projects"_s);
        // Above another window, nothing of it shows.
        scene.leave();
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
    }

    // As in the menu, the trash and the link of an app have no copy.
    void aDragWithNoList_data()
    {
        QTest::addColumn<QByteArrayList>("names");
        QTest::addColumn<bool>("givesLists");
        QTest::addColumn<QByteArray>("list");
        QTest::addColumn<int>("calls");
        const QByteArray list = "file:///d/a\r\n";
        QTest::newRow("no function") << QByteArrayList{"Notes.txt"} << false << list << 0;
        QTest::newRow("an empty list") << QByteArrayList{"Notes.txt"} << true << QByteArray() << 1;
        QTest::newRow("the trash") << QByteArrayList{"Trash"} << true << list << 0;
        QTest::newRow("an app") << QByteArrayList{"browser.desktop"} << true << list << 0;
        QTest::newRow("a file and an app") << QByteArrayList{"Notes.txt", "mail.desktop"} << true << list << 0;
        QTest::newRow("a file and the trash") << QByteArrayList{"Notes.txt", "Trash"} << true << list << 0;
    }
    void aDragWithNoList()
    {
        QFETCH(const QByteArrayList, names);
        QFETCH(const bool, givesLists);
        QFETCH(const QByteArray, list);
        QFETCH(const int, calls);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        DragWatch watch;
        scene.object->setProperty("givesLists", givesLists);
        scene.object->setProperty("list", list);
        scene.selection->select(asList(names));
        scene.drag(IconScene::centerOf(scene.icon(names.first())), kFree);
        QTRY_COMPARE(watch.count, 1);
        scene.release(kFree);
        QCOMPARE(watch.formats, QStringList{u"application/x-desktop-icons"_s});
        QCOMPARE(scene.value(u"listed"_s).toList().size(), calls);
        QCOMPARE(scene.warnings, QStringList());
    }

    // The user can still drag the icons on the desktop.
    void aFaultOfTheApp_data()
    {
        QTest::addColumn<int>("warnings");
        QTest::newRow("undefined") << 0;
        QTest::newRow("throws") << 1;
        QTest::newRow("text") << 1;
        QTest::newRow("other bytes") << 1;
    }
    void aFaultOfTheApp()
    {
        QFETCH(const int, warnings);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        DragWatch watch;
        scene.object->setProperty("givesLists", true);
        scene.object->setProperty("listFault", QString::fromUtf8(QTest::currentDataTag()));
        const QPoint from = IconScene::centerOf(scene.icon("Notes.txt"));
        if (warnings > 0) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"DesktopIcons: .*other programs"_s));
        }
        scene.drag(from, kFree);
        QTRY_COMPARE(watch.count, 1);
        scene.release(kFree);
        QCOMPARE(watch.formats, QStringList{u"application/x-desktop-icons"_s});
        QCOMPARE(scene.warnings, QStringList());

        // Where nobody can take the icons, there is no drag.
        scene.places->setLocked(true);
        scene.object->setProperty("acceptsFiles", false);
        if (warnings > 0) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"DesktopIcons: .*other programs"_s));
        }
        scene.drag(from, kFree);
        QVERIFY(waitForPicture(scene));
        scene.release(kFree);
        QCOMPARE(watch.count, 1);
        scene.places->setLocked(false);
        scene.object->setProperty("givesLists", false);
        scene.drag(from, kFree);
        QTRY_VERIFY(watch.count > 1);
        scene.release(kFree);
        QCOMPARE(watch.count, 2);
    }

    // The app waits for something, and the user holds another icon then.
    void aListThatTakesTime()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        DragWatch watch;
        scene.object->setProperty("givesLists", true);
        scene.object->setProperty("list", "file:///d/a\r\n"_ba);
        const QPoint from = IconScene::centerOf(scene.icon("Notes.txt"));
        const QPoint held = IconScene::centerOf(scene.icon("Archive"));
        int calls = 0;
        m_whenListed = [&calls, window = scene.window, from, held] {
            ++calls;
            QTest::mouseRelease(window, Qt::LeftButton, {}, from);
            QTest::mousePress(window, Qt::LeftButton, {}, held);
        };
        const auto clean = qScopeGuard([this] {
            m_whenListed = nullptr;
        });
        QVERIFY(connect(scene.object.get(), SIGNAL(listedChanged()), this, SLOT(listed())));
        QTest::mousePress(scene.window, Qt::LeftButton, {}, from);
        for (int step = 1; step <= 4 && calls == 0; ++step) {
            scene.moveOnly(from + QPoint(10 * step, 0));
        }
        QCOMPARE(calls, 1);
        QVERIFY(waitForPicture(scene));
        scene.release(held);
        QCOMPARE(watch.count, 0);
        m_whenListed = nullptr;
        scene.drag(from, kFree);
        QTRY_VERIFY(watch.count > 0);
        scene.release(kFree);
        QCOMPARE(watch.count, 1);
    }

    // The desktop itself takes nothing here, but another program can.
    void aDragOnlyForOtherPrograms()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        DragWatch watch;
        scene.places->setLocked(true);
        scene.object->setProperty("acceptsFiles", false);
        scene.object->setProperty("givesLists", true);
        scene.object->setProperty("list", "file:///d/Notes.txt\r\n"_ba);
        const QPoint app = IconScene::centerOf(scene.icon("browser.desktop"));
        scene.drag(app, kFree); // nobody takes this one
        QVERIFY(waitForPicture(scene));
        QCOMPARE(watch.count, 0);
        scene.release(kFree);
        scene.drag(IconScene::centerOf(scene.icon("Notes.txt")), kFree);
        QTRY_VERIFY(watch.count > 0);
        scene.release(kFree);
        QCOMPARE(watch.count, 1);
        QCOMPARE(watch.names, QByteArrayList{"Notes.txt"});
        QCOMPARE(watch.list, "file:///d/Notes.txt\r\n"_ba);
    }

    // The picture needs a moment. The drag still has the icons that the user took.
    void aFileThatGoesBeforeTheStart()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        DragWatch watch;
        scene.selection->select({"Notes.txt"_ba, "b\xff"_ba, "Projects"_ba});
        const QByteArrayList names = scene.selection->names();
        const QPoint from = IconScene::centerOf(scene.icon("Notes.txt"));
        QTest::mousePress(scene.window, Qt::LeftButton, {}, from);
        for (int step = 1; step <= 4; ++step) {
            scene.moveOnly(from + QPoint(10 * step, 0));
        }
        QCOMPARE(watch.count, 0);
        files.remove("b\xff");
        QTRY_COMPARE(watch.count, 1);
        scene.release(from + QPoint(40, 0));
        QCOMPARE(watch.names, names);
        QCOMPARE(watch.grabbed, "Notes.txt"_ba);
    }

    void theViewGoesBeforeTheStart()
    {
        IconFilesModel files(sampleFiles());
        auto scene = std::make_unique<DragScene>(files);
        DragWatch watch;
        const QPoint from = IconScene::centerOf(scene->icon("Notes.txt"));
        QTest::mousePress(scene->window, Qt::LeftButton, {}, from);
        QImage picture(32, 32, QImage::Format_ARGB32_Premultiplied);
        picture.fill(Qt::transparent);
        PhosphorShellDesktop::IconDrag::start({"Notes.txt"_ba}, {files.idOf("Notes.txt")}, {}, 0, picture, {32, 32});
        scene.reset();
        QTRY_COMPARE(watch.count, 1);
        // The next view takes a drag that began above the one that is gone.
        DragScene next(files);
        next.release(from);
        next.take({"Notes.txt"});
        QVERIFY(next.moveTo("Projects"));
        QCOMPARE(next.text(), u"Move Notes.txt to Projects"_s);
    }

    void theViewGoesDuringTheDrag()
    {
        IconFilesModel files(sampleFiles());
        auto scene = std::make_unique<DragScene>(files);
        scene->take({"Notes.txt"});
        QVERIFY(scene->moveTo("Projects"));
        const std::unique_ptr<QMimeData> data = std::move(scene->data);
        scene.reset();
        IconScene::settle();
        DragScene next(files);
        next.data = std::make_unique<IconDragData>(qobject_cast<const IconDragData*>(data.get())->icons(), 0);
        QVERIFY(next.moveTo("Projects"));
        QVERIFY(next.drop(IconScene::centerOf(next.icon("Projects"))));
        QCOMPARE(next.drops().size(), 1);
    }

    void whatStartsNoDrag()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        DragWatch watch;
        // The user marks icons with a frame.
        scene.drag(kFree, {300, 300});
        scene.release({300, 300});
        // The user marks the text of the open field.
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        QVERIFY(scene.field());
        const QPoint in = scene.field()->mapToScene(QPointF(10, 10)).toPoint();
        scene.drag(in, in + QPoint(40, 0));
        scene.release(in + QPoint(40, 0));
        scene.key(Qt::Key_Escape);
        // The user releases the button before the picture is there.
        const QPoint from = IconScene::centerOf(scene.icon("Notes.txt"));
        QTest::mousePress(scene.window, Qt::LeftButton, {}, from);
        for (int step = 1; step <= 4; ++step) {
            scene.moveOnly(from + QPoint(10 * step, 0));
        }
        QTest::mouseRelease(scene.window, Qt::LeftButton, {}, from + QPoint(40, 0));
        // Then the user holds another icon, and the late picture of the first one starts nothing.
        const QPoint held = IconScene::centerOf(scene.icon("Archive"));
        QTest::mousePress(scene.window, Qt::LeftButton, {}, held);
        QVERIFY(waitForPicture(scene));
        QTest::mouseRelease(scene.window, Qt::LeftButton, {}, held);
        IconScene::settle();
        // Nothing can take the icons then.
        scene.places->setLocked(true);
        scene.object->setProperty("acceptsFiles", false);
        scene.drag(from, from + QPoint(60, 0));
        QVERIFY(waitForPicture(scene));
        scene.release(from + QPoint(60, 0));
        scene.places->setLocked(false);
        scene.object->setProperty("acceptsFiles", true);
        // A finger drags no icon.
        QTest::touchEvent(scene.window, scene.finger.get()).press(0, from, scene.window);
        for (int step = 1; step <= 4; ++step) {
            QTest::touchEvent(scene.window, scene.finger.get()).move(0, from + QPoint(20 * step, 0), scene.window);
        }
        IconScene::settle();
        QTest::touchEvent(scene.window, scene.finger.get()).release(0, from + QPoint(80, 0), scene.window);
        IconScene::settle();
        // The next drag starts, and it is the only one. An earlier one would have come before it.
        const QPoint folder = IconScene::centerOf(scene.icon("Projects"));
        scene.drag(folder, folder + QPoint(40, 0));
        QTRY_VERIFY(watch.count > 0);
        scene.release(folder + QPoint(40, 0));
        QCOMPARE(watch.count, 1);
        QCOMPARE(watch.names, QByteArrayList{"Projects"});
        QCOMPARE(scene.warnings, QStringList());
    }
};

int main(int argc, char** argv)
{
    const TestHome home;
    QGuiApplication app(argc, argv);
    TestIconDrag test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_icondrag.moc"
