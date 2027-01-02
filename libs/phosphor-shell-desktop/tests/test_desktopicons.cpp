// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "iconfiles.h"
#include "iconscene.h"
#include "testhome.h"

#include <QAccessible>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <cstdio>
#include <map>

using namespace PhosphorShellDesktop;
using namespace Qt::StringLiterals;

namespace {

constexpr QPoint kEmpty{450, 470};

/// The files of the story. In a view with four rows, the first column has the
/// first four.
std::vector<IconFile> sampleFiles()
{
    return {
        {.fileName = "Projects", .kind = IconKind::Folder},
        {.fileName = "Notes.txt"},
        {.fileName = "North coast.png", .kind = IconKind::Picture},
        {.fileName = "browser.desktop", .kind = IconKind::AppLink, .mayLaunch = true, .label = u"Browser"_s},
        {.fileName = "server.desktop", .kind = IconKind::LocationLink, .label = u"Studio server"_s},
        {.fileName = "Trash", .kind = IconKind::Trash},
    };
}

QPointF cellOf(const QQuickItem* icon)
{
    return {icon->property("column").toDouble(), icon->property("row").toDouble()};
}

} // namespace

/// The view, with a pointer and with keys.
class TestDesktopIcons : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theGridFitsTheSize()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        QCOMPARE(scene.first->property("columns").toInt(), 4);
        QCOMPARE(scene.first->property("rows").toInt(), 4);
        // No size is known here.
        QCOMPARE(scene.second->property("columns").toInt(), 0);
        QCOMPARE(scene.second->property("rows").toInt(), 0);
        QCOMPARE(IconScene::icons(scene.first).size(), 6);

        // An icon is 96 x 106, with a space of 4.
        const QQuickItem* const icon = scene.icon("Trash");
        QCOMPARE(cellOf(icon), QPointF(1, 1));
        QCOMPARE(icon->mapToItem(scene.first, QPointF()), QPointF(16 + 100, 16 + 110));
        QCOMPARE(icon->size(), QSizeF(96, 106));

        // A bar at the top.
        scene.first->setProperty("topInset", 80);
        IconScene::settle();
        QCOMPARE(scene.first->property("rows").toInt(), 3);
        QCOMPARE(cellOf(scene.icon("browser.desktop")), QPointF(1, 2));
        QCOMPARE(scene.icon("Projects")->mapToItem(scene.first, QPointF()), QPointF(16, 80));
        // No cell fits.
        scene.first->setProperty("topInset", 450);
        IconScene::settle();
        QCOMPARE(scene.first->property("rows").toInt(), 0);
        QCOMPARE(scene.warnings, QStringList());
    }

    void anotherIconSizeKeepsEachIconInside()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        QVERIFY(scene.places->move({"Trash"_ba}, u"DP-1"_s, 3, 3));
        IconScene::settle();
        for (const auto& [size, columns, rows] : {std::tuple(0, 5, 5), std::tuple(2, 4, 3), std::tuple(1, 4, 4)}) {
            scene.object->setProperty("size", size);
            IconScene::settle();
            QCOMPARE(scene.first->property("columns").toInt(), columns);
            QCOMPARE(scene.first->property("rows").toInt(), rows);
            QCOMPARE(IconScene::icons(scene.first).size(), 6);
            for (const QQuickItem* const icon : IconScene::icons(scene.first)) {
                const QRectF place = icon->mapRectToItem(scene.first, icon->boundingRect());
                QVERIFY(QRectF(0, 0, 500, 500).contains(place));
            }
        }
        QCOMPARE(cellOf(scene.icon("Trash")), QPointF(3, 3));
    }

    void anIconCanStandBetweenCells()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.places->setAlignToGrid(false);
        QVERIFY(scene.places->move({"Trash"_ba}, u"DP-1"_s, 2.5, 1.25));
        QCOMPARE(scene.icon("Trash")->mapToItem(scene.first, QPointF()), QPointF(16 + 250, 16 + 137.5));
    }

    void thePointerSelects()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Projects");
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        QVERIFY(scene.icon("Projects")->property("selected").toBool());
        scene.press("Notes.txt", Qt::LeftButton, Qt::ControlModifier);
        QCOMPARE(scene.selected(), (QByteArrayList{"Notes.txt", "Projects"}));
        scene.press("Projects", Qt::LeftButton, Qt::ControlModifier);
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
        scene.press(kEmpty);
        QCOMPARE(scene.selected(), QByteArrayList());
        QCOMPARE(scene.ringCount(), 0);
        QTest::mouseDClick(scene.window, Qt::LeftButton, {}, IconScene::centerOf(scene.icon("Notes.txt")));
        QCOMPARE(scene.value(u"openCount"_s).toInt(), 1);
        QCOMPARE(scene.value(u"opened"_s).toList(), QVariantList{"Notes.txt"_ba});
    }

    // A finger has no right button, so a tap never asks for a menu.
    void aFingerSelectsAndAsksForNoMenu()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.tap(IconScene::centerOf(scene.icon("Projects")));
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        QCOMPARE(scene.value(u"menuCount"_s).toInt(), 0);
        scene.tap(kEmpty);
        QCOMPARE(scene.selected(), QByteArrayList());
        QCOMPARE(scene.value(u"menuCount"_s).toInt(), 0);
        // The right button of a mouse still does.
        scene.press("Notes.txt", Qt::RightButton);
        QCOMPARE(scene.value(u"menuCount"_s).toInt(), 1);
        scene.press(kEmpty, Qt::RightButton);
        QCOMPARE(scene.value(u"menuCount"_s).toInt(), 2);
    }

    void aFrameSelects()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.other->forceActiveFocus();
        // From the empty bottom of the second column to the lower left.
        scene.drag({250, 480}, {190, 200});
        const QQuickItem* const frame = IconScene::part(scene.first, u"frame"_s);
        QVERIFY(frame->isVisible());
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        QTest::mouseMove(scene.window, {100, 200});
        QCoreApplication::processEvents();
        QCOMPARE(scene.selected(), (QByteArrayList{"North coast.png", "Notes.txt", "Trash", "browser.desktop"}));
        QTest::mouseMove(scene.window, {190, 200});
        QCoreApplication::processEvents();
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        scene.release({190, 200});
        QVERIFY(!frame->isVisible());
        // The keys now work on these icons.
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"opened"_s).toList(), QVariantList{"Trash"_ba});

        // A drag that starts on an icon takes this icon, and it is no frame.
        scene.press(kEmpty);
        scene.drag(IconScene::centerOf(scene.icon("Projects")), {300, 300});
        QVERIFY(!frame->isVisible());
        scene.release({300, 300});
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
    }

    // Tab shows the ring. The pointer, and a window that comes back, do not.
    void theRingIsForTheKeys()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        QCOMPARE(scene.ringCount(), 0);
        scene.other->forceActiveFocus();
        scene.key(Qt::Key_Tab);
        QVERIFY(scene.hasRing("Projects"));
        QCOMPARE(scene.selected(), QByteArrayList());
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"opened"_s).toList(), QVariantList{"Projects"_ba});
        scene.key(Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(scene.other->hasActiveFocus());
        QCOMPARE(scene.ringCount(), 0);

        scene.press("Notes.txt");
        QCOMPARE(scene.ringCount(), 0);
        const auto leaveAndComeBack = [&scene] {
            QQuickWindow another;
            another.show();
            another.requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(&another));
            IconScene::settle();
            scene.window->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(scene.window));
            IconScene::settle();
        };
        leaveAndComeBack();
        QCOMPARE(scene.ringCount(), 0);
        scene.key(Qt::Key_Down);
        QVERIFY(scene.hasRing("North coast.png"));
        leaveAndComeBack();
        QVERIFY(scene.hasRing("North coast.png"));
        QCOMPARE(scene.ringCount(), 1);
    }

    void theIconsAreOneTabStop()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.other->forceActiveFocus();
        scene.key(Qt::Key_Tab);
        scene.key(Qt::Key_Tab);
        // The second view is a Tab stop too, and it has no icon.
        QVERIFY(scene.value(u"activeFocusItem"_s).value<QQuickItem*>() != scene.other);
        scene.key(Qt::Key_Tab);
        QVERIFY(scene.other->hasActiveFocus());
    }

    void theArrowsGoByPlace()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Notes.txt");
        scene.key(Qt::Key_Left);
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
        scene.key(Qt::Key_Right);
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        scene.key(Qt::Key_Right);
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        scene.key(Qt::Key_Left);
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
        scene.key(Qt::Key_End);
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        scene.key(Qt::Key_Home);
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        // The order of the files does not count.
        QVERIFY(scene.places->move({"Projects"_ba}, u"DP-1"_s, 3, 3));
        IconScene::settle();
        QVERIFY(scene.hasRing("Projects"));
        scene.key(Qt::Key_Left);
        QCOMPARE(scene.selected(), QByteArrayList{"browser.desktop"});
        scene.key(Qt::Key_End);
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        scene.key(Qt::Key_Up);
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        // Shift selects more.
        scene.key(Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(scene.selected(), (QByteArrayList{"Trash", "server.desktop"}));
        scene.key(Qt::Key_Space);
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        QVERIFY(scene.hasRing("server.desktop"));
        scene.key(Qt::Key_Space);
        QCOMPARE(scene.selected().size(), 2);
        scene.key(Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(scene.selected().size(), 6);
        scene.key(Qt::Key_Escape);
        QCOMPARE(scene.selected().size(), 0);
        QVERIFY(scene.hasRing("server.desktop"));
    }

    // The app gets it as each other icon, because it asks the user whether the
    // app may start.
    void anAppThatIsNotAllowedIsAQuestionOfTheApp()
    {
        IconFilesModel files(sampleFiles());
        files.add({.fileName = "game.desktop", .kind = IconKind::AppLink});
        const IconScene scene(&files);
        scene.press("game.desktop");
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"openCount"_s).toInt(), 1);
        QCOMPARE(scene.value(u"opened"_s).toList(), QVariantList{"game.desktop"_ba});
        scene.press("Notes.txt", Qt::LeftButton, Qt::ControlModifier);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"opened"_s).toList(), (QVariantList{"game.desktop"_ba, "Notes.txt"_ba}));
    }

    void onlyReturnOpens()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("browser.desktop");
        // Alt and Return are not for this.
        scene.key(Qt::Key_Return, Qt::AltModifier);
        QCOMPARE(scene.value(u"openCount"_s).toInt(), 0);
        scene.key(Qt::Key_Enter, Qt::KeypadModifier);
        QCOMPARE(scene.value(u"openCount"_s).toInt(), 1);
    }

    void theFieldRenames()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        // Only the change of the row ends the field here.
        QVERIFY(scene.first->setProperty("_renameEndTime", 60000));
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        QQuickItem* const field = scene.field();
        QVERIFY(field);
        QVERIFY(field->hasActiveFocus());
        QCOMPARE(field->property("text").toString(), u"Notes.txt"_s);
        QCOMPARE(field->property("selectedText").toString(), u"Notes"_s);
        scene.key(Qt::Key_Down);
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});

        // The errors of the name keep the field.
        scene.type(u"/"_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(errorOf(scene), u"A name cannot contain /"_s);
        scene.key(Qt::Key_A, Qt::ControlModifier);
        scene.key(Qt::Key_Backspace);
        QCOMPARE(errorOf(scene), QString());
        scene.type(u" "_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(errorOf(scene), u"Type a name"_s);
        QCOMPARE(scene.value(u"renameCount"_s).toInt(), 0);

        // The error of the app too.
        scene.key(Qt::Key_Backspace);
        scene.type(u"taken"_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"renameCount"_s).toInt(), 1);
        QCOMPARE(scene.value(u"renameFrom"_s).toByteArray(), "Notes.txt");
        QCOMPARE(scene.value(u"renameTo"_s).toString(), u"taken"_s);
        // It asks only once while the app works.
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"renameCount"_s).toInt(), 1);
        QVERIFY(finish(scene, "Notes.txt", u"taken"_s, scene.first->property("nameTakenText").toString()));
        QCOMPARE(errorOf(scene), u"The desktop has a file with this name"_s);
        QVERIFY(field->hasActiveFocus());

        scene.type(u"2"_s);
        QCOMPARE(errorOf(scene), QString());
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"renameTo"_s).toString(), u"taken2"_s);
        scene.places->rename("Notes.txt"_ba, "taken2"_ba);
        QVERIFY(finish(scene, "Notes.txt", u"taken2"_s, {}));
        IconScene::settle();
        // The folder follows later. Until then the field shows the new name.
        QVERIFY(scene.field());
        files.rename("Notes.txt", "taken2");
        IconScene::settle();
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), QByteArrayList{"taken2"});
        QVERIFY(scene.hasRing("taken2"));
        // The Return of the field did not open the icon. The next one does.
        QCOMPARE(scene.value(u"openCount"_s).toInt(), 0);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"opened"_s).toList(), QVariantList{"taken2"_ba});
        QCOMPARE(scene.warnings, QStringList());
    }

    // An app keeps its label when its file gets another name.
    void aRenameWithTheSameLabelEnds()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("browser.desktop");
        scene.key(Qt::Key_F2);
        QCOMPARE(scene.field()->property("text").toString(), u"browser.desktop"_s);
        scene.type(u"web"_s);
        scene.key(Qt::Key_Return);
        scene.places->rename("browser.desktop"_ba, "web.desktop"_ba);
        QVERIFY(finish(scene, "browser.desktop", u"web.desktop"_s, {}));
        IconFile renamed = sampleFiles()[3];
        renamed.fileName = "web.desktop";
        files.change("browser.desktop", renamed);
        QTRY_VERIFY(!scene.field());
        QVERIFY(scene.hasRing("web.desktop"));
    }

    void aRenameEndsWithItsFocus()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        const auto start = [&scene] {
            scene.press("Notes.txt");
            scene.key(Qt::Key_F2);
            return scene.field() != nullptr;
        };
        QVERIFY(start());
        scene.press("Projects");
        QVERIFY(!scene.field());
        scene.key(Qt::Key_Down);
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});

        QVERIFY(start());
        scene.press("Projects", Qt::RightButton);
        QVERIFY(!scene.field());
        QVERIFY(start());
        scene.press(kEmpty);
        QVERIFY(!scene.field());
        QVERIFY(start());
        scene.key(Qt::Key_Tab);
        QTRY_VERIFY(!scene.field());

        // Escape, and a name with no change, give the keys back.
        for (const Qt::Key key : {Qt::Key_Escape, Qt::Key_Return}) {
            QVERIFY(start());
            scene.key(key);
            QVERIFY(!scene.field());
            QVERIFY(scene.hasRing("Notes.txt"));
        }
        QCOMPARE(scene.value(u"renameCount"_s).toInt(), 0);

        // The answer comes after the field went away.
        QVERIFY(start());
        scene.type(u"z"_s);
        scene.key(Qt::Key_Return);
        scene.key(Qt::Key_Escape);
        QVERIFY(!finish(scene, "Notes.txt", u"z.txt"_s, u"late"_s));
        QVERIFY(!scene.field());
    }

    // The answer to an older rename does not reach the field of another file.
    void aLateAnswerIsForItsOwnField()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        for (const QByteArray& name : {"Notes.txt"_ba, "Projects"_ba}) {
            scene.key(Qt::Key_Escape);
            scene.press(name);
            scene.key(Qt::Key_F2);
            scene.type(u"new"_s);
            scene.key(Qt::Key_Return);
        }
        QCOMPARE(scene.value(u"renameCount"_s).toInt(), 2);
        QVERIFY(!finish(scene, "Notes.txt", u"new.txt"_s, u"late"_s));
        QCOMPARE(errorOf(scene), QString());
        QVERIFY(finish(scene, "Projects", u"new"_s, u"mine"_s));
        QCOMPARE(errorOf(scene), u"mine"_s);
    }

    // The folder drops the old name before it shows the new one. The ring goes
    // to a near icon and back, and the next key does not move it again.
    void theRingStaysOnARenamedIcon()
    {
        for (const Qt::Key key : {Qt::Key_Space, Qt::Key_Escape}) {
            IconFilesModel files(sampleFiles());
            const IconScene scene(&files);
            scene.press("Projects");
            for (int i = 0; i < 10 && !scene.hasRing("Notes.txt"); ++i) {
                scene.key(Qt::Key_Down);
            }
            QVERIFY(scene.hasRing("Notes.txt"));
            scene.places->rename("Notes.txt"_ba, "New.txt"_ba);
            files.remove("Notes.txt");
            IconScene::settle();
            QVERIFY(!scene.selection->current().isEmpty());
            files.add({.fileName = "New.txt"});
            IconScene::settle();
            QVERIFY(scene.hasRing("New.txt"));
            scene.key(key);
            QVERIFY(scene.hasRing("New.txt"));
        }
    }

    // Nor the field of the same file, for another new name.
    void aLateAnswerIsForItsOwnName()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        for (const QString& name : {u"one"_s, u"two"_s}) {
            scene.key(Qt::Key_Escape);
            scene.press("Notes.txt");
            scene.key(Qt::Key_F2);
            scene.type(name);
            scene.key(Qt::Key_Return);
        }
        QCOMPARE(scene.value(u"renameCount"_s).toInt(), 2);
        QVERIFY(!finish(scene, "Notes.txt", u"one.txt"_s, u"late"_s));
        QVERIFY(!finish(scene, "Notes.txt", u"one.txt"_s, {}));
        QCOMPARE(errorOf(scene), QString());
        QVERIFY(finish(scene, "Notes.txt", u"two.txt"_s, u"mine"_s));
        QCOMPARE(errorOf(scene), u"mine"_s);
    }

    void theFieldKeepsItsMenu()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"half"_s);
        scene.press(IconScene::centerOf(scene.field()), Qt::RightButton);
        QTRY_VERIFY(!scene.field() || !scene.field()->hasActiveFocus());
        QVERIFY(scene.field());
        QCOMPARE(scene.field()->property("text").toString(), u"half.txt"_s);
        scene.key(Qt::Key_Escape);
        QTRY_VERIFY(scene.field() && scene.field()->hasActiveFocus());
        // The file goes away while the menu is open. The focus that comes back from the menu does not end the pause.
        scene.first->setProperty("_calmTime", 1000);
        scene.press(IconScene::centerOf(scene.field()), Qt::RightButton);
        QTRY_VERIFY(!scene.field()->hasActiveFocus());
        files.remove("Notes.txt");
        IconScene::settle();
        QVERIFY(!scene.field());
        QTRY_VERIFY(scene.first->hasActiveFocus());
        QVERIFY(isCalm(scene));
        QTRY_VERIFY(!isCalm(scene));
        scene.key(Qt::Key_Home);
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        QCOMPARE(scene.warnings, QStringList());
    }

    // The app gives the focus to another item while the menu is open.
    void aFieldThatLosesTheFocusToItsMenu()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"half"_s);
        scene.press(IconScene::centerOf(scene.field()), Qt::RightButton);
        QTRY_VERIFY(!scene.field()->hasActiveFocus());
        scene.other->forceActiveFocus();
        IconScene::settle();
        QVERIFY(scene.field());
        QObject* const menu = menuOf(scene.field());
        QVERIFY(menu);
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!scene.field());
        QVERIFY(scene.other->hasActiveFocus());
        QCOMPARE(scene.value(u"renameCount"_s).toInt(), 0);
        QCOMPARE(scene.warnings, QStringList());
    }

    // An icon with an open field goes to another monitor. The keys stay here,
    // on a near icon, and the file stays selected.
    void anIconGoesToAnotherMonitorDuringItsRename()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.object->setProperty("secondWidth", 500);
        IconScene::settle();
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        QVERIFY(scene.field());
        QVERIFY(scene.places->move({"Notes.txt"_ba}, u"DP-2"_s, 1, 1));
        IconScene::settle();
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
        QCOMPARE(scene.ringCount(), 1);
        QVERIFY(!scene.hasRing("Notes.txt"));
        QTRY_VERIFY(!isCalm(scene));
        scene.key(Qt::Key_Home);
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        QCOMPARE(scene.warnings, QStringList());
    }

    // The renamed icon goes to another cell, and the ring goes with it.
    void aRenameWithAutomaticArrangement_data()
    {
        QTest::addColumn<bool>("folderFirst");
        QTest::newRow("the app tells it first") << false;
        QTest::newRow("the folder shows it first") << true;
    }
    void aRenameWithAutomaticArrangement()
    {
        QFETCH(const bool, folderFirst);
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.places->setArrangeAutomatically(true);
        IconScene::settle();
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"z"_s);
        scene.key(Qt::Key_Return);
        if (folderFirst) {
            files.rename("Notes.txt", "z.txt");
            IconScene::settle();
        }
        scene.places->rename("Notes.txt"_ba, "z.txt"_ba);
        finish(scene, "Notes.txt", u"z.txt"_s, {});
        IconScene::settle();
        if (!folderFirst) {
            files.rename("Notes.txt", "z.txt");
            IconScene::settle();
        }
        QCOMPARE(cellOf(scene.icon("z.txt")), QPointF(1, 1));
        QCOMPARE(scene.selected(), QByteArrayList{"z.txt"});
        QVERIFY(scene.hasRing("z.txt"));
        QCOMPARE(scene.ringCount(), 1);
    }

    void aHeldKeyOpensOnce()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Projects");
        scene.hold(Qt::Key_Return);
        QCOMPARE(scene.value(u"openCount"_s).toInt(), 1);
        scene.hold(Qt::Key_Menu);
        QCOMPARE(scene.value(u"menuCount"_s).toInt(), 1);
        // Escape ends only the rename.
        scene.key(Qt::Key_F2);
        scene.hold(Qt::Key_Escape);
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        scene.key(Qt::Key_Escape);
        QCOMPARE(scene.selected(), QByteArrayList());
    }

    // The app refuses the name at once. A held key does not ask again.
    void aHeldKeyRenamesOnce()
    {
        for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Enter}) {
            IconFilesModel files(sampleFiles());
            const IconScene scene(&files);
            connect(scene.first, SIGNAL(renameRequested(QVariant, QString)), scene.object.get(), SLOT(refuse()));
            scene.press("Notes.txt");
            scene.key(Qt::Key_F2);
            scene.type(u"taken"_s);
            scene.hold(key);
            QCOMPARE(errorOf(scene), u"no"_s);
            QCOMPARE(scene.value(u"renameCount"_s).toInt(), 1);
            QCOMPARE(scene.value(u"openCount"_s).toInt(), 0);
            scene.key(key);
            QCOMPARE(scene.value(u"renameCount"_s).toInt(), 2);
        }
    }

    // Two presses of one icon are not a double click in these tests.
    void twoPressesDoNotOpen()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        for (int i = 0; i < 4; ++i) {
            scene.press("Notes.txt");
        }
        QCOMPARE(scene.value(u"openCount"_s).toInt(), 0);
    }

    void onlyOneFileHasARename()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Trash");
        scene.key(Qt::Key_F2);
        QVERIFY(!scene.field());
        scene.key(Qt::Key_A, Qt::ControlModifier);
        scene.key(Qt::Key_F2);
        QVERIFY(!scene.field());
        bool started = true;
        QVERIFY(QMetaObject::invokeMethod(scene.first, "startRename", Q_RETURN_ARG(bool, started),
                                          Q_ARG(QVariant, "gone"_ba)));
        QVERIFY(!started);
        QVERIFY(QMetaObject::invokeMethod(scene.first, "startRename", Q_RETURN_ARG(bool, started),
                                          Q_ARG(QVariant, "Projects"_ba)));
        QVERIFY(started);
        // The dot of a folder starts no extension.
        QCOMPARE(scene.field()->property("selectedText").toString(), u"Projects"_s);
    }

    // The file goes away while the user types its new name. The keys that still come were for the field.
    void theKeysAfterTheFieldGoes_data()
    {
        QTest::addColumn<int>("key");
        QTest::addColumn<int>("modifiers");
        QTest::newRow("Delete") << int(Qt::Key_Delete) << 0;
        QTest::newRow("Return") << int(Qt::Key_Return) << 0;
        QTest::newRow("Escape") << int(Qt::Key_Escape) << 0;
        QTest::newRow("Space") << int(Qt::Key_Space) << 0;
        QTest::newRow("Home") << int(Qt::Key_Home) << 0;
        QTest::newRow("F2") << int(Qt::Key_F2) << 0;
        QTest::newRow("Menu") << int(Qt::Key_Menu) << 0;
        QTest::newRow("all icons") << int(Qt::Key_A) << int(Qt::ControlModifier);
        QTest::newRow("cut") << int(Qt::Key_X) << int(Qt::ControlModifier);
        QTest::newRow("copy") << int(Qt::Key_C) << int(Qt::ControlModifier);
        QTest::newRow("paste") << int(Qt::Key_V) << int(Qt::ControlModifier);
        QTest::newRow("a shortcut of the app") << int(Qt::Key_D) << int(Qt::ControlModifier);
    }
    void theKeysAfterTheFieldGoes()
    {
        QFETCH(const int, key);
        QFETCH(const int, modifiers);
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        QVERIFY(startThatLosesItsFile(scene, files));
        const QByteArray current = scene.selection->current();
        scene.hold(Qt::Key(key), Qt::KeyboardModifiers(modifiers));
        QCOMPARE(whatTheKeysDid(scene), QString());
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), QByteArrayList());
        QCOMPARE(scene.selection->current(), current);
        // After a pause, the icons take the keys again.
        QTRY_VERIFY(!isCalm(scene));
        scene.key(Qt::Key_Delete);
        QCOMPARE(scene.value(u"appKeys"_s).toList(), QVariantList{int(Qt::Key_Delete)});
        scene.key(Qt::Key_Home);
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
    }

    // Each key starts the pause again, so the user can type on for longer than that.
    void theUserTypesOnAfterTheFieldGoes()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 1000);
        QVERIFY(startThatLosesItsFile(scene, files));
        QElapsedTimer time;
        time.start();
        while (time.elapsed() < 1500) {
            scene.type(u"new"_s);
            QTest::qWait(20);
        }
        scene.key(Qt::Key_Delete);
        scene.key(Qt::Key_Return);
        QCOMPARE(whatTheKeysDid(scene), QString());
        QCOMPARE(scene.selected(), QByteArrayList());
    }

    // The same for a held key. It repeats for longer than the pause.
    void aHeldKeyAfterTheFieldGoes()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 1000);
        QVERIFY(startThatLosesItsFile(scene, files));
        QElapsedTimer time;
        time.start();
        while (time.elapsed() < 1500) {
            QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Delete, {}, {}, true);
            QCoreApplication::sendEvent(scene.window, &repeat);
            QTest::qWait(20);
        }
        QCOMPARE(whatTheKeysDid(scene), QString());
    }

    // A key repeats for the first time after 500 ms or more. The pause is over then.
    void aHeldKeyRepeatsAfterThePause_data()
    {
        QTest::addColumn<int>("key");
        QTest::addColumn<int>("modifiers");
        QTest::addColumn<int>("pressedInPause");
        QTest::addColumn<int>("pressedLater");
        // The field got the press.
        QTest::newRow("Delete") << int(Qt::Key_Delete) << 0 << 0 << 0;
        QTest::newRow("Home") << int(Qt::Key_Home) << 0 << 0 << 0;
        QTest::newRow("a shortcut") << int(Qt::Key_D) << int(Qt::ControlModifier) << 0 << 0;
        QTest::newRow("Delete from the pause") << int(Qt::Key_Delete) << 0 << int(Qt::Key_Delete) << 0;
        // The press of a modifier does not end the repeats of the held key.
        QTest::newRow("Shift is new") << int(Qt::Key_Delete) << int(Qt::ShiftModifier) << 0 << int(Qt::Key_Shift);
        QTest::newRow("Ctrl is new") << int(Qt::Key_D) << int(Qt::ControlModifier) << 0 << int(Qt::Key_Control);
        QTest::newRow("Alt is new") << int(Qt::Key_Home) << int(Qt::AltModifier) << 0 << int(Qt::Key_Alt);
        QTest::newRow("Meta is new") << int(Qt::Key_Home) << int(Qt::MetaModifier) << 0 << int(Qt::Key_Meta);
        QTest::newRow("Caps Lock is new") << int(Qt::Key_Delete) << 0 << 0 << int(Qt::Key_CapsLock);
    }
    void aHeldKeyRepeatsAfterThePause()
    {
        QFETCH(const int, key);
        QFETCH(const int, modifiers);
        QFETCH(const int, pressedInPause);
        QFETCH(const int, pressedLater);
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        QVERIFY(startThatLosesItsFile(scene, files));
        if (pressedInPause != 0) {
            QTest::keyPress(scene.window, Qt::Key(pressedInPause));
        }
        QTRY_VERIFY(!isCalm(scene));
        if (pressedLater != 0) {
            QTest::keyPress(scene.window, Qt::Key(pressedLater));
            scene.object->setProperty("appKeys", QVariantList());
        }
        // The window system sends a repeat as an override of a shortcut first, as here.
        QTest::simulateEvent(scene.window, true, key, Qt::KeyboardModifiers(modifiers), QString(), true);
        QCOMPARE(whatTheKeysDid(scene), QString());
        QCOMPARE(scene.selected(), QByteArrayList());
        // The held key counts as typing.
        QVERIFY(isCalm(scene));
        QTest::keyRelease(scene.window, Qt::Key(key), Qt::KeyboardModifiers(modifiers));
        QTRY_VERIFY(!isCalm(scene));
        // A new press is for the icons, with its repeats.
        scene.hold(Qt::Key_Delete);
        QCOMPARE(scene.value(u"appKeys"_s).toList(), QVariantList(3, int(Qt::Key_Delete)));
    }

    // Tab and Shift+Tab move on, a click counts, and so does a new focus of the icons.
    void whatEndsThePause_data()
    {
        QTest::addColumn<int>("action");
        QTest::newRow("a click on an icon") << 0;
        QTest::newRow("a click on the empty desktop") << 1;
        QTest::newRow("a right click") << 2;
        QTest::newRow("Tab and back") << 3;
        QTest::newRow("Shift+Tab and back") << 4;
        QTest::newRow("the app gives the focus back") << 5;
    }
    void whatEndsThePause()
    {
        QFETCH(const int, action);
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        QVERIFY(startThatLosesItsFile(scene, files));
        // The focus that the icons got from the field does not end it.
        QVERIFY(scene.first->hasActiveFocus());
        QVERIFY(isCalm(scene));
        scene.key(Qt::Key_Delete);
        QCOMPARE(whatTheKeysDid(scene), QString());
        switch (action) {
        case 0:
            scene.press("Projects");
            break;
        case 1:
            scene.press(kEmpty);
            break;
        case 2:
            scene.press("Projects", Qt::RightButton);
            break;
        case 3:
        case 4: {
            const Qt::KeyboardModifiers shift = action == 3 ? Qt::NoModifier : Qt::ShiftModifier;
            scene.key(action == 3 ? Qt::Key_Tab : Qt::Key_Backtab, shift);
            QVERIFY(!scene.first->hasActiveFocus());
            scene.first->forceActiveFocus();
            break;
        }
        default:
            scene.other->forceActiveFocus();
            scene.first->forceActiveFocus();
        }
        IconScene::settle();
        QVERIFY(!isCalm(scene));
        scene.key(Qt::Key_Home);
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        QCOMPARE(scene.warnings, QStringList());
    }

    // The user ended the field, so the next key is for the icons.
    void theUserEndsTheField()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        for (const int action : {0, 1, 2, 3, 4}) {
            scene.press("Notes.txt");
            scene.key(Qt::Key_F2);
            QVERIFY(scene.field());
            if (action == 0) {
                scene.key(Qt::Key_Escape);
            } else if (action == 1) {
                scene.key(Qt::Key_Return);
            } else if (action == 2) {
                scene.press(kEmpty);
            } else if (action == 3) {
                // The row does not change, as with the name of an app. The end of the time closes the field.
                scene.type(u"same"_s);
                scene.key(Qt::Key_Return);
                QVERIFY(finish(scene, "Notes.txt", u"same.txt"_s, {}));
                QTRY_VERIFY(!scene.field());
            } else {
                scene.type(u"new"_s);
                scene.key(Qt::Key_Return);
                scene.places->rename("Notes.txt"_ba, "new.txt"_ba);
                QVERIFY(finish(scene, "Notes.txt", u"new.txt"_s, {}));
                files.rename("Notes.txt", "new.txt");
                IconScene::settle();
            }
            QVERIFY(!scene.field());
            QVERIFY(!isCalm(scene));
            scene.key(Qt::Key_Home);
            QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        }
    }

    // The folder shows the new name before the app answers. The ring is on another icon until then.
    void aRenameThatTheFolderShowsFirst()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"new"_s);
        scene.key(Qt::Key_Return);
        files.rename("Notes.txt", "new.txt");
        IconScene::settle();
        QVERIFY(!scene.field());
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"openCount"_s).toInt(), 0);
        scene.places->rename("Notes.txt"_ba, "new.txt"_ba);
        QVERIFY(!finish(scene, "Notes.txt", u"new.txt"_s, {}));
        QVERIFY(scene.hasRing("new.txt"));
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"opened"_s).toList(), QVariantList{"new.txt"_ba});
    }

    // The folder shows a rename in two steps, and the app answers before, between or after them. The pause lasts
    // until the ring is on the renamed icon again.
    void anAnswerWhileTheIconIsAway_data()
    {
        QTest::addColumn<int>("answerAt");
        QTest::newRow("before the steps") << 0;
        QTest::newRow("between the steps") << 1;
        QTest::newRow("after the steps") << 2;
    }
    void anAnswerWhileTheIconIsAway()
    {
        QFETCH(const int, answerAt);
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"new"_s);
        scene.key(Qt::Key_Return);
        const auto answer = [&](int step) {
            if (step == answerAt) {
                scene.places->rename("Notes.txt"_ba, "new.txt"_ba);
                finish(scene, "Notes.txt", u"new.txt"_s, {});
                IconScene::settle();
            }
        };
        answer(0);
        files.remove("Notes.txt");
        IconScene::settle();
        answer(1);
        QVERIFY(!scene.field());
        QVERIFY(!scene.hasRing("new.txt"));
        // The ring is on another icon.
        scene.key(Qt::Key_Return);
        scene.key(Qt::Key_Delete);
        QCOMPARE(scene.value(u"openCount"_s).toInt(), 0);
        QCOMPARE(scene.value(u"appKeys"_s).toList(), QVariantList());
        files.add({.fileName = "new.txt"});
        IconScene::settle();
        answer(2);
        QVERIFY(scene.hasRing("new.txt"));
        QVERIFY(!isCalm(scene));
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"opened"_s).toList(), QVariantList{"new.txt"_ba});
    }

    // An undo of the app gives the file another name while the user types. This is not the rename of the user.
    void anotherRenameDuringARename()
    {
        for (const bool hadAnError : {false, true}) {
            IconFilesModel files(sampleFiles());
            const IconScene scene(&files);
            scene.first->setProperty("_calmTime", 60000);
            scene.press("Notes.txt");
            scene.key(Qt::Key_F2);
            scene.type(u"new"_s);
            if (hadAnError) {
                scene.key(Qt::Key_Return);
                QVERIFY(finish(scene, "Notes.txt", u"new.txt"_s, u"It has no space"_s));
            }
            files.remove("Notes.txt");
            IconScene::settle();
            files.add({.fileName = "old.txt"});
            scene.places->rename("Notes.txt"_ba, "old.txt"_ba);
            IconScene::settle();
            QVERIFY(!scene.field());
            QVERIFY(scene.hasRing("old.txt"));
            scene.key(Qt::Key_Delete);
            QCOMPARE(scene.value(u"appKeys"_s).toList(), QVariantList());
        }
    }

    // Another program replaces the file before the app answers. The ring is on a neighbor for good then, and a new name
    // of this one does not end the pause.
    void aRenameOfTheNeighborDuringTheAnswer()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"new"_s);
        scene.key(Qt::Key_Return);
        files.remove("Notes.txt");
        IconScene::settle();
        files.add({.fileName = "Notes.txt"});
        IconScene::settle();
        const QByteArray neighbor = scene.selection->current();
        QVERIFY(!neighbor.isEmpty() && neighbor != "Notes.txt");
        scene.places->rename(neighbor, "x.txt"_ba);
        files.rename(neighbor, "x.txt");
        IconScene::settle();
        QCOMPARE(scene.selection->current(), "x.txt");
        scene.key(Qt::Key_Delete);
        QCOMPARE(scene.value(u"appKeys"_s).toList(), QVariantList());
    }

    // The neighbor gets the new name of the file, before the folder shows the file with it.
    void theNeighborTakesTheNewName()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"new"_s);
        scene.key(Qt::Key_Return);
        files.remove("Notes.txt");
        IconScene::settle();
        const QByteArray neighbor = scene.selection->current();
        scene.places->rename("Notes.txt"_ba, "new.txt"_ba);
        IconScene::settle();
        scene.places->rename("new.txt"_ba, "other.txt"_ba);
        IconScene::settle();
        scene.places->rename(neighbor, "new.txt"_ba);
        files.rename(neighbor, "new.txt");
        IconScene::settle();
        QCOMPARE(scene.selection->current(), "new.txt");
        QVERIFY(isCalm(scene));
    }

    // The ring goes to the icon of the rename before this one.
    void theNeighborIsTheLastRenamedIcon()
    {
        IconFilesModel files({{.fileName = "a.txt"}, {.fileName = "b.txt"}});
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        scene.press("a.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"new"_s);
        scene.key(Qt::Key_Return);
        scene.places->rename("a.txt"_ba, "new.txt"_ba);
        QVERIFY(finish(scene, "a.txt", u"new.txt"_s, {}));
        files.rename("a.txt", "new.txt");
        IconScene::settle();
        QVERIFY(!scene.field());
        scene.press("b.txt");
        scene.key(Qt::Key_F2);
        QVERIFY(scene.field());
        scene.type(u"c"_s);
        files.remove("b.txt");
        IconScene::settle();
        QCOMPARE(scene.selection->current(), "new.txt");
        QVERIFY(isCalm(scene));
    }

    // The icons go away while the app renames the file.
    void theIconsHideDuringTheAnswer()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"new"_s);
        scene.key(Qt::Key_Return);
        scene.first->setProperty("iconsShown", false);
        QVERIFY(isCalm(scene));
        scene.places->rename("Notes.txt"_ba, "new.txt"_ba);
        files.rename("Notes.txt", "new.txt");
        IconScene::settle();
        QCOMPARE(scene.selection->current(), "new.txt");
        QVERIFY(isCalm(scene));
    }

    // The neighbor has the typed name already. The app tells the error later.
    void theNeighborHasTheTypedName()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        QVERIFY(startThatLosesItsFile(scene, files));
        const QByteArray neighbor = scene.selection->current();
        files.add({.fileName = "Notes.txt"});
        IconScene::settle();
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.key(Qt::Key_A, Qt::ControlModifier);
        scene.type(QString::fromUtf8(neighbor));
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"renameTo"_s).toString(), QString::fromUtf8(neighbor));
        scene.object->setProperty("appKeys", QVariantList()); // the open field leaves the Ctrl key to the app
        files.remove("Notes.txt");
        IconScene::settle();
        QCOMPARE(scene.selection->current(), neighbor);
        QVERIFY(isCalm(scene));
        scene.key(Qt::Key_Delete);
        QCOMPARE(whatTheKeysDid(scene), u"renameCount"_s);
    }

    // A program saves the file as a new one. The folder shows it in one step, or in two.
    void theFileIsReplacedDuringItsRename_data()
    {
        QTest::addColumn<bool>("isOneStep");
        QTest::newRow("one step") << true;
        QTest::newRow("two steps") << false;
    }
    void theFileIsReplacedDuringItsRename()
    {
        QFETCH(const bool, isOneStep);
        for (const Qt::Key key : {Qt::Key_Delete, Qt::Key_Return}) {
            IconFilesModel files(sampleFiles());
            const IconScene scene(&files);
            scene.first->setProperty("_calmTime", 60000);
            scene.press("Notes.txt");
            scene.key(Qt::Key_F2);
            scene.type(u"new"_s);
            files.remove("Notes.txt");
            if (!isOneStep) {
                IconScene::settle();
            }
            files.add({.fileName = "Notes.txt"});
            IconScene::settle();
            QVERIFY(!scene.field());
            scene.key(key);
            QCOMPARE(whatTheKeysDid(scene), QString());
        }
    }

    // The view gets the icons of another monitor. The selection stays, and Delete would go to the app.
    void theMonitorChangesDuringARename()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.type(u"new"_s);
        scene.first->setProperty("monitor", u"DP-3"_s);
        IconScene::settle();
        QVERIFY(!scene.field());
        scene.key(Qt::Key_Delete);
        scene.key(Qt::Key_Return);
        QCOMPARE(whatTheKeysDid(scene), QString());
    }

    // The icons have the focus when the folder gets a problem. They are no Tab stop after that.
    void aProblemWhileTheIconsHaveTheFocus()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Notes.txt");
        scene.object->setProperty("problem", 1);
        IconScene::settle();
        scene.other->forceActiveFocus();
        scene.key(Qt::Key_Tab);
        scene.key(Qt::Key_Space);
        QCOMPARE(scene.value(u"folderCount"_s).toInt(), 1);
    }

    // The field is at the first icon in the order of the desktop, and it has only the name of this one. The app
    // gets all names in this order, with the id of each file.
    void theFieldRenamesSeveral()
    {
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        const std::map<QByteArray, QPointF> cells = cellsOf(scene);
        selectTrip(scene);
        scene.key(Qt::Key_F2);
        QQuickItem* const field = scene.field();
        QVERIFY(field);
        QVERIFY(field->hasActiveFocus());
        QVERIFY(scene.icon("Harbor.png")->property("renaming").toBool());
        QCOMPARE(field->property("text").toString(), u"Harbor.png"_s);
        QCOMPARE(field->property("selectedText").toString(), u"Harbor"_s);
        QCOMPARE(accessibleNameOf(field), u"New name for 3 icons"_s);
        QCOMPARE(scene.selected(), kTrip);

        // The same text, no text and a slash rename nothing.
        scene.key(Qt::Key_Return);
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), kTrip);
        scene.key(Qt::Key_F2);
        scene.type(u"a/b"_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(errorOf(scene), u"A name cannot contain /"_s);
        scene.key(Qt::Key_Escape);
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), kTrip);
        QCOMPARE(scene.value(u"allCount"_s).toInt(), 0);

        scene.key(Qt::Key_F2);
        scene.type(u"Trip"_s);
        QCOMPARE(scene.field()->property("text").toString(), u"Trip.png"_s);
        scene.key(Qt::Key_Return);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"allCount"_s).toInt(), 1);
        QCOMPARE(scene.value(u"renameCount"_s).toInt(), 0);
        QCOMPARE(scene.value(u"allNames"_s).toList(), QVariantList(kTrip.begin(), kTrip.end()));
        QCOMPARE(scene.value(u"allIds"_s).toStringList(), idsOf(files, kTrip));
        QCOMPARE(scene.value(u"allTo"_s).toString(), u"Trip.png"_s);

        // The error is at the field, and the user can try again.
        QVERIFY(finish(scene, "Harbor.png", u"Trip.png"_s, u"no"_s));
        QCOMPARE(errorOf(scene), u"no"_s);
        QCOMPARE(scene.selected(), kTrip);
        scene.type(u"s"_s);
        QCOMPARE(errorOf(scene), QString());
        scene.key(Qt::Key_Backspace);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"allCount"_s).toInt(), 2);
        QCOMPARE(scene.value(u"allNames"_s).toList(), QVariantList(kTrip.begin(), kTrip.end()));

        // Until the folder shows the new names, none of them is selected.
        tell(scene, kTrip, kNewTrip, idsOf(files, kTrip));
        QVERIFY(finish(scene, "Harbor.png", u"Trip.png"_s, {}));
        QCOMPARE(scene.selected(), QByteArrayList());
        QVERIFY(scene.field());
        showNames(files, kTrip, kNewTrip);
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), kNewTrip);
        QVERIFY(scene.hasRing("Trip 1.png"));
        for (int i = 0; i < kTrip.size(); ++i) {
            QCOMPARE(cellOf(scene.icon(kNewTrip[i])), cells.at(kTrip[i]));
        }
        QCOMPARE(cellOf(scene.icon("Notes.txt")), cells.at("Notes.txt"));
        QCOMPARE(scene.warnings, QStringList());
    }

    // Each file that got a new name keeps its cell and stays selected, and so does each other one. The undo too.
    void aPartGetsANewNameAndTheUndo_data()
    {
        QTest::addColumn<QByteArrayList>("from");
        QTest::addColumn<QByteArrayList>("to");
        QTest::addColumn<bool>("isShownFirst");
        for (const bool isShownFirst : {false, true}) {
            const char* const when = isShownFirst ? "the folder first" : "the app first";
            QTest::addRow("all, %s", when) << kTrip << kNewTrip << isShownFirst;
            QTest::addRow("not the first, %s", when) << QByteArrayList{"Old town.png", "Recordings"}
                                                     << QByteArrayList{"Trip 2.png", "Trip 3"} << isShownFirst;
            QTest::addRow("only the first, %s", when)
                << QByteArrayList{"Harbor.png"} << QByteArrayList{"Trip 1.png"} << isShownFirst;
        }
    }
    void aPartGetsANewNameAndTheUndo()
    {
        QFETCH(const QByteArrayList, from);
        QFETCH(const QByteArrayList, to);
        QFETCH(const bool, isShownFirst);
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        QVERIFY(scene.places->move({"Old town.png"_ba}, u"DP-1"_s, 2, 1));
        IconScene::settle();
        const std::map<QByteArray, QPointF> cells = cellsOf(scene);
        selectTrip(scene);
        scene.key(Qt::Key_F2);
        scene.type(u"Trip"_s);
        scene.key(Qt::Key_Return);
        QByteArrayList after = kTrip;
        for (int i = 0; i < from.size(); ++i) {
            after.replace(after.indexOf(from[i]), to[i]);
        }
        const auto change = [&](const QByteArrayList& old, const QByteArrayList& now) {
            const QStringList ids = idsOf(files, old);
            if (isShownFirst) {
                showNames(files, old, now);
            }
            tell(scene, old, now, ids);
            finish(scene, "Harbor.png", u"Trip.png"_s, {});
            if (!isShownFirst) {
                showNames(files, old, now);
            }
            IconScene::settle();
        };
        change(from, to);
        QTRY_VERIFY(!scene.field());
        QCOMPARE(scene.selected(), sorted(after));
        QCOMPARE(scene.ringCount(), 1);
        for (int i = 0; i < kTrip.size(); ++i) {
            QCOMPARE(cellOf(scene.icon(after[i])), cells.at(kTrip[i]));
        }
        change(to, from);
        QCOMPARE(scene.selected(), kTrip);
        QCOMPARE(cellsOf(scene), cells);
        QCOMPARE(scene.warnings, QStringList());
    }

    // Another file has the new name in the folder. It is not selected, also not for a moment.
    void anotherFileHasTheNewName()
    {
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        selectTrip(scene);
        const QStringList ids = idsOf(files, kTrip);
        tell(scene, kTrip, kNewTrip, ids);
        files.remove("Harbor.png");
        files.add({.fileName = "Trip 1.png", .id = u"another file"_s});
        files.rename("Old town.png", "Trip 2.png");
        IconScene::settle();
        QCOMPARE(scene.selected(), QByteArrayList{"Trip 2.png"});
        QVERIFY(!scene.hasRing("Trip 1.png"));
        // The picture was from before the rename.
        files.change("Trip 1.png", {.fileName = "Trip 1.png", .id = ids[0]});
        files.rename("Recordings", "Trip 3");
        IconScene::settle();
        QCOMPARE(scene.selected(), kNewTrip);
    }

    // Before the folder shows the new names, the user selects something else.
    void theUserSelectsBeforeTheFolderShowsTheNames_data()
    {
        QTest::addColumn<int>("action");
        QTest::addColumn<QByteArrayList>("expected");
        QTest::newRow("a click") << 0 << QByteArrayList{"Notes.txt"};
        QTest::newRow("a click with Ctrl") << 1 << QByteArrayList{"Notes.txt"};
        QTest::newRow("the empty desktop") << 2 << QByteArrayList();
        QTest::newRow("one of the files") << 3 << QByteArrayList{"Trip 2.png"};
        QTest::newRow("a right click on one of the files") << 4 << QByteArrayList{"Trip 2.png"};
    }
    void theUserSelectsBeforeTheFolderShowsTheNames()
    {
        QFETCH(const int, action);
        QFETCH(const QByteArrayList, expected);
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        selectTrip(scene);
        scene.key(Qt::Key_F2);
        scene.type(u"Trip"_s);
        scene.key(Qt::Key_Return);
        tell(scene, kTrip, kNewTrip, idsOf(files, kTrip));
        IconScene::settle();
        QCOMPARE(scene.selected(), QByteArrayList());
        switch (action) {
        case 0:
            scene.press("Notes.txt");
            break;
        case 1:
            scene.press("Notes.txt", Qt::LeftButton, Qt::ControlModifier);
            break;
        case 2:
            scene.press(kEmpty);
            break;
        case 3:
            scene.press("Trip 2.png");
            break;
        default:
            scene.press("Trip 2.png", Qt::RightButton);
            QVERIFY(scene.value(u"menuOnIcons"_s).toBool());
        }
        QCOMPARE(scene.selected(), expected);
        showNames(files, kTrip, kNewTrip);
        QCOMPARE(scene.selected(), expected);
        QVERIFY(!scene.field());
    }

    // The same with the keys. The current icon is one of the files, so Return opens this one, and the Menu key
    // asks for no menu of another icon.
    void theKeysBeforeTheFolderShowsTheNames()
    {
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        selectTrip(scene);
        scene.key(Qt::Key_F2);
        scene.type(u"Trip"_s);
        scene.key(Qt::Key_Return);
        tell(scene, kTrip, kNewTrip, idsOf(files, kTrip));
        IconScene::settle();
        // Escape ends the field.
        scene.key(Qt::Key_Escape);
        QVERIFY(!scene.field());
        QVERIFY(scene.hasRing("Trip 1.png"));
        scene.key(Qt::Key_Menu);
        QCOMPARE(scene.value(u"menuCount"_s).toInt(), 1);
        QVERIFY(!scene.value(u"menuOnIcons"_s).toBool());
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"opened"_s).toList(), QVariantList{"Trip 1.png"_ba});
        showNames(files, kTrip, kNewTrip);
        QCOMPARE(scene.selected(), QByteArrayList{"Trip 1.png"});
        QVERIFY(scene.hasRing("Trip 1.png"));
    }

    // On another monitor, the user selects other icons. The field is not for those.
    void theSelectionChangesOnAnotherMonitor()
    {
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        const auto start = [&scene] {
            selectTrip(scene);
            scene.key(Qt::Key_F2);
            scene.type(u"Trip"_s);
            return scene.field() != nullptr;
        };
        // One icon less: the field follows.
        QVERIFY(start());
        scene.selection->toggle("Old town.png"_ba);
        IconScene::settle();
        QVERIFY(scene.field());
        QCOMPARE(accessibleNameOf(scene.field()), u"New name for 2 icons"_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"allNames"_s).toList(), (QVariantList{"Harbor.png"_ba, "Recordings"_ba}));
        QVERIFY(finish(scene, "Harbor.png", u"Trip.png"_s, u"no"_s));
        // Only the icon with the field: it is the rename of one file.
        scene.selection->toggle("Recordings"_ba);
        IconScene::settle();
        QCOMPARE(accessibleNameOf(scene.field()), u"Name"_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"allCount"_s).toInt(), 1);
        QCOMPARE(scene.value(u"renameFrom"_s).toByteArray(), "Harbor.png"_ba);
        QCOMPARE(scene.value(u"renameTo"_s).toString(), u"Trip.png"_s);
        QVERIFY(finish(scene, "Harbor.png", u"Trip.png"_s, u"no"_s));
        // One more.
        scene.selection->add("Notes.txt"_ba);
        IconScene::settle();
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), (QByteArrayList{"Harbor.png", "Notes.txt"}));

        // Other ones, without the icon of the field.
        for (const QVariantList& others : {QVariantList{"Notes.txt"_ba, "Recordings"_ba}, {"Old town.png"_ba}, {}}) {
            QVERIFY(start());
            scene.selection->select(others);
            IconScene::settle();
            QVERIFY(!scene.field());
            QCOMPARE(scene.selection->count(), others.size());
        }

        // While the app works, the field waits for the answer. The app then shows the error itself, and the keys that
        // come now are not for the icons.
        scene.first->setProperty("_calmTime", 60000);
        QVERIFY(start());
        scene.key(Qt::Key_Return);
        scene.selection->select({"Notes.txt"_ba});
        IconScene::settle();
        QVERIFY(!finish(scene, "Harbor.png", u"Trip.png"_s, u"no"_s));
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
        scene.key(Qt::Key_Delete);
        QVERIFY(isCalm(scene));
        QCOMPARE(scene.value(u"appKeys"_s).toList(), QVariantList());
        QCOMPARE(scene.value(u"allCount"_s).toInt(), 2);
        QCOMPARE(scene.warnings, QStringList());
    }

    // A file that goes away is not renamed. One that a program saved as a new file is, with its new id.
    void theFilesChangeDuringTheRename()
    {
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        selectTrip(scene);
        scene.key(Qt::Key_F2);
        scene.type(u"Trip"_s);
        const QString before = files.idOf("Old town.png");
        files.replace("Old town.png");
        files.remove("Recordings");
        IconScene::settle();
        QVERIFY(scene.field());
        QCOMPARE(accessibleNameOf(scene.field()), u"New name for 2 icons"_s);
        scene.key(Qt::Key_Return);
        const QByteArrayList names{"Harbor.png", "Old town.png"};
        QCOMPARE(scene.value(u"allNames"_s).toList(), QVariantList(names.begin(), names.end()));
        QCOMPARE(scene.value(u"allIds"_s).toStringList(), idsOf(files, names));
        QVERIFY(files.idOf("Old town.png") != before);
    }

    // Another file has the name of the icon with the field. The field was for the file before it.
    void theFileOfTheFieldIsReplaced_data()
    {
        QTest::addColumn<bool>("isSeveral");
        QTest::addColumn<bool>("isNewRow");
        QTest::newRow("one icon, the same row") << false << false;
        QTest::newRow("one icon, a new row") << false << true;
        QTest::newRow("several icons, the same row") << true << false;
        QTest::newRow("several icons, a new row") << true << true;
    }
    void theFileOfTheFieldIsReplaced()
    {
        QFETCH(const bool, isSeveral);
        QFETCH(const bool, isNewRow);
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        if (isSeveral) {
            selectTrip(scene);
        } else {
            scene.press("Harbor.png");
        }
        scene.key(Qt::Key_F2);
        scene.type(u"Trip"_s);
        // A change of the content keeps the field.
        files.change("Harbor.png", {.fileName = "Harbor.png", .modified = 5});
        IconScene::settle();
        QVERIFY(scene.field());
        if (isNewRow) {
            files.remove("Harbor.png");
            files.add({.fileName = "Harbor.png"});
        } else {
            files.replace("Harbor.png");
        }
        IconScene::settle();
        QVERIFY(!scene.field());
        QVERIFY(scene.hasRing("Harbor.png"));
        // The icon stays selected: it is the same name.
        QCOMPARE(scene.selected(), isSeveral ? kTrip : QByteArrayList{"Harbor.png"});
        QCOMPARE(scene.value(u"renameCount"_s).toInt() + scene.value(u"allCount"_s).toInt(), 0);
        QCOMPARE(scene.warnings, QStringList());
    }

    // The other icons stay selected, but the user still types the name.
    void theKeysAfterTheFieldOfSeveral_data()
    {
        QTest::addColumn<int>("change");
        QTest::newRow("the file goes") << 0;
        QTest::newRow("the file is replaced") << 1;
        QTest::newRow("another icon is selected") << 2;
    }
    void theKeysAfterTheFieldOfSeveral()
    {
        QFETCH(const int, change);
        for (const Qt::Key key : {Qt::Key_Delete, Qt::Key_Return}) {
            IconFilesModel files(tripFiles());
            const IconScene scene(&files);
            selectTrip(scene);
            scene.key(Qt::Key_F2);
            scene.type(u"Trip"_s);
            if (change == 0) {
                files.remove("Harbor.png");
            } else if (change == 1) {
                files.replace("Harbor.png");
            } else {
                scene.selection->add("Notes.txt"_ba);
            }
            IconScene::settle();
            QVERIFY(!scene.field());
            QCOMPARE(scene.selection->count(), change + 2);
            scene.key(key);
            QCOMPARE(whatTheKeysDid(scene), QString());
            QCOMPARE(scene.selection->count(), change + 2);
            QTRY_VERIFY(!isCalm(scene));
            scene.key(key);
            QVERIFY(whatTheKeysDid(scene) != QString());
        }
    }

    // The folder shows the rename of several files in two steps. The new name is another text than the typed one.
    void theRingComesBackAfterARenameOfSeveral()
    {
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        selectTrip(scene);
        scene.key(Qt::Key_F2);
        scene.type(u"Trip"_s);
        scene.key(Qt::Key_Return);
        const QStringList ids = idsOf(files, kTrip);
        for (const QByteArray& name : kTrip) {
            files.remove(name);
        }
        IconScene::settle();
        QVERIFY(!scene.field());
        tell(scene, kTrip, kNewTrip, ids);
        finish(scene, kTrip.first(), u"Trip.png"_s, {});
        IconScene::settle();
        scene.key(Qt::Key_Return);
        scene.key(Qt::Key_Delete);
        QCOMPARE(whatTheKeysDid(scene), u"allCount"_s); // the rename itself
        QVERIFY(isCalm(scene));
        for (int i = 0; i < kTrip.size(); ++i) {
            files.add({.fileName = kNewTrip[i], .id = ids[i]});
        }
        IconScene::settle();
        QCOMPARE(scene.selected(), kNewTrip);
        QVERIFY(scene.hasRing(kNewTrip.first()));
        QVERIFY(!isCalm(scene));
    }

    // One rename has one field. The app does not get F2 while it is open.
    void onlyOneFieldIsOpen()
    {
        IconFilesModel files({{"a"}, {"b"}, {"c"}});
        const IconScene scene(&files);
        scene.object->setProperty("secondWidth", 500);
        IconScene::settle();
        QVERIFY(scene.places->move({"b"_ba}, u"DP-2"_s, 0, 0));
        IconScene::settle();
        scene.press("a");
        scene.press("b", Qt::LeftButton, Qt::ControlModifier);
        scene.first->forceActiveFocus();
        scene.key(Qt::Key_F2);
        QVERIFY(scene.icon("a")->property("renaming").toBool());
        scene.hold(Qt::Key_F2);
        QCOMPARE(whatTheKeysDid(scene), QString());
        QVERIFY(scene.icon("a")->property("renaming").toBool());

        // F2 in the window of the other monitor. Its field takes the place of the first one.
        QKeyEvent press(QEvent::KeyPress, Qt::Key_F2, {});
        QCoreApplication::sendEvent(scene.second->findChild<QQuickItem*>(u"board"_s), &press);
        IconScene::settle();
        QVERIFY(scene.icon("b")->property("renaming").toBool());
        QVERIFY(!scene.icon("a")->property("renaming").toBool());
        QVERIFY(scene.field()->hasActiveFocus());
        // The icons of the first one get the keys when its window is active again.
        QVERIFY(scene.first->findChild<QQuickItem*>(u"board"_s)->hasFocus());
        QCOMPARE(scene.selected(), (QByteArrayList{"a", "b"}));
        QCOMPARE(scene.selection->current(), "b"_ba);
        scene.type(u"x"_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"allNames"_s).toList(), (QVariantList{"b"_ba, "a"_ba}));
        QCOMPARE(scene.value(u"allCount"_s).toInt(), 1);
        QCOMPARE(scene.warnings, QStringList());
    }

    // The app opens the field of another window while the user types in this one. The icons get the focus here, and the
    // keys are not for them.
    void theAppOpensTheOtherField()
    {
        IconFilesModel files({{"a"}, {"b"}});
        const IconScene scene(&files);
        scene.first->setProperty("_calmTime", 60000);
        scene.press("a");
        scene.key(Qt::Key_F2);
        scene.type(u"x"_s);
        scene.key(Qt::Key_Return);
        // The other view tells it. Its field has the focus of its own window.
        Q_EMIT scene.selection->renameStarted(scene.second);
        IconScene::settle();
        QVERIFY(!scene.field());
        QVERIFY(scene.first->hasActiveFocus());
        scene.key(Qt::Key_Return);
        scene.key(Qt::Key_Delete);
        QCOMPARE(whatTheKeysDid(scene), u"renameCount"_s); // the rename of the user
    }

    // A monitor goes away, and its icons are deleted before the delayed call about the window runs.
    void noCallReadsIconsThatAreGone()
    {
        IconFilesModel files({{"a"}, {"b"}});
        const IconScene scene(&files);
        // With no window, the view is not in an active one.
        scene.first->setParentItem(nullptr);
        QVERIFY(!scene.first->window());
        delete scene.first;
        IconScene::settle();
        // The scene itself also reads the view that is gone. Only the view counts here.
        QCOMPARE(scene.warnings.filter(u"DesktopIcons.qml"_s), QStringList());
    }

    // Another program took the new name before the folder showed it. The ring does not go to that file.
    void theRingDoesNotGoToAnotherFileWithTheName()
    {
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        scene.press("Harbor.png");
        scene.key(Qt::Key_F2);
        scene.type(u"x"_s);
        scene.key(Qt::Key_Return);
        scene.places->rename("Harbor.png"_ba, "x.png"_ba, files.idOf("Harbor.png"));
        QVERIFY(finish(scene, "Harbor.png", u"x.png"_s, {}));
        files.remove("Harbor.png");
        files.add({.fileName = "x.png", .id = u"another file"_s});
        IconScene::settle();
        QTRY_VERIFY(!isCalm(scene));
        QVERIFY(!scene.field());
        QVERIFY(!scene.hasRing("x.png"));
        scene.key(Qt::Key_Return);
        QCOMPARE(whatTheKeysDid(scene), u"renameCount"_s); // the rename itself
    }

    // The user selects the renamed icons before the folder shows them, and other files have the names then. Delete and
    // Return do not reach these.
    void aClickBeforeTheFolderShowsTheNames_data()
    {
        QTest::addColumn<int>("way");
        QTest::newRow("a click") << 0;
        QTest::newRow("Ctrl and a click") << 1;
        QTest::newRow("all icons") << 2;
        QTest::newRow("Home") << 3;
    }
    void aClickBeforeTheFolderShowsTheNames()
    {
        QFETCH(const int, way);
        IconFilesModel files(tripFiles());
        const IconScene scene(&files);
        selectTrip(scene);
        tell(scene, kTrip, kNewTrip, idsOf(files, kTrip));
        IconScene::settle();
        scene.press(kEmpty);
        if (way == 0) {
            scene.press("Trip 1.png");
        } else if (way == 1) {
            for (const QByteArray& name : kNewTrip) {
                scene.press(name, Qt::LeftButton, Qt::ControlModifier);
            }
        } else {
            scene.press("Trip 1.png");
            scene.key(way == 2 ? Qt::Key_A : Qt::Key_Home, way == 2 ? Qt::ControlModifier : Qt::NoModifier);
        }
        QVERIFY(scene.selection->count() > 0);
        for (int i = 0; i < kTrip.size(); ++i) {
            files.remove(kTrip[i]);
            files.add({.fileName = kNewTrip[i], .id = u"another file %1"_s.arg(i)});
        }
        IconScene::settle();
        for (const QByteArray& name : kNewTrip) {
            QVERIFY(!scene.selected().contains(name));
            QVERIFY(!scene.hasRing(name));
        }
        if (way != 2) { // or else the other icons stay selected
            scene.key(Qt::Key_Return);
            QCOMPARE(scene.value(u"openCount"_s).toInt(), 0);
        }
    }

    // The role `fileId` is not there. The app then gives no id to the places either.
    void aSourceWithNoIds()
    {
        IconFilesModel files(tripFiles());
        files.hasIds = false;
        const IconScene scene(&files);
        selectTrip(scene);
        scene.key(Qt::Key_F2);
        scene.type(u"Trip"_s);
        files.change("Harbor.png", {.fileName = "Harbor.png", .modified = 5});
        IconScene::settle();
        QVERIFY(scene.field());
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"allNames"_s).toList(), QVariantList(kTrip.begin(), kTrip.end()));
        QCOMPARE(scene.value(u"allIds"_s).toStringList(), (QStringList{QString(), QString(), QString()}));
        for (int i = 0; i < kTrip.size(); ++i) {
            scene.places->rename(kTrip[i], kNewTrip[i]);
        }
        QVERIFY(finish(scene, "Harbor.png", u"Trip.png"_s, {}));
        showNames(files, kTrip, kNewTrip);
        QCOMPARE(scene.selected(), kNewTrip);
        QCOMPARE(scene.warnings, QStringList());
    }

    // As in the menu. The app gets the key when the view cannot rename.
    void whatHasNoRenameOfSeveral()
    {
        for (const int kind : {IconKind::Trash, IconKind::AppLink}) {
            IconFilesModel files({{"a"}, {"b", kind}});
            const IconScene scene(&files);
            scene.press("a");
            scene.press("b", Qt::LeftButton, Qt::ControlModifier);
            scene.key(Qt::Key_F2);
            QVERIFY(!scene.field());
            QCOMPARE(scene.selected(), (QByteArrayList{"a", "b"}));
            QCOMPARE(scene.value(u"appKeys"_s).toList(), QVariantList{int(Qt::Key_F2)});
        }
    }

    // The icons of the monitor with the field come first, and then those of the others.
    void aRenameOnTwoMonitors()
    {
        IconFilesModel files({{"a"}, {"b"}, {"c"}, {"d"}, {"e"}});
        const IconScene scene(&files);
        scene.object->setProperty("secondWidth", 500);
        IconScene::settle();
        QVERIFY(scene.places->move({"b"_ba}, u"DP-2"_s, 0, 1));
        QVERIFY(scene.places->move({"a"_ba}, u"DP-2"_s, 1, 0));
        QVERIFY(scene.places->move({"d"_ba}, u"DP-1"_s, 0, 0));
        QVERIFY(scene.places->move({"c"_ba}, u"DP-1"_s, 1, 0));
        IconScene::settle();
        scene.press("c");
        for (const char* const name : {"a", "d", "b"}) {
            scene.press(name, Qt::LeftButton, Qt::ControlModifier);
        }
        // The last press gave the keys to the second monitor.
        scene.key(Qt::Key_F2);
        QVERIFY(scene.icon("b")->property("renaming").toBool());
        scene.type(u"x"_s);
        // Another place now. The file with the field stays the first one, because its name is in the field.
        QVERIFY(scene.places->move({"b"_ba}, u"DP-2"_s, 2, 2));
        IconScene::settle();
        QVERIFY(scene.field());
        scene.key(Qt::Key_Return);
        const QByteArrayList names{"b", "a", "d", "c"};
        QCOMPARE(scene.value(u"allNames"_s).toList(), QVariantList(names.begin(), names.end()));
        QCOMPARE(scene.value(u"allIds"_s).toStringList(), idsOf(files, names));
        scene.key(Qt::Key_Escape);

        // The first monitor has none of the selected icons. The app can ask the other view.
        scene.selection->select({"a"_ba, "b"_ba});
        scene.first->forceActiveFocus();
        scene.key(Qt::Key_F2);
        QVERIFY(!scene.field());
        QCOMPARE(scene.value(u"appKeys"_s).toList().last(), QVariant(int(Qt::Key_F2)));
        QVERIFY(!scene.value(u"first.renameSelected()"_s).toBool());
        QVERIFY(scene.value(u"second.renameSelected()"_s).toBool());
        IconScene::settle();
        QVERIFY(scene.icon("a")->property("renaming").toBool());
        QCOMPARE(scene.selected(), (QByteArrayList{"a", "b"}));
    }

    // The app gets the exact bytes, also of a name that is no text.
    void theBytesOfSeveralNames()
    {
        IconFilesModel files({{"a"}, {"b\xff"}});
        const IconScene scene(&files);
        scene.press("a");
        scene.key(Qt::Key_A, Qt::ControlModifier);
        scene.key(Qt::Key_F2);
        scene.type(u"x"_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"allNames"_s).toList(), (QVariantList{"a"_ba, "b\xff"_ba}));
    }

    // One key press asks for one action, also when the user holds the keys. The app does not get the key too.
    void theClipboardKeys()
    {
        IconFilesModel files({{"a"}, {"b\xff"}, {"c"}, {"server", IconKind::LocationLink}});
        const IconScene scene(&files);
        scene.press("b\xff");
        scene.press("a", Qt::LeftButton, Qt::ControlModifier);
        scene.object->setProperty("appKeys", QVariantList());
        scene.hold(Qt::Key_X, Qt::ControlModifier);
        scene.hold(Qt::Key_C, Qt::ControlModifier);
        scene.hold(Qt::Key_V, Qt::ControlModifier);
        const QVariantList names{"b\xff"_ba, "a"_ba};
        const QVariantList ids{files.idOf("b\xff"), files.idOf("a")};
        const QVariantList all = clips(scene);
        QCOMPARE(all.size(), 3);
        QCOMPARE(all[0].toList().first().toString(), u"cut"_s);
        QCOMPARE(all[0].toList()[1].toList(), names);
        QCOMPARE(all[0].toList()[2].toList(), ids);
        QCOMPARE(all[1].toList().first().toString(), u"copy"_s);
        QCOMPARE(all[1].toList()[1].toList(), names);
        QCOMPARE(all[2].toList().first().toString(), u"paste"_s);
        // The view changes nothing itself.
        QCOMPARE(scene.selected(), (QByteArrayList{"a", "b\xff"}));
        QCOMPARE(cutIcons(scene), QByteArrayList());
        QCOMPARE(lettersForTheApp(scene), QVariantList());
        QCOMPARE(scene.warnings, QStringList());
    }

    // Shift+Delete deletes in a file manager, and it is a cut for a text. Only the keys that the menu shows count.
    void otherKeysAreForTheApp_data()
    {
        QTest::addColumn<int>("key");
        QTest::addColumn<int>("modifiers");
        QTest::newRow("Shift+Delete") << int(Qt::Key_Delete) << int(Qt::ShiftModifier);
        QTest::newRow("Ctrl+Insert") << int(Qt::Key_Insert) << int(Qt::ControlModifier);
        QTest::newRow("Shift+Insert") << int(Qt::Key_Insert) << int(Qt::ShiftModifier);
        QTest::newRow("Ctrl+Shift+C") << int(Qt::Key_C) << int(Qt::ControlModifier | Qt::ShiftModifier);
        QTest::newRow("Ctrl+Alt+V") << int(Qt::Key_V) << int(Qt::ControlModifier | Qt::AltModifier);
        QTest::newRow("X") << int(Qt::Key_X) << 0;
    }
    void otherKeysAreForTheApp()
    {
        QFETCH(const int, key);
        QFETCH(const int, modifiers);
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Notes.txt");
        scene.key(Qt::Key(key), Qt::KeyboardModifiers(modifiers));
        QCOMPARE(clips(scene), QVariantList());
        QCOMPARE(lettersForTheApp(scene), QVariantList{key});
    }

    // As with Return and F2. A paste needs no icon.
    void theClipboardKeysWithNoSelection()
    {
        for (const Qt::Key key : {Qt::Key_X, Qt::Key_C}) {
            IconFilesModel files(sampleFiles());
            const IconScene scene(&files);
            scene.press(kEmpty);
            scene.key(key, Qt::ControlModifier);
            QCOMPARE(clips(scene), QVariantList());
            QCOMPARE(lettersForTheApp(scene), QVariantList());
            scene.key(Qt::Key_Home);
            scene.key(Qt::Key_Escape);
            QCOMPARE(scene.selected(), QByteArrayList());
            scene.key(key, Qt::ControlModifier);
            QCOMPARE(clips(scene).size(), 1);
            QCOMPARE(clips(scene)[0].toList()[1].toList(), QVariantList{"Projects"_ba});
            QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        }
        IconFilesModel files;
        const IconScene scene(&files);
        scene.press(kEmpty);
        scene.key(Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(clips(scene).size(), 1);
    }

    // The menu has no "Cut" and no "Copy" for these. The app does not get the key, because it must not do it either.
    void whatHasNoCutAndNoCopy_data()
    {
        QTest::addColumn<QByteArrayList>("names");
        QTest::newRow("the trash") << QByteArrayList{"Trash"};
        QTest::newRow("an app") << QByteArrayList{"browser.desktop"};
        QTest::newRow("a file and the trash") << QByteArrayList{"Notes.txt", "Trash"};
        QTest::newRow("a file and an app") << QByteArrayList{"Notes.txt", "browser.desktop"};
    }
    void whatHasNoCutAndNoCopy()
    {
        QFETCH(const QByteArrayList, names);
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press(kEmpty);
        scene.selection->select(QVariantList(names.begin(), names.end()));
        scene.key(Qt::Key_X, Qt::ControlModifier);
        scene.key(Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(scene.selection->count(), names.size());
        QCOMPARE(clips(scene), QVariantList());
        QCOMPARE(lettersForTheApp(scene), QVariantList());
    }

    // The keys work on the text of the field then.
    void theClipboardKeysDuringARename()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        QVERIFY(scene.field());
        // Never the clipboard of the user.
        QCOMPARE(QGuiApplication::platformName(), u"offscreen"_s);
        // The field selects the name without its extension.
        scene.key(Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(scene.field()->property("text").toString(), u"Notes.txt"_s);
        scene.key(Qt::Key_X, Qt::ControlModifier);
        QCOMPARE(scene.field()->property("text").toString(), u".txt"_s);
        scene.key(Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(scene.field()->property("text").toString(), u"Notes.txt"_s);
        scene.key(Qt::Key_A, Qt::ControlModifier);
        // The field takes no text while the app renames.
        scene.type(u"new"_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(scene.value(u"renameCount"_s).toInt(), 1);
        for (const Qt::Key key : {Qt::Key_C, Qt::Key_X, Qt::Key_V}) {
            scene.key(key, Qt::ControlModifier);
        }
        QVERIFY(scene.field());
        QCOMPARE(clips(scene), QVariantList());
        QCOMPARE(lettersForTheApp(scene), QVariantList());
    }

    // The view does not know if a paste is possible. It asks, and the app decides.
    void aPasteWhenNoIconsShow()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Notes.txt");
        scene.object->setProperty("problem", 1);
        IconScene::settle();
        for (const Qt::Key key : {Qt::Key_X, Qt::Key_C, Qt::Key_V}) {
            scene.key(key, Qt::ControlModifier);
        }
        QCOMPARE(clips(scene).size(), 1);
        QCOMPARE(clips(scene)[0].toList().first().toString(), u"paste"_s);
        QCOMPARE(lettersForTheApp(scene), QVariantList());
    }

    void theClipboardKeysTakeTheIconsOfAllMonitors()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.object->setProperty("secondWidth", 500);
        IconScene::settle();
        QVERIFY(scene.places->move({"Notes.txt"_ba}, u"DP-2"_s, 0, 0));
        IconScene::settle();
        scene.press("Notes.txt");
        scene.press("Projects", Qt::LeftButton, Qt::ControlModifier);
        scene.key(Qt::Key_X, Qt::ControlModifier);
        QCOMPARE(clips(scene).size(), 1);
        QCOMPARE(clips(scene)[0].toList()[1].toList(), (QVariantList{"Notes.txt"_ba, "Projects"_ba}));
        setCut(scene, {"Notes.txt", "Projects"}, idsOf(files, {"Notes.txt", "Projects"}));
        QCOMPARE(cutIcons(scene), (QByteArrayList{"Notes.txt", "Projects"}));
    }

    // The look is for the file that the user cut, and not for another one with its name.
    void theLookOfACutFile()
    {
        IconFilesModel files({{"a"}, {"b\xff"}, {"b\xfe"}, {"c"}, {.fileName = "link of c", .id = u"file 4"_s}});
        const IconScene scene(&files);
        QCOMPARE(files.idOf("c"), files.idOf("link of c"));
        setCut(scene, {"a", "b\xff", "c"}, idsOf(files, {"a", "b\xff", "c"}));
        QCOMPARE(cutIcons(scene), (QByteArrayList{"a", "b\xff", "c"}));
        // Two names of one file.
        setCut(scene, {"a", "b\xff", "c", "link of c"}, idsOf(files, {"a", "b\xff", "c", "link of c"}));
        QCOMPARE(cutIcons(scene), (QByteArrayList{"a", "b\xff", "c", "link of c"}));
        setCut(scene, {"a", "b\xff", "c"}, idsOf(files, {"a", "b\xff", "c"}));
        files.replace("a");
        IconScene::settle();
        QCOMPARE(cutIcons(scene), (QByteArrayList{"b\xff", "c"}));
        // The clipboard still has the old name, so a paste would not find the file.
        files.rename("c", "d");
        IconScene::settle();
        QCOMPARE(cutIcons(scene), QByteArrayList{"b\xff"});
        setCut(scene, {}, {});
        QCOMPARE(cutIcons(scene), QByteArrayList());
        QCOMPARE(scene.warnings, QStringList());
    }

    void theLookOfACutFileWithNoIds()
    {
        IconFilesModel files({{"a"}, {"b"}, {"c"}});
        files.hasIds = false;
        const IconScene scene(&files);
        setCut(scene, {"b"}, {QString()});
        QCOMPARE(cutIcons(scene), QByteArrayList{"b"});
        setCut(scene, {"a", "b"}, {QString(), QString()});
        QCOMPARE(cutIcons(scene), (QByteArrayList{"a", "b"}));
        // Two lists that do not belong together show nothing.
        setCut(scene, {"a", "b"}, {QString()});
        QCOMPARE(cutIcons(scene), QByteArrayList());
        QCOMPARE(scene.warnings, QStringList());
    }

    void aFileThatGoesDuringItsRename()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        QVERIFY(scene.field());
        files.remove("Notes.txt");
        IconScene::settle();
        QVERIFY(!scene.field());
        QCOMPARE(scene.selected(), QByteArrayList());
        QVERIFY(!finish(scene, "Notes.txt", u"z.txt"_s, {}));
        // The ring is on a neighbor, and the keys work.
        QCOMPARE(scene.ringCount(), 1);
        QTRY_VERIFY(!isCalm(scene));
        scene.key(Qt::Key_Home);
        QCOMPARE(scene.selected(), QByteArrayList{"Projects"});
        QCOMPARE(scene.warnings, QStringList());
    }

    void aFileThatGoesWhileItIsSelected()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.press("Projects");
        scene.key(Qt::Key_Down);
        scene.key(Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(scene.selected().size(), 2);
        files.remove("North coast.png");
        IconScene::settle();
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
        QCOMPARE(scene.ringCount(), 1);
        QVERIFY(scene.hasRing("Notes.txt") || scene.hasRing("browser.desktop"));
        // The pointer works without the ring, and a file that goes shows none.
        scene.press("Projects");
        files.remove("Projects");
        IconScene::settle();
        QCOMPARE(scene.ringCount(), 0);
        scene.key(Qt::Key_Down);
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
    }

    void twoMonitorsHaveOneSelection()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.object->setProperty("secondWidth", 500);
        IconScene::settle();
        QCOMPARE(scene.second->property("columns").toInt(), 4);
        QCOMPARE(IconScene::icons(scene.second).size(), 0);
        scene.press("Trash");
        QVERIFY(scene.places->move({"Trash"_ba}, u"DP-2"_s, 1, 1));
        IconScene::settle();
        QCOMPARE(IconScene::icons(scene.second).size(), 1);
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        scene.press("Notes.txt", Qt::LeftButton, Qt::ControlModifier);
        QCOMPARE(scene.selected(), (QByteArrayList{"Notes.txt", "Trash"}));
        scene.press("Trash");
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        // The keys stay on their monitor.
        scene.key(Qt::Key_Left);
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        QVERIFY(scene.icon("Notes.txt")->isVisible());
        scene.press("Projects");
        scene.key(Qt::Key_End);
        QCOMPARE(scene.selected(), QByteArrayList{"server.desktop"});
        scene.key(Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(scene.selected().size(), 6);

        // The monitor with the ring goes away with its rename.
        scene.press("Trash");
        scene.key(Qt::Key_F2);
        scene.press("Trash");
        scene.key(Qt::Key_Down);
        QVERIFY(scene.hasRing("Trash"));
        scene.object->setProperty("secondWidth", 0);
        IconScene::settle();
        QCOMPARE(IconScene::icons(scene.first).size(), 6);
        QCOMPARE(scene.selected(), QByteArrayList{"Trash"});
        QCOMPARE(scene.warnings, QStringList());
    }

    void theMenuIsAskedFor()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        const auto count = [&scene] {
            return scene.value(u"menuCount"_s).toInt();
        };
        scene.press(kEmpty, Qt::RightButton);
        QCOMPARE(count(), 1);
        QVERIFY(!scene.value(u"menuOnIcons"_s).toBool());
        QCOMPARE(scene.value(u"menuAt"_s).toPointF(), QPointF(kEmpty));

        scene.press("Notes.txt", Qt::RightButton);
        QCOMPARE(count(), 2);
        QVERIFY(scene.value(u"menuOnIcons"_s).toBool());
        QCOMPARE(scene.selected(), QByteArrayList{"Notes.txt"});
        QCOMPARE(scene.value(u"menuAt"_s).toPointF().toPoint(), IconScene::centerOf(scene.icon("Notes.txt")));
        // A selected icon keeps the others.
        scene.press("Projects", Qt::LeftButton, Qt::ControlModifier);
        scene.press("Notes.txt", Qt::RightButton);
        QCOMPARE(scene.selected().size(), 2);

        scene.key(Qt::Key_Menu);
        QCOMPARE(count(), 4);
        QCOMPARE(scene.value(u"menuAt"_s).toPointF().toPoint(), IconScene::centerOf(scene.icon("Notes.txt")));
        scene.key(Qt::Key_Escape);
        scene.key(Qt::Key_F10, Qt::ShiftModifier);
        QCOMPARE(count(), 5);
        QVERIFY(!scene.value(u"menuOnIcons"_s).toBool());
        QCOMPARE(scene.value(u"menuAt"_s).toPointF(), QPointF(16, 16));
        scene.key(Qt::Key_F10);
        QCOMPARE(count(), 5);
    }

    /// Only a folder that does not exist can be made.
    void theMessageOfEachProblem_data()
    {
        QTest::addColumn<int>("problem");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("hasButton");
        QTest::newRow("missing") << 1 << u"The desktop folder does not exist."_s << true;
        QTest::newRow("unreadable") << 2 << u"You do not have permission to read the desktop folder."_s << false;
        QTest::newRow("not a folder") << 3 << u"A file has the name of the desktop folder."_s << false;
    }
    void theMessageOfEachProblem()
    {
        QFETCH(int, problem);
        QFETCH(QString, text);
        QFETCH(bool, hasButton);
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        scene.object->setProperty("problem", problem);
        IconScene::settle();
        QQuickItem* const message = IconScene::part(scene.first, u"problem"_s);
        QVERIFY(message->isVisible());
        QCOMPARE(IconScene::icons(scene.first).size(), 0);
        QStringList texts;
        QList<QQuickItem*> items{message};
        while (!items.isEmpty()) {
            const QQuickItem* const item = items.takeFirst();
            if (item->isVisible()) {
                texts.append(item->property("text").toString());
                items.append(item->childItems());
            }
        }
        QVERIFY2(texts.contains(text), qPrintable(texts.join(u'|')));
        QCOMPARE(texts.contains(u"Create the folder"_s), hasButton);
        scene.other->forceActiveFocus();
        scene.key(Qt::Key_Tab);
        scene.key(Qt::Key_Space);
        QCOMPARE(scene.value(u"folderCount"_s).toInt(), hasButton ? 1 : 0);
        QCOMPARE(scene.warnings, QStringList());
    }

    void aProblemTakesThePlaceOfTheIcons()
    {
        IconFilesModel files(sampleFiles());
        const IconScene scene(&files);
        QQuickItem* const message = IconScene::part(scene.first, u"problem"_s);
        QVERIFY(!message->isVisible());
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        scene.object->setProperty("problem", 1);
        IconScene::settle();
        QVERIFY(message->isVisible());
        QCOMPARE(IconScene::icons(scene.first).size(), 0);
        QCOMPARE(scene.selected(), QByteArrayList());
        QVERIFY(!scene.field());
        // The message is not the empty desktop, and the ground still has its menu.
        scene.press(QPoint(30, 36), Qt::RightButton);
        QCOMPARE(scene.value(u"menuCount"_s).toInt(), 0);
        scene.press(kEmpty, Qt::RightButton);
        QCOMPARE(scene.value(u"menuCount"_s).toInt(), 1);
        // The keys reach the button.
        scene.other->forceActiveFocus();
        scene.key(Qt::Key_Tab);
        scene.key(Qt::Key_Space);
        QCOMPARE(scene.value(u"folderCount"_s).toInt(), 1);

        scene.object->setProperty("problem", 2);
        IconScene::settle();
        QVERIFY(message->isVisible());
        scene.object->setProperty("problem", 0);
        IconScene::settle();
        QCOMPARE(IconScene::icons(scene.first).size(), 6);
        scene.object->setProperty("shown", false);
        IconScene::settle();
        QCOMPARE(IconScene::icons(scene.first).size(), 0);
        QVERIFY(!message->isVisible());
        QCOMPARE(scene.warnings, QStringList());
    }

    void aPictureHasAPreview()
    {
        const TestHome home;
        const QString path = home.path(u"50% #1? ü.png"_s);
        QImage picture(1200, 900, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(path));
        const QString broken = home.path(u"broken.png"_s);
        QFile file(broken);
        QVERIFY(file.open(QIODevice::WriteOnly));
        IconFilesModel files({
            {.fileName = "good.png", .kind = IconKind::Picture, .path = path},
            {.fileName = "broken.png", .kind = IconKind::Picture, .path = broken},
            {.fileName = "text.png", .path = path},
            {.fileName = "no path.png", .kind = IconKind::Picture},
        });
        const IconScene scene(&files);
        // Each icon is there before its picture.
        QQuickItem* const preview = IconScene::part(scene.icon("good.png"), u"preview"_s);
        QVERIFY(preview);
        QCOMPARE(glyph(scene, "good.png")->isVisible(), !preview->property("ready").toBool());
        QTRY_VERIFY(preview->property("ready").toBool());
        QTRY_VERIFY(!glyph(scene, "good.png")->isVisible());
        QCOMPARE(preview->size(), QSizeF(64, 48));
        const QQuickItem* const image = imageIn(preview);
        QVERIFY(image);
        QCOMPARE(QSizeF(image->implicitWidth(), image->implicitHeight()), QSizeF(128, 96));
        QVERIFY(image->property("asynchronous").toBool());
        // The image that loads is no part of the interface.
        QAccessible::setActive(true);
        QCOMPARE(QAccessible::queryAccessibleInterface(scene.icon("good.png"))->childCount(), 0);
        QAccessible::setActive(false);
        const QList<QQuickItem*> parts = preview->childItems();
        QVERIFY(std::ranges::none_of(parts, &QQuickItem::activeFocusOnTab));

        QTRY_COMPARE(scene.warnings.filter(u"broken.png"_s).size(), 1);
        QVERIFY(!IconScene::part(scene.icon("broken.png"), u"preview"_s)->property("ready").toBool());
        QVERIFY(glyph(scene, "broken.png")->isVisible());
        QVERIFY(!IconScene::part(scene.icon("text.png"), u"preview"_s));
        QVERIFY(!IconScene::part(scene.icon("no path.png"), u"preview"_s));

        // A new content has a new time.
        picture = QImage(90, 90, QImage::Format_RGB32);
        QVERIFY(picture.save(path));
        files.change("good.png", {.fileName = "good.png", .kind = IconKind::Picture, .path = path, .modified = 1.8e18});
        QTRY_COMPARE(imageIn(preview)->implicitHeight(), 128.0);

        scene.object->setProperty("previews", false);
        IconScene::settle();
        QVERIFY(!IconScene::part(scene.icon("good.png"), u"preview"_s));
        QVERIFY(glyph(scene, "good.png")->isVisible());
    }

    void anAppHasItsIcon()
    {
        const TestHome home;
        const QString path = home.path(u"icon.png"_s);
        QImage picture(64, 64, QImage::Format_ARGB32);
        picture.fill(Qt::green);
        QVERIFY(picture.save(path));
        IconFilesModel files({
            {.fileName = "good", .kind = IconKind::AppLink, .icon = path, .mayLaunch = true},
            {.fileName = "unknown", .kind = IconKind::AppLink, .icon = u"no-such-icon-at-all"_s, .mayLaunch = true},
            {.fileName = "url", .kind = IconKind::AppLink, .icon = u"file://"_s + path, .mayLaunch = true},
            {.fileName = "text", .kind = IconKind::File, .icon = path},
        });
        const IconScene scene(&files);
        QVERIFY(!glyph(scene, "good")->isVisible());
        QVERIFY(glyph(scene, "unknown")->isVisible());
        QVERIFY(glyph(scene, "url")->isVisible());
        QVERIFY(glyph(scene, "text")->isVisible());
        QVERIFY(!IconScene::part(scene.icon("good"), u"mark"_s));
    }

    void aScreenReaderHearsTheIcons()
    {
        QAccessible::setActive(true);
        const auto off = qScopeGuard([] {
            QAccessible::setActive(false);
        });
        IconFilesModel files(sampleFiles());
        files.add({.fileName = "old.desktop", .kind = IconKind::AppLink, .isSymlink = true, .label = u"old.desktop"_s});
        files.add({.fileName = "old-layouts.zip", .kind = IconKind::Archive, .label = u"old-layouts.zip"_s});
        const IconScene scene(&files);
        const auto reads = [&scene](const QByteArray& name) {
            return QAccessible::queryAccessibleInterface(scene.icon(name));
        };
        QAccessibleInterface* const folder = reads("Projects");
        QVERIFY(folder);
        QCOMPARE(folder->role(), QAccessible::ListItem);
        QCOMPARE(folder->text(QAccessible::Name), u"Projects"_s);
        QCOMPARE(folder->text(QAccessible::Description), u"Folder"_s);
        QCOMPARE(reads("Notes.txt")->text(QAccessible::Description), QString());
        QCOMPARE(reads("browser.desktop")->text(QAccessible::Name), u"Browser"_s);
        QCOMPARE(reads("server.desktop")->text(QAccessible::Description), u"Link to a location"_s);
        QCOMPARE(reads("old-layouts.zip")->text(QAccessible::Description), u"Archive"_s);
        QCOMPARE(reads("old.desktop")->text(QAccessible::Description), u"App, Link, Launching not allowed"_s);
        QVERIFY(folder->state().selectable);
        QVERIFY(!folder->state().selected);
        // The name is there once.
        QCOMPARE(folder->childCount(), 0);
        QCOMPARE(folder->parent()->role(), QAccessible::List);
        QCOMPARE(folder->parent()->text(QAccessible::Name), u"Desktop"_s);
        scene.press(kEmpty);
        scene.key(Qt::Key_Home);
        QVERIFY(folder->state().selected);
        QVERIFY(folder->state().focused);
        scene.key(Qt::Key_F2);
        QAccessibleInterface* const field = QAccessible::queryAccessibleInterface(scene.field());
        QCOMPARE(field->role(), QAccessible::EditableText);
        QCOMPARE(field->text(QAccessible::Name), u"Name"_s);
        scene.type(u"/"_s);
        scene.key(Qt::Key_Return);
        QCOMPARE(field->text(QAccessible::Description), u"A name cannot contain /"_s);
        scene.key(Qt::Key_Escape);
        folder->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
        QCOMPARE(scene.value(u"opened"_s).toList(), QVariantList{"Projects"_ba});
    }

    // The text of a name goes from right to left. The places and the keys stay.
    void namesFromRightToLeft()
    {
        const QByteArray name = u"تقرير الاجتماع الأسبوعي عن سطح المكتب.txt"_s.toUtf8();
        const QByteArray evil = u"evil\u202Egnp.exe"_s.toUtf8();
        IconFilesModel files({
            {.fileName = name},
            {.fileName = evil, .label = u"evil\uFFFDgnp.exe"_s},
        });
        const IconScene scene(&files);
        const QQuickItem* const label = IconScene::part(scene.icon(name), u"label"_s);
        QCOMPARE(label->property("lineCount").toInt(), 2);
        QCOMPARE(label->property("horizontalAlignment").toInt(), int(Qt::AlignHCenter));
        QVERIFY(label->property("contentWidth").toDouble() <= label->width() + 1);
        QCOMPARE(IconScene::part(scene.icon(evil), u"label"_s)->property("text").toString(), u"evil\uFFFDgnp.exe"_s);
        scene.press(name);
        scene.key(Qt::Key_F2);
        QCOMPARE(scene.field()->property("selectedText").toString().toUtf8() + ".txt", name);
        scene.key(Qt::Key_Escape);
        scene.key(Qt::Key_Down);
        QCOMPARE(scene.selected(), QByteArrayList{evil});
    }

    // The full name of a selected icon takes the pointer, also below its cell.
    void aLongNameShowsInFull()
    {
        IconFilesModel files({
            {.fileName = "Minutes of the design review about the desktop, second draft.txt"},
            {.fileName = "below"},
        });
        const IconScene scene(&files);
        QQuickItem* const icon = scene.icon("Minutes of the design review about the desktop, second draft.txt");
        const QQuickItem* const label = IconScene::part(icon, u"label"_s);
        QVERIFY(label->property("truncated").toBool());
        scene.press(IconScene::centerOf(icon));
        QVERIFY(!label->property("truncated").toBool());
        QVERIFY(icon->height() > icon->implicitHeight());
        scene.press(QPoint(64, int(16 + icon->height()) - 4));
        QCOMPARE(scene.selection->count(), 1);
        QVERIFY(icon->property("selected").toBool());
        // The place of the menu does not depend on the length of the name.
        scene.key(Qt::Key_Menu);
        QCOMPARE(scene.value(u"menuAt"_s).toPointF(), QPointF(64, 16 + 53));
    }

    // A folder with many files makes only the icons that have a place.
    void manyFiles()
    {
        std::vector<IconFile> many;
        for (int i = 0; i < 5000; ++i) {
            many.push_back({.fileName = "file " + QByteArray::number(i) + ".txt"});
        }
        IconFilesModel files(many);
        const IconScene scene(&files);
        QCOMPARE(IconScene::icons(scene.first).size(), 16);
        QCOMPARE(scene.places->restCount(), 4984);

        scene.window->resize(3840, 2160);
        scene.object->setProperty("size", 0);
        scene.object->setProperty("firstWidth", 3840);
        IconScene::settle();
        const int count = int(IconScene::icons(scene.first).size());
        QVERIFY(count > 900);
        // The work is counted and not timed, so that a slow machine passes.
        QSignalSpy changes(scene.selection, &IconSelection::changed);
        scene.press("file 0.txt");
        changes.clear();
        files.reads = 0;
        scene.key(Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(scene.selection->count(), count);
        QCOMPARE(changes.count(), 1);
        for (int i = 0; i < 20; ++i) {
            scene.key(Qt::Key_Down);
        }
        QVERIFY(changes.count() <= 1 + 20 * 2);
        // The selection and the keys read no file.
        QCOMPARE(files.reads, 0);
        // Each icon finds itself in the cut files. The time is only for the reader, a slow machine must pass.
        scene.key(Qt::Key_A, Qt::ControlModifier);
        QElapsedTimer time;
        time.start();
        scene.key(Qt::Key_X, Qt::ControlModifier);
        const QVariantList cut = clips(scene)[0].toList();
        QCOMPARE(cut[1].toList().size(), count);
        scene.object->setProperty("cutIds", cut[2].toStringList());
        scene.object->setProperty("cutNames", cut[1]);
        IconScene::settle();
        QCOMPARE(cutIcons(scene).size(), count);
        std::fprintf(stderr, "a cut of %d icons took %lld ms\n", count, static_cast<long long>(time.elapsed()));
        setCut(scene, {}, {});
        files.reads = 0;
        files.remove("file 7.txt");
        IconScene::settle();
        QCOMPARE(IconScene::icons(scene.first).size(), count);
        std::fprintf(stderr, "%d icons, %d reads after one file went away\n", count, files.reads);
        QVERIFY(files.reads < 5000 + count);
    }

private:
    static QString errorOf(const IconScene& scene)
    {
        const QQuickItem* const field = scene.field();
        return field ? field->property("errorText").toString() : u"no field"_s;
    }

    static bool startThatLosesItsFile(const IconScene& scene, IconFilesModel& files)
    {
        scene.press("Notes.txt");
        scene.key(Qt::Key_F2);
        const bool wasOpen = scene.field() != nullptr;
        scene.type(u"new"_s);
        files.remove("Notes.txt");
        IconScene::settle();
        return wasOpen && !scene.field();
    }

    /// The icons take no keys yet, because the field ended on its own.
    static bool isCalm(const IconScene& scene)
    {
        return scene.value(u"first._isCalm"_s).toBool();
    }

    /// Empty when no key came to the app and none opened an icon or a menu.
    static QString whatTheKeysDid(const IconScene& scene)
    {
        QStringList done;
        const QVariantList keys = scene.value(u"appKeys"_s).toList();
        for (const QVariant& key : keys) {
            done.append(QKeySequence(key.toInt()).toString());
        }
        for (const QString& count :
             {u"openCount"_s, u"menuCount"_s, u"shortcutCount"_s, u"renameCount"_s, u"allCount"_s}) {
            if (scene.value(count).toInt() != 0) {
                done.append(count);
            }
        }
        if (!clips(scene).isEmpty()) {
            done.append(u"clips"_s);
        }
        return done.join(u' ');
    }

    /// What the views asked for the clipboard. Each one is "cut", "copy" or "paste", and then the names and the ids.
    static QVariantList clips(const IconScene& scene)
    {
        return scene.value(u"clips"_s).toList();
    }

    /// The keys that came to the app, without those that only change others.
    static QVariantList lettersForTheApp(const IconScene& scene)
    {
        QVariantList keys = scene.value(u"appKeys"_s).toList();
        keys.removeIf([](const QVariant& key) {
            return key.toInt() == Qt::Key_Control || key.toInt() == Qt::Key_Shift || key.toInt() == Qt::Key_Alt;
        });
        return keys;
    }

    /// The icons with the look of a cut file.
    static QByteArrayList cutIcons(const IconScene& scene)
    {
        QByteArrayList names;
        for (QQuickItem* const view : {scene.first, scene.second}) {
            const QList<QQuickItem*> icons = IconScene::icons(view);
            for (const QQuickItem* const icon : icons) {
                if (icon->property("cut").toBool()) {
                    names.append(IconScene::nameOf(icon));
                }
            }
        }
        return sorted(names);
    }

    static void setCut(const IconScene& scene, const QByteArrayList& names, const QStringList& ids)
    {
        scene.object->setProperty("cutIds", ids);
        scene.object->setProperty("cutNames", QVariantList(names.begin(), names.end()));
        IconScene::settle();
    }

    /// The approved example: three icons of five, and the new names.
    static std::vector<IconFile> tripFiles()
    {
        return {{"Harbor.png"},
                {"Old town.png"},
                {"Recordings", IconKind::Folder},
                {"Notes.txt"},
                {"Trash", IconKind::Trash}};
    }
    static inline const QByteArrayList kTrip{"Harbor.png", "Old town.png", "Recordings"};
    static inline const QByteArrayList kNewTrip{"Trip 1.png", "Trip 2.png", "Trip 3"};

    /// Not in the order of the desktop.
    static void selectTrip(const IconScene& scene)
    {
        scene.press("Recordings");
        scene.press("Harbor.png", Qt::LeftButton, Qt::ControlModifier);
        scene.press("Old town.png", Qt::LeftButton, Qt::ControlModifier);
    }

    static QStringList idsOf(const IconFilesModel& files, const QByteArrayList& names)
    {
        QStringList ids;
        for (const QByteArray& name : names) {
            ids.append(files.idOf(name));
        }
        return ids;
    }

    /// The app tells the pairs of the result.
    static void tell(const IconScene& scene, const QByteArrayList& from, const QByteArrayList& to,
                     const QStringList& ids)
    {
        for (int i = 0; i < from.size(); ++i) {
            scene.places->rename(from[i], to[i], ids[i]);
        }
    }

    /// The folder shows the new names.
    static void showNames(IconFilesModel& files, const QByteArrayList& from, const QByteArrayList& to)
    {
        for (int i = 0; i < from.size(); ++i) {
            files.rename(from[i], to[i]);
        }
        IconScene::settle();
    }

    static std::map<QByteArray, QPointF> cellsOf(const IconScene& scene)
    {
        std::map<QByteArray, QPointF> cells;
        const QList<QQuickItem*> icons = IconScene::icons(scene.first);
        for (const QQuickItem* const icon : icons) {
            cells[IconScene::nameOf(icon)] = cellOf(icon);
        }
        return cells;
    }

    static QByteArrayList sorted(QByteArrayList names)
    {
        std::ranges::sort(names);
        return names;
    }

    static QString accessibleNameOf(QQuickItem* item)
    {
        return QAccessible::queryAccessibleInterface(item)->text(QAccessible::Name);
    }

    static bool finish(const IconScene& scene, const QByteArray& name, const QString& newName, const QString& error)
    {
        bool isThere = false;
        QMetaObject::invokeMethod(scene.first, "finishRename", Q_RETURN_ARG(bool, isThere), Q_ARG(QVariant, name),
                                  Q_ARG(QString, newName), Q_ARG(QString, error));
        IconScene::settle();
        return isThere;
    }

    /// The part of the field that opens its menu.
    static QObject* menuOf(const QQuickItem* field)
    {
        const QList<QQuickItem*> children = field->childItems();
        for (QQuickItem* const child : children) {
            if (child->property("editor").isValid()) {
                return child;
            }
        }
        return nullptr;
    }

    static QQuickItem* glyph(const IconScene& scene, const QByteArray& name)
    {
        return IconScene::part(scene.icon(name), u"glyph"_s);
    }

    static QQuickItem* imageIn(QQuickItem* item)
    {
        const QList<QQuickItem*> children = item->childItems();
        for (QQuickItem* const child : children) {
            if (child->inherits("QQuickImage")) {
                return child;
            }
        }
        return nullptr;
    }
};

int main(int argc, char** argv)
{
    const TestHome home;
    QGuiApplication app(argc, argv);
    TestDesktopIcons test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_desktopicons.moc"
