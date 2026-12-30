// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "iconfiles.h"
#include "iconscene.h"
#include "testhome.h"

#include <QAccessible>
#include <QElapsedTimer>
#include <QImage>
#include <QSignalSpy>
#include <QTest>

#include <cstdio>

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

        // A drag that starts on an icon is no frame.
        scene.press(kEmpty);
        scene.drag(IconScene::centerOf(scene.icon("Projects")), {300, 300});
        QVERIFY(!frame->isVisible());
        scene.release({300, 300});
        QCOMPARE(scene.selected(), QByteArrayList());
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
            // In one step, the name stays and the field too. Return is then the end of the rename.
            QCOMPARE(scene.field() != nullptr, isOneStep);
            scene.key(key);
            QCOMPARE(whatTheKeysDid(scene), isOneStep && key == Qt::Key_Return ? u"renameCount"_s : QString());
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

        const QQuickItem* const failed = imageIn(IconScene::part(scene.icon("broken.png"), u"preview"_s));
        QTRY_COMPARE(failed->property("status").toInt(), 3); // Image.Error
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
        for (const QString& count : {u"openCount"_s, u"menuCount"_s, u"shortcutCount"_s, u"renameCount"_s}) {
            if (scene.value(count).toInt() != 0) {
                done.append(count);
            }
        }
        return done.join(u' ');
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
