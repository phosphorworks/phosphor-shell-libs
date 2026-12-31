// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// What a release of dragged icons does, for each target and each key.

#include "dropplan.h"

#include <QTest>

using namespace PhosphorShellDesktop;

namespace {

enum Fact {
    Itself = 1 << 0,
    TrashInside = 1 << 1,
    AppInside = 1 << 2,
    NoFiles = 1 << 3,
    OtherDisk = 1 << 4,
    Locked = 1 << 5,
    /// The trash or an app, with no file.
    Alone = 1 << 6,
    AllFacts = 1 << 7,
};

DropAction::Action plan(DropTarget target, int facts, Qt::KeyboardModifiers modifiers)
{
    return planIconDrop({.target = target,
                         .isOntoItself = (facts & Itself) != 0,
                         .hasTrash = (facts & TrashInside) != 0,
                         .hasAppLink = (facts & AppInside) != 0,
                         .hasFile = (facts & Alone) == 0,
                         .acceptsFiles = (facts & NoFiles) == 0,
                         .isSameDisk = (facts & OtherDisk) == 0,
                         .isLocked = (facts & Locked) != 0,
                         .modifiers = modifiers});
}

} // namespace

class TestDropPlan : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void eachCase_data()
    {
        using enum DropAction::Action;
        using enum DropTarget;
        QTest::addColumn<DropTarget>("target");
        QTest::addColumn<int>("facts");
        QTest::addColumn<DropAction::Action>("none");
        QTest::addColumn<DropAction::Action>("shift");
        QTest::addColumn<DropAction::Action>("ctrl");

        const auto row = [](const char* name, DropTarget target, int facts, DropAction::Action none,
                            DropAction::Action shift, DropAction::Action ctrl) {
            QTest::newRow(name) << target << facts << none << shift << ctrl;
        };
        row("the desktop", Desktop, 0, Place, Place, CopyToDesktop);
        row("the locked desktop", Desktop, Locked, Refuse, Refuse, CopyToDesktop);
        row("the trash to the desktop", Desktop, TrashInside | Alone, Place, Place, Refuse);
        row("an app to the desktop", Desktop, AppInside | Alone, Place, Place, Refuse);
        row("a file and an app to the desktop", Desktop, AppInside, Place, Place, Refuse);
        row("a folder", Folder, 0, MoveToFolder, MoveToFolder, CopyToFolder);
        row("a folder on another disk", Folder, OtherDisk, CopyToFolder, MoveToFolder, CopyToFolder);
        // The lock is for the places. A file can still go into a folder and to the trash.
        row("a folder on the locked desktop", Folder, Locked, MoveToFolder, MoveToFolder, CopyToFolder);
        row("a folder onto itself", Folder, Itself, Place, Place, CopyToDesktop);
        row("a locked folder onto itself", Folder, Itself | Locked, Refuse, Refuse, CopyToDesktop);
        row("the trash onto a folder", Folder, TrashInside | Alone, Place, Place, Refuse);
        row("an app onto a folder", Folder, AppInside | Alone, Place, Place, Refuse);
        row("an app onto a folder of the locked desktop", Folder, AppInside | Alone | Locked, Refuse, Refuse, Refuse);
        // Nothing is done halfway.
        row("a file and the trash onto a folder", Folder, TrashInside, Refuse, Refuse, Refuse);
        row("a file and an app onto a folder", Folder, AppInside, Refuse, Refuse, Refuse);
        row("the trash", Trash, 0, MoveToTrash, MoveToTrash, Refuse);
        row("the trash on the locked desktop", Trash, Locked, MoveToTrash, MoveToTrash, Refuse);
        row("an app onto the trash", Trash, AppInside | Alone, RemoveLinks, RemoveLinks, Refuse);
        row("a file and an app onto the trash", Trash, AppInside, MoveToTrash, MoveToTrash, Refuse);
        // Its own cell. Between the cells, a short way is a new place too.
        row("the trash onto itself", Trash, Itself | TrashInside | Alone, Place, Place, Refuse);
        row("the trash and a file onto the trash", Trash, Itself | TrashInside, Place, Place, Refuse);
        row("the desktop, and the app takes no files", Desktop, NoFiles, Place, Place, Refuse);
        row("a folder, and the app takes no files", Folder, NoFiles, Place, Place, Refuse);
        row("the trash, and the app takes no files", Trash, NoFiles, Place, Place, Refuse);
    }
    void eachCase()
    {
        QFETCH(const DropTarget, target);
        QFETCH(const int, facts);
        QTEST(plan(target, facts, Qt::NoModifier), "none");
        QTEST(plan(target, facts, Qt::ShiftModifier), "shift");
        QTEST(plan(target, facts, Qt::ControlModifier), "ctrl");
        // Links are no part of this. Ctrl never moves a file.
        QTEST(plan(target, facts, Qt::ControlModifier | Qt::ShiftModifier), "ctrl");
    }

    // Files from another program: each state, against the rules as text.
    void filesFromAnotherProgram()
    {
        for (const DropTarget target : {DropTarget::Desktop, DropTarget::Folder, DropTarget::Trash}) {
            for (int facts = 0; facts < 32; ++facts) {
                for (const Qt::KeyboardModifiers keys :
                     {Qt::KeyboardModifiers{}, Qt::KeyboardModifiers{Qt::ShiftModifier},
                      Qt::KeyboardModifiers{Qt::ControlModifier}, Qt::ControlModifier | Qt::ShiftModifier}) {
                    const FileDragState state{.target = target,
                                              .acceptsFiles = (facts & 1) != 0,
                                              .allowsCopy = (facts & 2) != 0,
                                              .allowsMove = (facts & 4) != 0,
                                              .hasLineEnd = (facts & 8) != 0,
                                              .isOntoItself = (facts & 16) != 0,
                                              .modifiers = keys};
                    const DropAction::Action action = planFileDrop(state);
                    const bool isInto = target == DropTarget::Folder;
                    const bool isTaken = state.acceptsFiles && state.allowsCopy
                        && (target == DropTarget::Desktop || (isInto && !state.isOntoItself));
                    const bool isMove = keys == Qt::ShiftModifier && state.allowsMove && state.hasLineEnd;
                    QCOMPARE(action,
                             !isTaken     ? DropAction::Refuse
                                 : isMove ? (isInto ? DropAction::MoveToFolder : DropAction::MoveToDesktop)
                                          : (isInto ? DropAction::CopyToFolder : DropAction::CopyToDesktop));
                }
            }
        }
    }

    // What must hold for each state, so that a new rule cannot lose a file.
    void theSafeRules()
    {
        for (const DropTarget target : {DropTarget::Desktop, DropTarget::Folder, DropTarget::Trash}) {
            for (int facts = 0; facts < AllFacts; ++facts) {
                for (const Qt::KeyboardModifiers keys :
                     {Qt::KeyboardModifiers{}, Qt::KeyboardModifiers{Qt::ShiftModifier},
                      Qt::KeyboardModifiers{Qt::ControlModifier}, Qt::ControlModifier | Qt::ShiftModifier}) {
                    const DropAction::Action action = plan(target, facts, keys);
                    const bool moves = action == DropAction::MoveToFolder || action == DropAction::MoveToTrash
                        || action == DropAction::RemoveLinks;
                    QVERIFY(action != DropAction::MoveToDesktop);
                    const bool copies = action == DropAction::CopyToFolder || action == DropAction::CopyToDesktop;
                    QVERIFY(!moves || !(keys & Qt::ControlModifier));
                    QVERIFY(!(moves || copies) || (facts & (TrashInside | NoFiles)) == 0);
                    // An app goes only to the trash.
                    QVERIFY(!(copies || action == DropAction::MoveToFolder) || (facts & (AppInside | Alone)) == 0);
                    QVERIFY(action != DropAction::RemoveLinks || (facts & Alone) != 0);
                    QVERIFY(!(moves || action == DropAction::CopyToFolder) || (facts & Itself) == 0);
                    QVERIFY(action != DropAction::Place || (facts & Locked) == 0);
                    QVERIFY((action != DropAction::MoveToTrash && action != DropAction::RemoveLinks)
                            || target == DropTarget::Trash);
                    QVERIFY(action != DropAction::MoveToFolder || target == DropTarget::Folder);
                    // Files leave the disk only with Shift.
                    QVERIFY(action != DropAction::MoveToFolder || (facts & OtherDisk) == 0
                            || (keys & Qt::ShiftModifier) != 0);
                }
            }
        }
    }
};

QTEST_GUILESS_MAIN(TestDropPlan)
#include "test_dropplan.moc"
