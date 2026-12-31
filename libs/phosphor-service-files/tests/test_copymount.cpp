// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A copy and a move with real mounts: a second disk, a disk that is full, a bind
// mount in a folder, and a disk that goes away. See TestMounts.

#include "fileids.h"
#include "testmounts.h"
#include "trashtest.h"

#include <PhosphorServiceFiles/FileClipboard.h>

#include <QCoreApplication>
#include <QFile>
#include <QTest>

#include <functional>

#include <sys/mount.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TestMounts;

namespace {

/// The ids of entries of the folder of the actions, as the model gives them.
QStringList idsOf(const Actions& actions, const QByteArrayList& names)
{
    return FileIds::idsIn(QFile::encodeName(actions->folder()), names);
}

const QByteArray kLarge(2 * 1024 * 1024, 'x');

/// The whole content is there. `content()` reads only the start.
bool isLarge(const QByteArray& path)
{
    QFile file(QFile::decodeName(path));
    return file.open(QIODevice::ReadOnly) && file.readAll() == kLarge;
}

bool bindAt(const QByteArray& from, const QByteArray& to)
{
    return putFolder(to) && ::mount(from.constData(), to.constData(), nullptr, MS_BIND, nullptr) == 0;
}

/// Answers the next question with "Replace", and gives the result.
FileActionResult replaceWith(Actions& actions, const QByteArray& path, const QByteArrayList& later = {},
                             const std::function<void()>& before = {})
{
    const auto answer = QObject::connect(&*actions, &FileActions::conflict, &*actions, [&](const FileConflict& asked) {
        if (before) {
            before();
        }
        actions->answer(asked.question, FileConflictAnswer::Replace);
    });
    FileActionResult result = actions.wait(actions->moveHere(QByteArrayList{path} + later));
    QObject::disconnect(answer);
    return result;
}

/// A folder goes into itself through a second mount or a bind mount, in each of the calls with a folder icon. `second`
/// is another mount of `disk`. Neither the bytes of the paths nor a way up shows it.
int iconsIntoThemselves(const QByteArray& disk, const QByteArray& second)
{
    const QByteArray top = disk + "/icons/top";
    const QByteArray below = root() + "/below";
    CHECK(putFolder(top + "/in/deep") && put(top + "/x", "x") && bindAt(top + "/in", below));
    const QByteArray folder = disk + "/icons";
    CHECK(putLink(folder + "/second", second + "/icons/top/in") && putLink(folder + "/bind", below)
          && putLink(folder + "/deep", below + "/deep"));
    // The icon is a mounted folder itself.
    CHECK(bindAt(top + "/in", folder + "/mounted"));
    Actions actions;
    actions->setFolder(QFile::decodeName(folder));
    for (const QByteArray name : {"second", "bind", "deep", "mounted"}) {
        const QString id = FileIds::idAt(folder + '/' + name);
        const QByteArrayList paths{second + "/icons/top"};
        for (const quint64 call :
             {actions->copyInto({"top"}, name, id), actions->moveInto({"top"}, idsOf(actions, {"top"}), name, id),
              actions->copyPathsInto(paths, name, id), actions->movePathsInto(paths, name, id)}) {
            const FileActionResult result = actions.wait(call);
            CHECK(result.error == FileActionError::IntoItself && result.failures.size() == 1);
            CHECK(result.failures[0].outcome == FileOutcome::Unchanged);
            CHECK(names(top) == (QByteArrayList{"in", "x"}) && names(top + "/in") == QByteArrayList{"deep"});
            CHECK(names(top + "/in/deep").isEmpty());
        }
        FileClipboard clipboard;
        clipboard.setActions(&*actions);
        QVariantMap contents;
        QObject::connect(&clipboard, &FileClipboard::offered, &clipboard, [&contents](const QVariantMap& offered) {
            contents = offered;
        });
        CHECK(clipboard.cut({"top"}, idsOf(actions, {"top"})));
        clipboard.setContents(1, contents);
        CHECK(actions.wait(clipboard.pasteInto(name, id).id).error == FileActionError::IntoItself);
        CHECK(content(top + "/x") == "x" && names(top + "/in/deep").isEmpty());
    }
    // The icon leads to a disk that is mounted in the source.
    CHECK(mountAt(top + "/usb") && putLink(folder + "/usb", top + "/usb"));
    const QString usb = FileIds::idAt(folder + "/usb");
    CHECK(actions.wait(actions->copyInto({"top"}, "usb", usb)).error == FileActionError::IntoItself);
    CHECK(actions.wait(actions->moveInto({"top"}, idsOf(actions, {"top"}), "usb", usb)).error
          == FileActionError::IntoItself);
    CHECK(names(top + "/usb").isEmpty() && content(top + "/x") == "x");
    CHECK(::umount(QByteArray(top + "/usb").constData()) == 0);
    CHECK(::umount(QByteArray(folder + "/mounted").constData()) == 0 && ::umount(below.constData()) == 0);
    clear(folder);
    return 0;
}

int moveBetweenDisks()
{
    const QByteArray disk = root() + "/stage";
    CHECK(mountAt(disk) && listMounts());
    Actions actions;
    CHECK(putFolder(disk + "/dir/in") && put(disk + "/dir/in/x", "text") && putLink(disk + "/dir/l", "in/x"));
    CHECK(put(disk + "/file", "file"));

    // To another disk, and back with the undo.
    const FileActionResult moved = actions.wait(actions->moveHere({disk + "/dir", disk + "/file"}));
    CHECK(moved.error == FileActionError::NoError && moved.fileNames == (QByteArrayList{"dir", "file"}));
    CHECK(names(disk).isEmpty() && content(desktop() + "/dir/in/x") == "text");
    CHECK(linkText(desktop() + "/dir/l") == "in/x" && content(desktop() + "/file") == "file");
    CHECK(actions.wait(actions->undo()).error == FileActionError::NoError);
    CHECK(names(disk) == (QByteArrayList{"dir", "file"}) && content(disk + "/dir/in/x") == "text");
    CHECK(!exists(desktop() + "/dir") && !exists(desktop() + "/file"));

    // One disk with two mounts. The device is the same, and a rename still gives
    // EXDEV.
    const QByteArray second = root() + "/second";
    CHECK(bindAt(disk, second));
    CHECK(actions.wait(actions->moveHere({second + "/file"})).error == FileActionError::NoError);
    CHECK(content(desktop() + "/file") == "file" && names(disk) == QByteArrayList{"dir"});
    CHECK(putFolder(disk + "/to") && put(disk + "/one", "1"));
    actions->setFolder(QFile::decodeName(disk));
    CHECK(actions.wait(actions->moveTo({"one"}, idsOf(actions, {"one"}), second + "/to")).error
          == FileActionError::NoError);
    CHECK(content(disk + "/to/one") == "1" && !exists(disk + "/one"));
    CHECK(actions.wait(actions->undo()).error == FileActionError::NoError);
    CHECK(content(disk + "/one") == "1" && names(disk + "/to").isEmpty());
    // The same folder through both mounts: nothing happens.
    const FileActionResult same = actions.wait(actions->moveTo({"one"}, idsOf(actions, {"one"}), second));
    CHECK(same.error == FileActionError::NoError && same.skipped == QByteArrayList{"one"});
    CHECK(content(disk + "/one") == "1");
    // A folder into itself, through the other mount.
    CHECK(actions.wait(actions->moveTo({"dir"}, idsOf(actions, {"dir"}), second + "/dir/in")).error
          == FileActionError::IntoItself);
    CHECK(names(disk + "/dir") == (QByteArrayList{"in", "l"}));
    if (const int code = iconsIntoThemselves(disk, second); code != 0) {
        return code;
    }

    // A bind mount leads into the folder to replace, and no way up shows that.
    const QByteArray inner = root() + "/inner";
    CHECK(putFolder(disk + "/dir/in/dir") && put(disk + "/dir/in/dir/y", "y") && bindAt(disk + "/dir/in", inner));
    CHECK(replaceWith(actions, inner + "/dir").error == FileActionError::InsideReplaced);
    CHECK(content(disk + "/dir/in/dir/y") == "y" && content(disk + "/dir/in/x") == "text");
    // The folder to replace itself, through a bind mount: it is the source.
    const QByteArray itself = root() + "/itself/dir";
    CHECK(bindAt(disk + "/dir", itself));
    CHECK(replaceWith(actions, itself).error == FileActionError::OtherMount);
    CHECK(names(disk + "/dir") == (QByteArrayList{"in", "l"}) && content(disk + "/dir/in/x") == "text");
    // A later entry of the same call needs the old folder.
    CHECK(putFolder(root() + "/new/dir") && put(root() + "/new/dir/n", "n"));
    CHECK(replaceWith(actions, root() + "/new/dir", {inner + "/x"}).error == FileActionError::NeedsReplaced);
    CHECK(content(disk + "/x") == "text" && exists(disk + "/dir/in/dir/y") && !exists(disk + "/dir/n"));
    CHECK(::rename(QByteArray(disk + "/x").constData(), QByteArray(disk + "/dir/in/x").constData()) == 0);
    // The later entry is the old folder itself, through the bind mount.
    CHECK(replaceWith(actions, root() + "/new/dir", {itself}).error == FileActionError::NeedsReplaced);
    CHECK(content(disk + "/dir/in/x") == "text" && !exists(disk + "/dir/n") && exists(root() + "/new/dir/n"));
    // The same, after an entry of the same folder with nothing mounted at it.
    CHECK(put(root() + "/itself/plain", "plain"));
    CHECK(replaceWith(actions, root() + "/new/dir", {root() + "/itself/plain", itself}).error
          == FileActionError::NeedsReplaced);
    CHECK(content(disk + "/plain") == "plain" && !exists(disk + "/dir/n") && exists(root() + "/new/dir/n"));
    // It is mounted there only while the question waits.
    const QByteArray late = root() + "/late/dir";
    CHECK(putFolder(late));
    bool isMounted = false;
    const FileActionResult asked = replaceWith(actions, root() + "/new/dir", {late}, [&] {
        isMounted = ::mount(QByteArray(disk + "/dir").constData(), late.constData(), nullptr, MS_BIND, nullptr) == 0;
    });
    CHECK(isMounted && asked.error == FileActionError::NeedsReplaced);
    CHECK(content(late + "/in/x") == "text" && !exists(disk + "/dir/n") && exists(root() + "/new/dir/n"));
    // Or the folder of the later entry is another one then, and it was mounted there before.
    const QByteArray way = root() + "/way";
    CHECK(putFolder(way + "/dir"));
    CHECK(replaceWith(actions, root() + "/new/dir", {way + "/dir"},
                      [&] {
                          ::rename(way.constData(), QByteArray(way + "-old").constData());
                          putLink(way, root() + "/itself");
                      })
              .error
          == FileActionError::NeedsReplaced);
    CHECK(content(disk + "/dir/in/x") == "text" && !exists(disk + "/dir/n") && exists(root() + "/new/dir/n"));

    // Or that folder is the same one, but through another mount, in which the old folder shows.
    const QByteArray twice = root() + "/twice";
    const QByteArray shown = root() + "/first/dir";
    CHECK(putFolder(shown) && bindAt(root() + "/first", root() + "/other-way"));
    CHECK(::mount(QByteArray(disk + "/dir").constData(), shown.constData(), nullptr, MS_BIND, nullptr) == 0);
    CHECK(exists(shown + "/in/x") && exists(root() + "/other-way/dir") && !exists(root() + "/other-way/dir/in"));
    CHECK(putLink(twice, root() + "/other-way"));
    CHECK(replaceWith(actions, root() + "/new/dir", {twice + "/dir"},
                      [&] {
                          ::unlink(twice.constData());
                          putLink(twice, root() + "/first");
                      })
              .error
          == FileActionError::NeedsReplaced);
    CHECK(content(disk + "/dir/in/x") == "text" && !exists(disk + "/dir/n") && exists(root() + "/new/dir/n"));
    // The old folder is the mounted place, and the later entry is the folder behind it.
    const QByteArray behind = root() + "/behind/shown";
    CHECK(putFolder(behind) && put(behind + "/b", "b") && bindAt(behind, disk + "/shown"));
    CHECK(putFolder(root() + "/new/shown") && put(root() + "/new/shown/n", "n"));
    CHECK(replaceWith(actions, root() + "/new/shown", {behind}).error == FileActionError::NeedsReplaced);
    // The later entry gets a number, as each entry that is already there.
    CHECK(content(disk + "/shown 2/b") == "b" && !exists(disk + "/shown/n") && exists(root() + "/new/shown/n"));

    // The top of a disk is no entry that can go, and neither is a folder with a
    // disk in it.
    CHECK(mountAt(root() + "/usb") && put(root() + "/usb/x", "x"));
    CHECK(actions.wait(actions->moveHere({root() + "/usb"})).error == FileActionError::OtherMount);
    CHECK(content(root() + "/usb/x") == "x" && !exists(disk + "/usb"));
    CHECK(putFolder(root() + "/holder/top") && put(root() + "/holder/top/z", "z"));
    CHECK(mountAt(root() + "/holder/top/disk") && put(root() + "/holder/top/disk/x", "x"));
    CHECK(actions.wait(actions->moveHere({root() + "/holder/top"})).error == FileActionError::OtherMount);
    CHECK(content(root() + "/holder/top/disk/x") == "x" && content(root() + "/holder/top/z") == "z");
    CHECK(!exists(disk + "/top"));

    // A read-only disk gives nothing away, and there is no copy.
    const QByteArray locked = root() + "/locked";
    CHECK(mountAt(locked) && put(locked + "/r", "r"));
    CHECK(::mount(nullptr, locked.constData(), nullptr, MS_REMOUNT | MS_RDONLY, nullptr) == 0);
    CHECK(actions.wait(actions->moveHere({locked + "/r"})).error == FileActionError::ReadOnlyDisk);
    CHECK(content(locked + "/r") == "r" && !exists(disk + "/r"));

    // A full disk: the source stays, and nothing is left there.
    const QByteArray small = root() + "/tiny";
    CHECK(mountAt(small, "size=1m") && put(disk + "/large", kLarge));
    CHECK(actions.wait(actions->moveTo({"large"}, idsOf(actions, {"large"}), small)).error
          == FileActionError::DiskFull);
    CHECK(names(small).isEmpty() && isLarge(disk + "/large"));
    // The same with a folder, whose first files fit.
    CHECK(putFolder(disk + "/both/in") && put(disk + "/both/1", "1") && put(disk + "/both/in/large", kLarge));
    CHECK(actions.wait(actions->moveTo({"both"}, idsOf(actions, {"both"}), small)).error == FileActionError::DiskFull);
    CHECK(names(small).isEmpty() && names(disk + "/both") == (QByteArrayList{"1", "in"}));
    CHECK(content(disk + "/both/1") == "1" && isLarge(disk + "/both/in/large"));
    // A Replace there keeps the old one too.
    CHECK(put(small + "/large", "old") && listMounts());
    actions->setFolder(QFile::decodeName(small));
    CHECK(replaceWith(actions, disk + "/large").error == FileActionError::DiskFull);
    // The empty trash of the disk can be there too.
    const QByteArray trash = ".Trash-" + QByteArray::number(::getuid());
    CHECK(names(small + '/' + trash + "/files").isEmpty() && names(small + '/' + trash + "/info").isEmpty());
    for (const QByteArray& name : names(small)) {
        CHECK(name == "large" || name == trash);
    }
    CHECK(content(small + "/large") == "old" && isLarge(disk + "/large"));
    return 0;
}

/// The user takes the disk away while a question waits. Its folder was not moved.
int diskThatGoesAway()
{
    const QByteArray disk = root() + "/away";
    CHECK(mountAt(disk) && putFolder(disk + "/Work") && put(disk + "/Work/a", "other") && put(desktop() + "/a", "1"));
    Actions actions;
    bool isAway = false;
    QObject::connect(&*actions, &FileActions::conflict, &*actions, [&](const FileConflict& asked) {
        isAway = ::umount2(disk.constData(), MNT_DETACH) == 0;
        actions->answer(asked.question, FileConflictAnswer::KeepBoth);
    });
    const FileActionResult result = actions.wait(actions->copyTo({"a"}, disk + "/Work"));
    CHECK(isAway && result.error == FileActionError::FolderUnusable && result.failures.size() == 1);
    CHECK(result.failures[0].targetFolder == TargetFolder::NotFound);
    return 0;
}

int runInNamespace()
{
    const QByteArray disk = root() + "/disk";
    const QByteArray small = root() + "/small";
    const QByteArray large(700 * 1024, 'x');
    CHECK(mountAt(disk) && mountAt(small, "size=1m") && listMounts());
    Actions actions;

    // From another disk, and to another disk.
    CHECK(putFolder(disk + "/top/inner") && put(disk + "/top/inner/x", "text") && putLink(disk + "/top/l", "inner"));
    CHECK(actions.wait(actions->copyHere({disk + "/top"})).error == FileActionError::NoError);
    CHECK(content(desktop() + "/top/inner/x") == "text" && linkText(desktop() + "/top/l") == "inner");
    CHECK(putFolder(disk + "/to") && put(desktop() + "/a", large));
    CHECK(actions.wait(actions->copyTo({"a", "top"}, disk + "/to")).error == FileActionError::NoError);
    CHECK(names(disk + "/to") == (QByteArrayList{"a", "top"}));
    // The undo uses the trash of that disk.
    CHECK(actions.wait(actions->undo()).error == FileActionError::NoError);
    CHECK(names(disk + "/to").isEmpty());
    CHECK(names(disk + "/.Trash-" + QByteArray::number(::getuid()) + "/files") == (QByteArrayList{"a", "top"}));

    // The top of a disk is a folder as each other one.
    CHECK(mountAt(root() + "/stick") && put(root() + "/stick/x", "x"));
    CHECK(actions.wait(actions->copyHere({root() + "/stick"})).error == FileActionError::NoError);
    CHECK(content(desktop() + "/stick/x") == "x");

    // The second file does not fit any more, and the first one stays.
    CHECK(put(desktop() + "/b", large) && put(desktop() + "/c", "small"));
    const FileActionResult full = actions.wait(actions->copyTo({"a", "b", "c"}, small));
    CHECK(full.error == FileActionError::DiskFull && full.failures.size() == 2);
    CHECK(full.fileNames == QByteArrayList{"a"});
    CHECK(names(small) == QByteArrayList{"a"});
    // The same in the middle of a folder.
    CHECK(putFolder(desktop() + "/both/in") && put(desktop() + "/both/in/1", "1") && put(desktop() + "/both/2", large));
    CHECK(actions.wait(actions->copyTo({"both"}, small)).error == FileActionError::DiskFull);
    CHECK(names(small) == QByteArrayList{"a"});

    // A mount in the folder: another disk, and a second path of the target.
    CHECK(putFolder(root() + "/source/top/in") && put(root() + "/source/top/x", "x"));
    CHECK(mountAt(root() + "/source/top/usb") && put(root() + "/source/top/usb/y", "y"));
    clear(desktop() + "/top");
    CHECK(actions.wait(actions->copyHere({root() + "/source/top"})).error == FileActionError::OtherMount);
    CHECK(!exists(desktop() + "/top"));
    CHECK(::umount(QByteArray(root() + "/source/top/usb").constData()) == 0);
    // No path upwards from the bind mount leads to "top".
    const QByteArray bind = root() + "/bind";
    CHECK(putFolder(bind)
          && ::mount(QByteArray(root() + "/source/top/in").constData(), bind.constData(), nullptr, MS_BIND, nullptr)
              == 0);
    actions->setFolder(QFile::decodeName(root() + "/source"));
    CHECK(actions.wait(actions->copyTo({"top"}, bind)).error == FileActionError::IntoItself);
    CHECK(names(bind).isEmpty());

    // The disk is not in use after the copy, also not by the undo list.
    CHECK(QTest::qWaitFor(
        [&small] {
            return ::umount(small.constData()) == 0;
        },
        20000));
    // The path is there and its disk is not. The undo finds other entries.
    CHECK(actions.wait(actions->undo()).error != FileActionError::NoError);
    return 0;
}

} // namespace

class CopyMountTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void realDisks()
    {
        const ChildEnd end = runChild();
        if (end.isSkipped) {
            QSKIP("no user namespace here");
        }
        QVERIFY2(end.isOk, end.errors.constData());
    }
};

int main(int argc, char** argv)
{
    const bool isChild = isMountChild();
    if (isChild && !enterNamespace()) {
        return kNoNamespace;
    }
    const FileTestGuard guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    if (isChild) {
        const int copied = runInNamespace();
        const int moved = copied == 0 ? moveBetweenDisks() : copied;
        const int code = moved == 0 ? diskThatGoesAway() : moved;
        std::fflush(stderr);
        // The namespace ends with the process, and takes each mount with it.
        ::_exit(code);
    }
    CopyMountTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_copymount.moc"
