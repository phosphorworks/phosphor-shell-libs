// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Dragging the icons of the desktop. The offscreen platform starts no real drag, so the tests send its events.

#include "desktopdroparea.h"
#include "dragwatch.h"
#include "fakeshare.h"
#include "foreigndrag.h"
#include "icondrag.h"
#include "iconfiles.h"
#include "iconscene.h"
#include "testhome.h"

#include <PhosphorShell/PopupWindow.h>

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPointer>
#include <QQmlProperty>
#include <QQuickItemGrabResult>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSharedPointer>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>

#include <algorithm>
#include <expected>
#include <functional>
#include <memory>
#include <utility>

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

    /// Another program drags files, and this is its content.
    void takeForeign(std::unique_ptr<QMimeData> content = std::make_unique<ForeignData>())
    {
        data = std::move(content);
        isInside = false;
        for (QQuickItem* const view : {first, second}) {
            auto* const area = view->findChild<PhosphorShellDesktop::DesktopDropArea*>();
            auto source = std::make_unique<FakeLists>();
            (view == first ? lists : secondLists) = source.get();
            area->setListSource(std::move(source));
        }
    }

    /// The numbers of the lists that the app got.
    [[nodiscard]] QList<double> requests() const
    {
        QList<double> all;
        const QVariantList came = value(u"lists"_s).toList();
        for (const QVariant& one : came) {
            all.append(one.toList().value(0).toDouble());
        }
        return all;
    }
    [[nodiscard]] QByteArray lastList() const
    {
        return value(u"lists[lists.length - 1][1]"_s).toByteArray();
    }

    void give(const QByteArray& list) const
    {
        Q_EMIT lists->finished(lists->last, list);
        settle();
    }
    /// The answer of the app.
    void answerWith(double id, const QByteArrayList& paths, const QString& label = {},
                    const QByteArrayList& refused = {}) const
    {
        const bool called = QMetaObject::invokeMethod(
            first, "setDragList", Q_ARG(double, id), Q_ARG(QVariantList, QVariantList(paths.begin(), paths.end())),
            Q_ARG(QString, label), Q_ARG(QVariantList, QVariantList(refused.begin(), refused.end())));
        QVERIFY(called);
        settle();
    }
    void refuseWith(double id, const QString& reason) const
    {
        const bool called =
            QMetaObject::invokeMethod(first, "refuseDragList", Q_ARG(double, id), Q_ARG(QString, reason));
        QVERIFY(called);
        settle();
    }
    /// The drag is above the desktop, the app has its files, and the pointer has not moved since then.
    void bring(const QByteArrayList& paths, const QString& label = {}, const QByteArray& end = "\r\n",
               const QByteArrayList& refused = {})
    {
        takeForeign();
        QVERIFY(!moveTo(kHere));
        QByteArrayList lines;
        for (const QByteArray& path : paths) {
            lines.append("file://" + path);
        }
        give(lines.join("\r\n") + end);
        QCOMPARE(requests().size(), 1);
        answerWith(requests().last(), paths, label, refused);
    }

    /// True when the desktop takes the drag here.
    bool moveTo(QPoint at, Qt::KeyboardModifiers modifiers = {})
    {
        if (!isInside) {
            QDragEnterEvent enter(EventPoint(at), allowed, data.get(), Qt::LeftButton, modifiers);
            QCoreApplication::sendEvent(window, &enter);
            isInside = true;
        }
        QDragMoveEvent move(EventPoint(at), allowed, data.get(), Qt::LeftButton, modifiers);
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
        QDropEvent event(at, allowed, data.get(), Qt::LeftButton, modifiers);
        QCoreApplication::sendEvent(window, &event);
        isInside = false;
        settle();
        answer = event.isAccepted() ? event.dropAction() : Qt::IgnoreAction;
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

    /// A free place on the first monitor.
    static constexpr QPoint kHere{300, 200};

    IconFilesModel& files;
    std::unique_ptr<QMimeData> data;
    /// What the source allows.
    Qt::DropActions allowed = kActions;
    FakeLists* lists = nullptr;
    FakeLists* secondLists = nullptr;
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

    // The desktop refuses until the app has read the list. The text comes with the next move, and the drop does it.
    void filesFromAnotherProgram_data()
    {
        QTest::addColumn<QByteArrayList>("paths");
        QTest::addColumn<int>("modifiers");
        QTest::addColumn<int>("allowed");
        QTest::addColumn<QByteArray>("end");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("isMove");
        const QByteArrayList one{"/d/Notes.txt"};
        const QByteArrayList three{"/d/a", "/d/b\xff", "/e/c"};
        const int both = int(DragScene::kActions);
        const int copy = int(Qt::CopyAction);
        const int shift = int(Qt::ShiftModifier);
        const int ctrl = int(Qt::ControlModifier);
        const QByteArray end = "\r\n";
        const auto row = [](const char* name, const QByteArrayList& paths, int modifiers, int allowed,
                            const QByteArray& end, const char* text, bool isMove) {
            QTest::newRow(name) << paths << modifiers << allowed << end << QString::fromUtf8(text) << isMove;
        };
        row("one", one, 0, both, end, "Copy Notes.txt to the desktop", false);
        row("three", three, 0, both, end, "Copy 3 items to the desktop", false);
        row("Shift with one", one, shift, both, end, "Move Notes.txt to the desktop", true);
        row("Shift with three", three, shift, both, end, "Move 3 items to the desktop", true);
        row("Ctrl", three, ctrl, both, end, "Copy 3 items to the desktop", false);
        row("Ctrl and Shift", three, ctrl | shift, both, end, "Copy 3 items to the desktop", false);
        row("no move is allowed", three, shift, copy, end, "Copy 3 items to the desktop", false);
        // The list can be cut in the middle of a path.
        row("no line end", three, 0, both, {}, "Copy 3 items to the desktop", false);
        row("no line end with Shift", three, shift, both, {}, "Copy 3 items to the desktop", false);
    }
    void filesFromAnotherProgram()
    {
        QFETCH(const QByteArrayList, paths);
        QFETCH(const int, modifiers);
        QFETCH(const int, allowed);
        QFETCH(const QByteArray, end);
        QFETCH(const QString, text);
        QFETCH(const bool, isMove);
        const Qt::KeyboardModifiers keys = Qt::KeyboardModifiers::fromInt(modifiers);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.allowed = Qt::DropActions::fromInt(allowed);
        scene.bring(paths, paths.size() == 1 ? u"Notes.txt"_s : QString(), end);
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.lastList().startsWith("file:///d/"));
        QCOMPARE(scene.text(), QString());
        QVERIFY(scene.moveTo(QPoint(300, 200), keys));
        QCOMPARE(scene.text(), text);
        QCOMPARE(scene.framed(), QByteArrayList());
        // A source can delete its files after another answer than "copy".
        QCOMPARE(scene.answer, Qt::CopyAction);
        QVERIFY(scene.drop({300, 200}, keys));
        QCOMPARE(scene.answer, Qt::CopyAction);
        QCOMPARE(scene.text(), QString());
        const QVariantList asked = scene.drops().value(0).toList();
        QCOMPARE(scene.drops().size(), 1);
        QCOMPARE(asked.size(), 5);
        QCOMPARE(asked.value(0).toString(), u"files"_s);
        QCOMPARE(asked.value(1).toList(), asList(paths));
        QCOMPARE(asked.value(2).toBool(), isMove);
        QCOMPARE(qRound(asked.value(3).toDouble()), 2);
        QCOMPARE(qRound(asked.value(4).toDouble()), 1);
        QCOMPARE(scene.lists->reads, 1);
        QCOMPARE(scene.warnings, QStringList());
    }

    // Each enter and each move that the desktop accepts tells the compositor one time that only a copy is possible.
    void theCompositorHearsOnlyCopy_data()
    {
        QTest::addColumn<int>("modifiers");
        QTest::addColumn<QByteArray>("target");
        QTest::newRow("no key") << 0 << QByteArray();
        QTest::newRow("Shift") << int(Qt::ShiftModifier) << QByteArray();
        QTest::newRow("Ctrl") << int(Qt::ControlModifier) << QByteArray();
        QTest::newRow("Shift onto a folder") << int(Qt::ShiftModifier) << "Projects"_ba;
    }
    void theCompositorHearsOnlyCopy()
    {
        QFETCH(const int, modifiers);
        QFETCH(const QByteArray, target);
        const Qt::KeyboardModifiers keys = Qt::KeyboardModifiers::fromInt(modifiers);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.takeForeign();
        // The enter is accepted, and the move after it is not.
        QVERIFY(!scene.moveTo(DragScene::kHere, keys));
        QCOMPARE(scene.lists->onlyCopies, 1);
        scene.give("file:///d/a\r\n");
        QVERIFY(!scene.moveTo(DragScene::kHere, keys));
        QCOMPARE(scene.lists->onlyCopies, 1);
        scene.answerWith(scene.requests().last(), {"/d/a"}, u"a"_s);
        QCOMPARE(scene.lists->onlyCopies, 1);
        const QPoint at = target.isEmpty() ? DragScene::kHere : IconScene::centerOf(scene.icon(target));
        QVERIFY(scene.moveTo(at, keys));
        QCOMPARE(scene.lists->onlyCopies, 2);
        // The pointer rests, and Qt sends its own answer again.
        QVERIFY(scene.moveTo(at, keys));
        QCOMPARE(scene.lists->onlyCopies, 3);
        QVERIFY(!scene.moveTo("Trash", keys));
        QCOMPARE(scene.lists->onlyCopies, 3);
        QVERIFY(scene.moveTo(at, keys));
        QCOMPARE(scene.lists->onlyCopies, 4);
        QVERIFY(scene.drop(at, keys));
        QCOMPARE(scene.lists->onlyCopies, 4);
        QCOMPARE(scene.warnings, QStringList());
    }

    // The icons of the desktop can move. A new drag that came with no enter has no read.
    void onlyTheDragOfTheReadIsACopy()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.takeForeign();
        scene.take({"Notes.txt"});
        QVERIFY(scene.moveTo(QPoint(300, 300)));
        QVERIFY(scene.moveTo("Projects", Qt::ShiftModifier));
        QCOMPARE(scene.answer, Qt::MoveAction);
        scene.leave();
        QCOMPARE(scene.lists->onlyCopies, 0);

        scene.bring({"/d/a"}, u"a"_s);
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.moveTo(DragScene::kHere));
        QCOMPARE(scene.lists->onlyCopies, 2);
        const std::unique_ptr<QMimeData> old = std::exchange(scene.data, std::make_unique<ForeignData>());
        QVERIFY(!scene.moveTo(DragScene::kHere, Qt::ShiftModifier));
        QCOMPARE(scene.lists->onlyCopies, 2);
    }

    // The keys change while the drag is there. Each new motion has a new text.
    void theTextFollowsShift()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.bring({"/d/a", "/d/b"});
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.moveTo(DragScene::kHere));
        QCOMPARE(scene.text(), u"Copy 2 items to the desktop"_s);
        QVERIFY(scene.moveTo(DragScene::kHere, Qt::ShiftModifier));
        QCOMPARE(scene.text(), u"Move 2 items to the desktop"_s);
        QVERIFY(scene.moveTo(DragScene::kHere));
        QCOMPARE(scene.text(), u"Copy 2 items to the desktop"_s);
        // Shift comes with the drop itself. The last text said "copy".
        QVERIFY(scene.drop(DragScene::kHere, Qt::ShiftModifier));
        QCOMPARE(scene.answer, Qt::CopyAction);
        QCOMPARE(scene.drops().value(0).toList().value(2), QVariant(false));
    }

    // Refused from the first moment: no text, no frame, no work for the app, and the source hears no "move".
    void whatIsRefusedFromOthers_data()
    {
        QTest::addColumn<QByteArray>("target");
        QTest::addColumn<QString>("fault");
        QTest::newRow("the trash") << "Trash"_ba << QString();
        QTest::newRow("a folder of the list") << "Projects"_ba << u"itself"_s;
        QTest::newRow("only a move") << QByteArray() << u"move only"_s;
        QTest::newRow("only a move onto a folder") << "Projects"_ba << u"move only"_s;
        QTest::newRow("no answer yet onto a folder") << "Projects"_ba << u"slow app"_s;
        QTest::newRow("no list yet") << QByteArray() << u"slow program"_s;
        QTest::newRow("no answer yet") << QByteArray() << u"slow app"_s;
        QTest::newRow("no reader") << QByteArray() << u"unsupported"_s;
        QTest::newRow("a read that failed") << QByteArray() << u"failed read"_s;
        QTest::newRow("a file on another computer") << QByteArray() << u"refused"_s;
        QTest::newRow("a relative path") << QByteArray() << u"relative"_s;
        QTest::newRow("an empty list") << QByteArray() << u"empty"_s;
        QTest::newRow("one file with no name") << QByteArray() << u"no name"_s;
        QTest::newRow("a folder as a path") << "Projects"_ba << u"path"_s;
        QTest::newRow("a folder with no name") << "Projects"_ba << u"empty name"_s;
    }
    void whatIsRefusedFromOthers()
    {
        QFETCH(const QByteArray, target);
        QFETCH(const QString, fault);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.takeForeign();
        const DropLog log;
        int lines = 0;
        const auto expectLog = [&lines](const char* reason) {
            ++lines;
            QTest::ignoreMessage(
                QtInfoMsg, qPrintable(u"The desktop refuses the files of another program: "_s + QLatin1String(reason)));
        };
        if (fault == u"unsupported"_s) {
            scene.lists->refusal = u"A drag from another program cannot be read here."_s;
            expectLog("A drag from another program cannot be read here.");
        }
        if (fault == u"move only"_s) {
            scene.allowed = Qt::MoveAction;
            expectLog("The other program does not allow a copy.");
        }
        QVERIFY(!scene.moveTo(DragScene::kHere));
        if (fault == u"failed read"_s) {
            expectLog("The system could not read the list.");
            Q_EMIT scene.lists->finished(scene.lists->last, std::unexpected(u"The system could not read the list."_s));
        } else if (fault != u"slow program"_s && fault != u"unsupported"_s && fault != u"move only"_s) {
            scene.give("file://other/d/a\r\n");
            const double id = scene.requests().value(0);
            if (fault == u"refused"_s) {
                expectLog("The list has a file that is not on this computer.");
                scene.refuseWith(id, u"The list has a file that is not on this computer."_s);
                // Too late: the first answer counts.
                scene.answerWith(id, {"/d/a"}, u"a"_s);
            } else if (fault == u"relative"_s || fault == u"empty"_s) {
                expectLog("The app gave no list of absolute paths.");
                scene.answerWith(id, fault == u"empty"_s ? QByteArrayList() : QByteArrayList{"/d/a", "b"});
            } else if (fault == u"no name"_s) {
                expectLog("The app gave no name for the only file.");
                scene.answerWith(id, {"/d/a"});
            } else if (fault == u"path"_s || fault == u"empty name"_s) {
                expectLog("A refused folder is not the name of an icon.");
                scene.answerWith(id, {"/d/Projects"}, u"Projects"_s, {fault == u"path"_s ? "/d/Projects" : ""});
            } else if (fault == u"itself"_s) {
                scene.answerWith(id, {"/d/a", "/d/Projects"}, {}, {"Projects"});
            } else if (fault != u"slow app"_s) {
                scene.answerWith(id, {"/d/a"}, u"a"_s);
            }
        }
        const QPoint at = target.isEmpty() ? DragScene::kHere : IconScene::centerOf(scene.icon(target));
        for (const Qt::KeyboardModifiers keys : {Qt::KeyboardModifiers{}, Qt::KeyboardModifiers{Qt::ShiftModifier},
                                                 Qt::KeyboardModifiers{Qt::ControlModifier}}) {
            QVERIFY(!scene.moveTo(at, keys));
            QCOMPARE(scene.text(), QString());
            QCOMPARE(scene.framed(), QByteArrayList());
        }
        QVERIFY(!scene.drop(at, Qt::ShiftModifier));
        QCOMPARE(scene.drops(), QVariantList());
        // One read and one line in the log for one drag.
        QCOMPARE(scene.lists->reads, fault == u"move only"_s ? 0 : 1);
        // Only the enter of a drag that can be read is accepted.
        QCOMPARE(scene.lists->onlyCopies, fault == u"move only"_s || fault == u"unsupported"_s ? 0 : 1);
        QCOMPARE(log.count(), lines);
        QCOMPARE(scene.warnings, QStringList());
    }

    // The pointer goes over the trash and back. An icon that takes nothing is as the free desktop.
    void overTheIcons()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.places->setLocked(true);
        scene.bring({"/d/a", "/d/b"});
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.moveTo(DragScene::kHere));
        QVERIFY(!scene.moveTo("Trash"));
        QCOMPARE(scene.text(), QString());
        QVERIFY(scene.moveTo("Notes.txt"));
        QCOMPARE(scene.text(), u"Copy 2 items to the desktop"_s);
        QCOMPARE(scene.framed(), QByteArrayList());
        QVERIFY(scene.moveTo("browser.desktop"));
        QVERIFY(scene.drop(IconScene::centerOf(scene.icon("browser.desktop"))));
        QCOMPARE(scene.drops().size(), 1);
    }

    // Files of another program are copied into a folder, also on the same disk. Only Shift moves them.
    void filesOntoAFolder_data()
    {
        QTest::addColumn<QByteArray>("folder");
        QTest::addColumn<QByteArrayList>("paths");
        QTest::addColumn<int>("modifiers");
        QTest::addColumn<int>("allowed");
        QTest::addColumn<QByteArray>("end");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("isMove");
        const QByteArrayList one{"/d/Notes.txt"};
        const QByteArrayList three{"/d/a", "/d/b\xff", "/e/c"};
        const int both = int(DragScene::kActions);
        const int copy = int(Qt::CopyAction);
        const int shift = int(Qt::ShiftModifier);
        const int ctrl = int(Qt::ControlModifier);
        const QByteArray end = "\r\n";
        const auto row = [](const char* name, const QByteArray& folder, const QByteArrayList& paths, int modifiers,
                            int allowed, const QByteArray& end, const char* text, bool isMove) {
            QTest::newRow(name) << folder << paths << modifiers << allowed << end << QString::fromUtf8(text) << isMove;
        };
        row("one", "Projects", one, 0, both, end, "Copy Notes.txt to Projects", false);
        row("three", "Projects", three, 0, both, end, "Copy 3 items to Projects", false);
        row("Shift with one", "Projects", one, shift, both, end, "Move Notes.txt to Projects", true);
        row("Shift with three", "Projects", three, shift, both, end, "Move 3 items to Projects", true);
        row("Ctrl", "Projects", three, ctrl, both, end, "Copy 3 items to Projects", false);
        row("Ctrl and Shift", "Projects", three, ctrl | shift, both, end, "Copy 3 items to Projects", false);
        row("no move is allowed", "Projects", three, shift, copy, end, "Copy 3 items to Projects", false);
        row("no line end with Shift", "Projects", three, shift, both, {}, "Copy 3 items to Projects", false);
        row("another disk", "Archive", three, 0, both, end, "Copy 3 items to Archive", false);
        row("another disk with Shift", "Archive", three, shift, both, end, "Move 3 items to Archive", true);
        row("a link to a folder", "Link", three, 0, both, end, "Copy 3 items to Work", false);
        row("a link to a folder with Shift", "Link", three, shift, both, end, "Move 3 items to Work", true);
        row("a name that is not UTF-8", "f\xff", three, 0, both, end, "Copy 3 items to f?", false);
    }
    void filesOntoAFolder()
    {
        QFETCH(const QByteArray, folder);
        QFETCH(const QByteArrayList, paths);
        QFETCH(const int, modifiers);
        QFETCH(const int, allowed);
        QFETCH(const QByteArray, end);
        QFETCH(const QString, text);
        QFETCH(const bool, isMove);
        const Qt::KeyboardModifiers keys = Qt::KeyboardModifiers::fromInt(modifiers);
        IconFilesModel files(sampleFiles());
        files.add({.fileName = "Link", .kind = IconKind::Folder, .isSymlink = true, .label = u"Work"_s});
        files.add({.fileName = "f\xff", .kind = IconKind::Folder, .label = u"f?"_s});
        DragScene scene(files);
        scene.allowed = Qt::DropActions::fromInt(allowed);
        // Another folder is one of the files.
        scene.bring(paths, paths.size() == 1 ? u"Notes.txt"_s : QString(), end, {"Pictures", "f"});
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.moveTo(folder, keys));
        QCOMPARE(scene.text(), text);
        QCOMPARE(scene.framed(), QByteArrayList{folder});
        // A source can delete its files after another answer than "copy".
        QCOMPARE(scene.answer, Qt::CopyAction);
        QVERIFY(scene.drop(IconScene::centerOf(scene.icon(folder)), keys));
        QCOMPARE(scene.answer, Qt::CopyAction);
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.framed(), QByteArrayList());
        QCOMPARE(scene.drops().size(), 1);
        const QVariantList asked = scene.drops().value(0).toList();
        QCOMPARE(asked.size(), 5);
        QCOMPARE(asked.value(0).toString(), u"filesInto"_s);
        QCOMPARE(asked.value(1).toList(), asList(paths));
        QCOMPARE(asked.value(2).toBool(), isMove);
        QCOMPARE(asked.value(3).toByteArray(), folder);
        QCOMPARE(asked.value(4).toString(), files.idOf(folder));
        QCOMPARE(scene.warnings, QStringList());
    }

    // The app names the folders that are among the files or in one of them. The others still take the files.
    void aFolderOfTheListTakesNothing()
    {
        IconFilesModel files(sampleFiles());
        files.add({.fileName = "f\xff", .kind = IconKind::Folder, .label = u"f?"_s});
        DragScene scene(files);
        scene.bring({"/d/Projects", "/d/f\xff"}, {}, "\r\n", {"Projects", "f\xff"});
        QVERIFY(!QTest::currentTestFailed());
        for (const QByteArray& folder : {"Projects"_ba, "f\xff"_ba}) {
            for (const Qt::KeyboardModifiers keys : {Qt::KeyboardModifiers{}, Qt::KeyboardModifiers{Qt::ShiftModifier},
                                                     Qt::KeyboardModifiers{Qt::ControlModifier}}) {
                QVERIFY(!scene.moveTo(folder, keys));
                QCOMPARE(scene.text(), QString());
                QCOMPARE(scene.framed(), QByteArrayList());
            }
        }
        QVERIFY(scene.moveTo("Archive"));
        QCOMPARE(scene.framed(), QByteArrayList{"Archive"});
        QVERIFY(scene.moveTo(DragScene::kHere));
        QCOMPARE(scene.text(), u"Copy 2 items to the desktop"_s);
        QCOMPARE(scene.framed(), QByteArrayList());
        QVERIFY(!scene.moveTo("Projects"));
        QVERIFY(!scene.drop(IconScene::centerOf(scene.icon("Projects"))));
        QCOMPARE(scene.drops(), QVariantList());

        // The names count only for their own drag.
        scene.data = std::make_unique<ForeignData>();
        QVERIFY(!scene.moveTo(DragScene::kHere));
        scene.give("file:///d/a\r\n");
        scene.answerWith(scene.requests().last(), {"/d/a"}, u"a"_s);
        QVERIFY(scene.moveTo("Projects"));
        QCOMPARE(scene.text(), u"Copy a to Projects"_s);
    }

    // The target is not the one of the text any more. The drop does nothing, and the source still gets its answer.
    void theFolderChangesBeforeTheDrop_data()
    {
        QTest::addColumn<QString>("change");
        QTest::addColumn<bool>("isLate");
        for (const bool isLate : {false, true}) {
            const auto row = [isLate](const char* name) -> QTestData& {
                return QTest::addRow("%s%s", name, isLate ? " in the moment of the drop" : "");
            };
            row("it goes away") << u"gone"_s << isLate;
            row("it gets another name") << u"renamed"_s << isLate;
            row("another folder has its name") << u"replaced"_s << isLate;
            row("a file has its name") << u"a file"_s << isLate;
        }
    }
    void theFolderChangesBeforeTheDrop()
    {
        QFETCH(const QString, change);
        QFETCH(const bool, isLate);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.bring({"/d/a", "/d/b"});
        QVERIFY(!QTest::currentTestFailed());
        const QPoint at = IconScene::centerOf(scene.icon("Projects"));
        QVERIFY(scene.moveTo(at, Qt::ShiftModifier));
        QCOMPARE(scene.framed(), QByteArrayList{"Projects"});
        if (change == u"gone"_s) {
            files.remove("Projects");
        } else if (change == u"renamed"_s) {
            files.rename("Projects", "Plans");
        } else if (change == u"replaced"_s) {
            files.replace("Projects");
        } else {
            files.change("Projects", {.fileName = "Projects"});
        }
        if (!isLate) {
            IconScene::settle();
            QCOMPARE(scene.text(), QString());
            QCOMPARE(scene.framed(), QByteArrayList());
        }
        QVERIFY(scene.drop(at, Qt::ShiftModifier));
        QCOMPARE(scene.answer, Qt::CopyAction);
        QCOMPARE(scene.drops(), QVariantList());
        QCOMPARE(scene.warnings, QStringList());
    }

    // The app gives such a link the kind of a file.
    void aLinkToNothingIsAsTheFreeDesktop()
    {
        IconFilesModel files(sampleFiles());
        files.add({.fileName = "Link", .isSymlink = true});
        DragScene scene(files);
        scene.bring({"/d/a", "/d/b"});
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.moveTo("Link"));
        QCOMPARE(scene.text(), u"Copy 2 items to the desktop"_s);
        QCOMPARE(scene.framed(), QByteArrayList());
        QVERIFY(scene.drop(IconScene::centerOf(scene.icon("Link"))));
        QCOMPARE(scene.drops().value(0).toList().value(0).toString(), u"files"_s);
    }

    // What the app or another program says too late, or for another drag.
    void lateAnswers()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.takeForeign();
        QVERIFY(!scene.moveTo(DragScene::kHere));
        const quint64 firstRead = scene.lists->last;
        scene.give("file:///d/a\r\n");
        const double firstId = scene.requests().value(0);
        scene.leave();
        QCOMPARE(scene.lists->cancels, 1);
        // The next drag has not given its list yet.
        const std::unique_ptr<QMimeData> before = std::exchange(scene.data, std::make_unique<ForeignData>());
        QVERIFY(!scene.moveTo(DragScene::kHere));
        scene.answerWith(firstId, {"/d/a"}, u"a"_s);
        Q_EMIT scene.lists->finished(firstRead, "file:///d/a\r\n"_ba);
        QVERIFY(!scene.moveTo(DragScene::kHere));
        QCOMPARE(scene.requests().size(), 1);
        scene.give("file:///d/b\r\n");
        QCOMPARE(scene.requests().size(), 2);
        QVERIFY(scene.requests().value(1) != firstId);
        scene.answerWith(firstId, {"/d/a"}, u"a"_s);
        QVERIFY(!scene.moveTo(DragScene::kHere));
        scene.answerWith(scene.requests().value(1), {"/d/b"}, u"b"_s);
        // Only one answer counts.
        scene.answerWith(scene.requests().value(1), {"/d/c"}, u"c"_s);
        QVERIFY(scene.moveTo(DragScene::kHere));
        QCOMPARE(scene.text(), u"Copy b to the desktop"_s);
        QVERIFY(scene.drop(DragScene::kHere));
        QCOMPARE(scene.drops().value(0).toList().value(1).toList(), asList({"/d/b"}));
        // The answer after the drop.
        scene.answerWith(scene.requests().value(1), {"/d/b"}, u"b"_s);
        QCOMPARE(scene.drops().size(), 1);
        QCOMPARE(scene.text(), QString());
    }

    // After a modal window, Qt can give the moves and the drop of a new drag without an enter.
    void anotherDragWithNoEnter()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.bring({"/d/a"}, u"a"_s);
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.moveTo(DragScene::kHere));
        std::unique_ptr<QMimeData> old = std::exchange(scene.data, std::make_unique<ForeignData>());
        QVERIFY(!scene.moveTo(DragScene::kHere));
        QCOMPARE(scene.text(), QString());
        QVERIFY(!scene.drop(DragScene::kHere));
        QCOMPARE(scene.drops(), QVariantList());

        // The drop is the first event of the new drag.
        scene.data = std::move(old);
        QVERIFY(!scene.moveTo(DragScene::kHere));
        scene.give("file:///d/a\r\n");
        scene.answerWith(scene.requests().last(), {"/d/a"}, u"a"_s);
        QVERIFY(scene.moveTo(DragScene::kHere));
        old = std::exchange(scene.data, std::make_unique<ForeignData>());
        QVERIFY(!scene.drop(DragScene::kHere));
        QCOMPARE(scene.drops(), QVariantList());

        // First the icons of the desktop, and then files. The icons stay.
        scene.take({"Notes.txt"});
        const QPointF place = scene.cell("Notes.txt");
        QVERIFY(scene.moveTo(QPoint(300, 300)));
        old = std::exchange(scene.data, std::make_unique<ForeignData>());
        QVERIFY(!scene.moveTo(QPoint(300, 300)));
        QVERIFY(!scene.drop({300, 300}));
        QCOMPARE(scene.cell("Notes.txt"), place);
        QCOMPARE(scene.drops(), QVariantList());
    }

    // Qt would tell a source that allows only a move "move" for each answer.
    void theSourceAllowsNoCopyAnyMore()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.bring({"/d/a"}, u"a"_s);
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.moveTo(DragScene::kHere, Qt::ShiftModifier));
        scene.allowed = Qt::MoveAction;
        QVERIFY(!scene.drop(DragScene::kHere, Qt::ShiftModifier));
        QCOMPARE(scene.drops(), QVariantList());
    }

    // The app takes no files, or the folder does not show: no read, also no log.
    void nothingToRead_data()
    {
        QTest::addColumn<QByteArray>("property");
        QTest::addColumn<QVariant>("value");
        QTest::addColumn<QStringList>("formats");
        const QStringList list{u"text/uri-list"_s};
        QTest::newRow("no files for the app") << "acceptsFiles"_ba << QVariant(false) << list;
        QTest::newRow("hidden icons") << "shown"_ba << QVariant(false) << list;
        QTest::newRow("a text") << "shown"_ba << QVariant(true) << QStringList{u"text/plain"_s};
    }
    void nothingToRead()
    {
        QFETCH(const QByteArray, property);
        QFETCH(const QVariant, value);
        QFETCH(const QStringList, formats);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.object->setProperty(property.constData(), value);
        IconScene::settle();
        scene.takeForeign(std::make_unique<ForeignData>(formats));
        const DropLog log;
        QVERIFY(!scene.moveTo(DragScene::kHere));
        QVERIFY(!scene.moveTo(DragScene::kHere + QPoint(5, 0)));
        QCOMPARE(scene.text(), QString());
        QVERIFY(!scene.drop(DragScene::kHere));
        QCOMPARE(scene.lists->reads, 0);
        QCOMPARE(log.count(), 0);
        QCOMPARE(scene.drops(), QVariantList());
    }

    // The desktop changes after its last yes. Nothing happens, and the source still gets its answer "copy": without one
    // it can wait until the next drag.
    void theAppChangesBeforeTheDrop()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.bring({"/d/a"}, u"a"_s);
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.moveTo(DragScene::kHere, Qt::ShiftModifier));
        scene.object->setProperty("acceptsFiles", false);
        QCOMPARE(scene.text(), QString());
        QVERIFY(scene.drop(DragScene::kHere, Qt::ShiftModifier));
        QCOMPARE(scene.answer, Qt::CopyAction);
        QCOMPARE(scene.drops(), QVariantList());
    }

    // The app answers in the signal itself, with an array of JavaScript.
    void theAnswerInTheSignal()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.object->setProperty("answerAtOnce", QStringList{u"/d/b\u00ff"_s});
        scene.object->setProperty("refusedAtOnce", QStringList{u"Projects"_s});
        scene.takeForeign();
        QVERIFY(!scene.moveTo(DragScene::kHere));
        scene.give("file:///d/b%FF\r\n");
        QCOMPARE(scene.text(), QString());
        QVERIFY(scene.moveTo(DragScene::kHere));
        QCOMPARE(scene.text(), u"Copy a to the desktop"_s);
        QVERIFY(!scene.moveTo("Projects"));
        QVERIFY(scene.moveTo("Archive"));
        QVERIFY(scene.moveTo(DragScene::kHere));
        QVERIFY(scene.drop(DragScene::kHere));
        QCOMPARE(scene.drops().value(0).toList().value(1).toList(), asList({"/d/b\xff"}));
        QCOMPARE(scene.warnings, QStringList());
    }

    void theEndOfARead()
    {
        using PhosphorShellDesktop::dragListFrom;
        using enum PhosphorWayland::DragOfferReader::End;
        QCOMPARE(dragListFrom(Complete, "list").value_or(QByteArray()), "list"_ba);
        QCOMPARE(dragListFrom(TooLarge, {}).error(), u"The list of the files is too large."_s);
        QCOMPARE(dragListFrom(Failed, {}).error(), u"The system could not read the list."_s);
        // The drag ended, so there is nothing to log.
        QCOMPARE(dragListFrom(Canceled, {}).error(), QString());
    }

    // Qt gives a motion to the view as an enter when the pointer comes from another item of the window, and then it
    // answers with an action of its own. That is "move" with Shift, and for a source that allows only a move.
    void aMotionThatEntersTheView_data()
    {
        QTest::addColumn<int>("allowed");
        QTest::addColumn<bool>("isTaken");
        QTest::newRow("Shift") << int(DragScene::kActions) << true;
        QTest::newRow("only a move") << int(Qt::MoveAction) << false;
        QTest::newRow("no reader") << int(DragScene::kActions) << false;
    }
    void aMotionThatEntersTheView()
    {
        QFETCH(const int, allowed);
        QFETCH(const bool, isTaken);
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.object->setProperty("secondWidth", 500);
        IconScene::settle();
        scene.allowed = Qt::DropActions::fromInt(allowed);
        scene.takeForeign();
        QVERIFY(!scene.moveTo(DragScene::kHere, Qt::ShiftModifier));
        if (QTest::currentDataTag() == "no reader"_ba) {
            scene.secondLists->refusal = u"no reader"_s;
        }
        const int firstCopies = scene.lists->onlyCopies;
        QCOMPARE(scene.moveTo(QPoint(800, 200), Qt::ShiftModifier), isTaken);
        // No move follows such an enter, so this is the only answer.
        QCOMPARE(scene.secondLists->onlyCopies, isTaken ? 1 : 0);
        QCOMPARE(scene.lists->onlyCopies, firstCopies);
        QCOMPARE(scene.answer, isTaken ? Qt::CopyAction : Qt::IgnoreAction);
        QCOMPARE(scene.text(), QString());
        // The source heard "copy", so it gets the same answer for the drop. Nothing happens.
        QCOMPARE(scene.drop({800, 200}, Qt::ShiftModifier), isTaken);
        QCOMPARE(scene.answer, isTaken ? Qt::CopyAction : Qt::IgnoreAction);
        QCOMPARE(scene.drops(), QVariantList());
    }

    // The app takes the view out of the window when it gets the list. This ends the source in its own signal.
    void theViewGoesWithTheList()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.takeForeign();
        QVERIFY(!scene.moveTo(DragScene::kHere));
        const QPointer<FakeLists> source = scene.lists;
        auto* const area = scene.first->findChild<PhosphorShellDesktop::DesktopDropArea*>();
        connect(area, &PhosphorShellDesktop::DesktopDropArea::dragListRead, area, [view = scene.first] {
            view->setParentItem(nullptr);
        });
        Q_EMIT scene.lists->finished(scene.lists->last, "file:///d/a\r\n"_ba);
        QVERIFY(!source);
        QCOMPARE(scene.requests().size(), 1);
        scene.answerWith(scene.requests().last(), {"/d/a"}, u"a"_s);
        QVERIFY(!scene.moveTo(DragScene::kHere));
        QCOMPARE(scene.text(), QString());
    }

    // Each monitor reads for itself, and the text is only on the one with the pointer.
    void filesOverTwoMonitors()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.object->setProperty("secondWidth", 500);
        IconScene::settle();
        scene.bring({"/d/a", "/d/b"});
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(scene.moveTo(DragScene::kHere));
        // Both views are in one window here, so Qt gives the first motion as an enter.
        scene.moveTo(QPoint(800, 200));
        QCOMPARE(scene.answer, Qt::CopyAction);
        QCOMPARE(scene.text(), QString());
        QVERIFY(!scene.moveTo(QPoint(800, 200)));
        QCOMPARE(scene.text(), QString());
        QCOMPARE(scene.secondLists->reads, 1);
        Q_EMIT scene.secondLists->finished(scene.secondLists->last, "file:///d/a\r\n"_ba);
        IconScene::settle();
        QCOMPARE(scene.requests().size(), 2);
        QVERIFY(scene.requests().value(0) != scene.requests().value(1));
        QVERIFY(QMetaObject::invokeMethod(scene.second, "setDragList", Q_ARG(double, scene.requests().value(1)),
                                          Q_ARG(QVariantList, QVariantList{"/d/a"_ba}), Q_ARG(QString, u"a"_s),
                                          Q_ARG(QVariantList, QVariantList())));
        QVERIFY(scene.moveTo(QPoint(800, 200)));
        QCOMPARE(scene.text(), u"Copy a to the desktop"_s);
        QVERIFY(scene.drop({800, 200}));
        QCOMPARE(scene.drops().size(), 1);
    }

    // The offscreen platform has no reader. The real source then refuses each drag, and says why one time.
    void theRealSourceWithNoReader()
    {
        IconFilesModel files(sampleFiles());
        DragScene scene(files);
        scene.data = std::make_unique<ForeignData>();
        const DropLog log;
        QTest::ignoreMessage(QtInfoMsg,
                             "The desktop refuses the files of another program: "
                             "A drag from another program cannot be read here.");
        QVERIFY(!scene.moveTo(DragScene::kHere));
        QVERIFY(!scene.moveTo(DragScene::kHere + QPoint(5, 0)));
        QCOMPARE(scene.text(), QString());
        QVERIFY(!scene.drop(DragScene::kHere));
        QCOMPARE(log.count(), 1);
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
        QCOMPARE(watch.portalAnswer, "none"_ba);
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

    // Browsers in a sandbox get all files of the drag or none.
    void theFilesForASandbox_data()
    {
        QTest::addColumn<QByteArrayList>("names");
        QTest::addColumn<bool>("isShared");
        QTest::newRow("files") << QByteArrayList{"Notes.txt", "coast.png"} << true;
        QTest::newRow("a folder") << QByteArrayList{"Projects"} << false;
        QTest::newRow("a file and a folder") << QByteArrayList{"Notes.txt", "Projects"} << false;
        QTest::newRow("a file and a location") << QByteArrayList{"Notes.txt", "server.desktop"} << false;
        QTest::newRow("a file and a link") << QByteArrayList{"Notes.txt", "link.txt"} << false;
        QTest::newRow("a file and an app") << QByteArrayList{"Notes.txt", "mail.desktop"} << false;
    }
    void theFilesForASandbox()
    {
        QFETCH(const QByteArrayList, names);
        QFETCH(const bool, isShared);
        std::vector<IconFile> all = sampleFiles();
        all.push_back({.fileName = "coast.png", .kind = IconKind::Picture});
        all.push_back({.fileName = "link.txt", .isSymlink = true});
        IconFilesModel files(all);
        DragScene scene(files);
        DragWatch watch;
        FakeShare share;
        scene.object->setProperty("givesLists", true);
        scene.object->setProperty("list", "file:///d/a\r\n"_ba);
        scene.object->setProperty("fileShare", QVariant::fromValue<QObject*>(&share));
        scene.selection->select(asList(names));
        scene.drag(IconScene::centerOf(scene.icon(names.first())), kFree);
        QTRY_COMPARE(watch.count, 1);
        scene.release(kFree);
        QCOMPARE(watch.formats.contains(u"application/vnd.portal.files"_s), isShared);
        // The drag ended at once, and it did not leave.
        QCOMPARE(share.calls, isShared ? (QStringList{u"prepare"_s, u"end %1"_s.arg(share.last)}) : QStringList());
        QVERIFY(!watch.offersPortal);
        if (isShared) {
            QCOMPARE(share.names, watch.names);
            QCOMPARE(share.ids, watch.ids);
            QCOMPARE(watch.list, "file:///d/a\r\n"_ba);
        }
        // With no list, there is no offer for a sandbox either.
        share.calls.clear();
        scene.object->setProperty("list", QByteArray());
        scene.drag(IconScene::centerOf(scene.icon(names.first())), kFree);
        QTRY_COMPARE(watch.count, 2);
        scene.release(kFree);
        QCOMPARE(share.calls, QStringList());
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
        FakeShare share;
        PhosphorShellDesktop::IconDrag::start({"Notes.txt"_ba}, {files.idOf("Notes.txt")}, "file:///d/a\r\n", 0,
                                              picture, {32, 32}, &share);
        scene.reset();
        QTRY_COMPARE(watch.count, 1);
        QCOMPARE(share.calls, (QStringList{u"prepare"_s, u"end %1"_s.arg(share.last)}));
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
