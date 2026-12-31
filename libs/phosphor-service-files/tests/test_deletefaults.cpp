// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// emptyTrash() on a disk that deletes an entry and still reports an error, as when it loses the
// answer of its server. What is deleted is no failure, and nobody blames another program for it.

#include "filecalls.h"
#include "trashtest.h"

#include <QCoreApplication>
#include <QTest>

#include <array>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include <fcntl.h>
#include <linux/magic.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;
using List = QByteArrayList;

namespace {

const FileTestGuard* s_guard = nullptr;

QByteArray files()
{
    return trash() + "/files";
}

QByteArray info()
{
    return trash() + "/info";
}

/// Does what the call would do.
bool removeNow(const Call& call)
{
    const QByteArray path = call.folder + '/' + call.from;
    return ::unlink(path.constData()) == 0 || ::rmdir(path.constData()) == 0;
}

/// The removal of the entry itself, and not of a part or of an info file.
bool isTop(const Call& call)
{
    return call.function == "unlinkat" && call.folder == files();
}

/// Without space, an entry gets no hidden name.
bool needsSpace(const Call& call)
{
    return call.function == "linkat" || call.function == "renameat2" || call.function == "renameat"
        || (call.function == "openat" && !call.to.isEmpty());
}

/// "a" in the trash: a file, or a folder with two files and a folder with a file.
bool putEntry(bool isFolder)
{
    if (!isFolder) {
        return putTrashed(trash(), "a");
    }
    return putFolder(files() + "/a/in") && putFolder(info()) && put(files() + "/a/1") && put(files() + "/a/2")
        && put(files() + "/a/in/3") && put(info() + "/a.trashinfo", "[Trash Info]\nPath=/old/a\n");
}

/// The removal of something in the entry.
bool isPart(const Call& call)
{
    return call.function == "unlinkat" && call.folder.startsWith(QByteArray(files() + '/'));
}

/// The library first tries each name as a file, and removes a folder with a second call. `asked` has
/// the names that it tried.
bool isRemovedAsFolder(const Call& call, List& asked)
{
    if (!isPart(call)) {
        return false;
    }
    if (asked.contains(call.from)) {
        return true;
    }
    asked.append(call.from);
    return false;
}

/// The folder "a" in the trash, with these files.
bool putParts(const List& parts)
{
    bool isPut =
        putFolder(files() + "/a") && putFolder(info()) && put(info() + "/a.trashinfo", "[Trash Info]\nPath=/old/a\n");
    for (const QByteArray& part : parts) {
        isPut = isPut && put(files() + "/a/" + part);
    }
    return isPut;
}

} // namespace

class DeleteFaultsTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Actions> m_actions;

    /// `isDirect` is a full disk, so the entry goes with its own name. `hook` sees each call that
    /// removes something.
    FileActionResult empty(bool isDirect, const std::function<int(const Call&)>& hook)
    {
        FileCalls::setHook([=](const Call& call) {
            if (isDirect && needsSpace(call)) {
                return ENOSPC;
            }
            return hook(call);
        });
        const FileActionResult result = m_actions->empty();
        FileCalls::setHook({});
        FileCalls::setStatError({});
        return result;
    }

    static void kinds()
    {
        QTest::addColumn<bool>("isDirect");
        QTest::addColumn<bool>("isFolder");
        for (const bool isDirect : {false, true}) {
            for (const bool isFolder : {false, true}) {
                QTest::addRow("%s, %s", isDirect ? "full disk" : "hidden name", isFolder ? "folder" : "file")
                    << isDirect << isFolder;
            }
        }
    }

    /// "a" stays in the trash with its info file. `isPartial` tells that a part of it is gone.
    static void checkFailure(const FileActionResult& result, bool isPartial)
    {
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].isPartial, isPartial);
        QCOMPARE(result.failures[0].reason.contains(QLatin1String("Files of it are gone")), isPartial);
        QVERIFY(result.failures[0].isInTrash);
        QCOMPARE(names(files()), List{"a"});
        QCOMPARE(names(info()), List{"a.trashinfo"});
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(root() + "/moved");
        s_guard->resetDesktop();
        m_actions = std::make_unique<Actions>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(trash());
        clear(root() + "/moved");
    }

    void deletedWithAnError_data()
    {
        QTest::addColumn<bool>("isDirect");
        QTest::addColumn<QByteArray>("what");
        QTest::addColumn<int>("error");
        for (const bool isDirect : {false, true}) {
            for (const char* const what : {"file", "folder", "part", "folder in it", "each part"}) {
                for (const int error : {EIO, ENOENT, ESTALE, EPERM}) {
                    QTest::addRow("%s, %s, error %d", isDirect ? "full disk" : "hidden name", what, error)
                        << isDirect << QByteArray(what) << error;
                }
            }
        }
    }

    /// All of it is gone, so the trash is empty and there is no failure.
    void deletedWithAnError()
    {
        QFETCH(bool, isDirect);
        QFETCH(QByteArray, what);
        QFETCH(int, error);
        QVERIFY(putEntry(what != "file"));
        int count = 0;
        const FileActionResult result = empty(isDirect, [&](const Call& call) {
            if (call.function != "unlinkat" || !call.folder.startsWith(files())) {
                return 0;
            }
            const bool isIt = what == "file" || what == "folder" ? isTop(call)
                : what == "part"                                 ? !isTop(call) && call.from != "in" && count == 0
                : what == "folder in it"                         ? call.from == "in"
                                                                 : !isTop(call);
            // A file call does not remove a folder, and says so.
            if (!isIt || !removeNow(call)) {
                return 0;
            }
            ++count;
            return error;
        });
        QVERIFY(count > 0);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.failures.size(), 0);
        QCOMPARE(names(files()), List());
        QCOMPARE(names(info()), List());
    }

    void deletedAndNobodyCanSee_data()
    {
        QTest::addColumn<bool>("isDirect");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<bool>("isNameSeen");
        QTest::addColumn<int>("error");
        for (const bool isDirect : {false, true}) {
            for (const bool isFolder : {false, true}) {
                for (const bool isNameSeen : {false, true}) {
                    for (const int error : {EIO, ENOENT, ESTALE}) {
                        QTest::addRow("%s, %s, %s, error %d", isDirect ? "full disk" : "hidden name",
                                      isFolder ? "folder" : "file", isNameSeen ? "the name is free" : "no look", error)
                            << isDirect << isFolder << isNameSeen << error;
                    }
                }
            }
        }
    }

    /// No look works after the error. The entry can still be there, so its info file stays, and the
    /// failure does not tell that another program did something.
    void deletedAndNobodyCanSee()
    {
        QFETCH(bool, isDirect);
        QFETCH(bool, isFolder);
        QFETCH(bool, isNameSeen);
        QFETCH(int, error);
        QVERIFY(putEntry(isFolder));
        std::atomic<bool> isOver = false;
        FileCalls::setStatError([&](const QByteArray&, int) {
            return isOver ? EIO : 0;
        });
        const FileActionResult result = empty(isDirect, [&](const Call& call) {
            if (!isOver && isTop(call) && removeNow(call)) {
                isOver = true;
                return error;
            }
            return isOver && !isNameSeen && call.function == "statx" ? EIO : 0;
        });
        QVERIFY(isOver);
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.fileName, QByteArray("a"));
        QCOMPARE(failure.error, FileActionError::OtherError);
        QVERIFY(!failure.isInTrash);
        // It is the error of the disk.
        QVERIFY2(failure.reason.contains(QString::fromLocal8Bit(std::strerror(error))), qPrintable(failure.reason));
        QVERIFY2(!failure.reason.contains(QLatin1String("another program")), qPrintable(failure.reason));
        QVERIFY2(failure.reason.contains(QLatin1String("The disk does not tell if it is deleted")),
                 qPrintable(failure.reason));
        QCOMPARE(names(files()), List());
        const List left = names(info());
        QVERIFY(!left.isEmpty());
        QVERIFY(content(info() + '/' + left[0]).contains("Path="));
        for (const QByteArray& name : left) {
            QVERIFY2(name == "a.trashinfo" || failure.reason.contains(QString::fromUtf8(name)),
                     qPrintable(failure.reason));
        }
    }

    void openEntryIsTheProof_data()
    {
        kinds();
    }

    /// No look at the name works, but the open entry has no link any more.
    void openEntryIsTheProof()
    {
        QFETCH(bool, isDirect);
        QFETCH(bool, isFolder);
        QVERIFY(putEntry(isFolder));
        std::atomic<bool> isOver = false;
        const FileActionResult result = empty(isDirect, [&](const Call& call) {
            if (!isOver && isTop(call) && removeNow(call)) {
                isOver = true;
                return EIO;
            }
            return isOver && call.function == "statx" && call.folder == files() ? EIO : 0;
        });
        QVERIFY(isOver);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
    }

    /// Another program takes the file directly before the library opens it. That is no fault of the disk.
    void fileThatGoesBeforeItIsOpen()
    {
        QVERIFY(putEntry(false));
        bool isGone = false;
        const FileActionResult result = empty(false, [&](const Call& call) {
            if (!isGone && call.function == "openat" && call.folder == files() && call.from.startsWith(".phosphor-")) {
                isGone = removeNow(call);
            }
            return 0;
        });
        QVERIFY(isGone);
        QVERIFY2(!result.reason.contains(QLatin1String("does not tell")), qPrintable(result.reason));
        QVERIFY2(!result.reason.contains(QLatin1String("Bad file descriptor")), qPrintable(result.reason));
        QCOMPARE(names(files()), List());
    }

    /// The disk deletes nothing, and another program deletes the other hard link. No look finds the
    /// place of the file, so one link less is no proof.
    void otherLinkGoesAndNobodyCanSee()
    {
        const QByteArray other = root() + "/moved";
        QVERIFY(putEntry(false) && ::link(QByteArray(files() + "/a").constData(), other.constData()) == 0);
        std::atomic<bool> isOver = false;
        const FileActionResult result = empty(false, [&](const Call& call) {
            if (isTop(call) && ::unlink(other.constData()) == 0) {
                isOver = true;
                return EIO;
            }
            const bool isLook = (call.function == "statx" && call.folder == files())
                || (call.function == "openat" && call.from.startsWith(QByteArray(files() + "/.")));
            return isOver && isLook ? EIO : 0;
        });
        QVERIFY(isOver);
        QCOMPARE(result.failures.size(), 1);
        QVERIFY2(result.failures[0].reason.contains(QLatin1String("The disk does not tell if it is deleted")),
                 qPrintable(result.failures[0].reason));
        QCOMPARE(names(files()).size(), 1);
        QVERIFY(!names(info()).isEmpty());
    }

    void partThatStaysIsNotGone_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<bool>("isSeen");
        QTest::newRow("file, seen") << false << true;
        QTest::newRow("file, no look") << false << false;
        QTest::newRow("folder, seen") << true << true;
        QTest::newRow("folder, no look") << true << false;
    }

    /// The only part cannot go, so no part is gone.
    void partThatStaysIsNotGone()
    {
        QFETCH(bool, isFolder);
        QFETCH(bool, isSeen);
        const QByteArray part = files() + "/a/1";
        QVERIFY(putFolder(info()) && (isFolder ? putFolder(part) : putFolder(files() + "/a") && put(part)));
        int tries = 0;
        const FileActionResult result = empty(false, [&](const Call& call) {
            if (call.from != "1") {
                return 0;
            }
            if (call.function == "unlinkat") {
                // A file call does not remove a folder, and says so.
                return isFolder && ++tries == 1 ? 0 : EIO;
            }
            return call.function == "statx" && !isSeen && !isFolder ? EIO : 0;
        });
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].error, FileActionError::OtherError);
        QVERIFY(!result.failures[0].isPartial);
        QVERIFY(exists(part));
    }

    /// The disk tells that the folder is missing, and it is still there.
    void folderThatStaysIsNotMissing()
    {
        QVERIFY(putFolder(files() + "/a") && putFolder(info()));
        const FileActionResult result = empty(false, [&](const Call& call) {
            return isTop(call) ? ENOENT : 0;
        });
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].error, FileActionError::ChangedSince);
        QVERIFY(result.failures[0].isInTrash);
        QCOMPARE(names(files()), List{"a"});
    }

    void cachedLooksProveNothing_data()
    {
        kinds();
    }

    /// The server deleted the entry, and only a question to it tells that. The system still has the
    /// old data of the name and of the open entry.
    void cachedLooksProveNothing()
    {
        QFETCH(bool, isDirect);
        QFETCH(bool, isFolder);
        QVERIFY(putEntry(isFolder));
        std::atomic<bool> isOver = false;
        FileCalls::setStatError([&](const QByteArray&, int flags) {
            return isOver && (flags & AT_STATX_FORCE_SYNC) != 0 ? ESTALE : 0;
        });
        const FileActionResult result = empty(isDirect, [&](const Call& call) {
            if (isTop(call) && (!isFolder || (names(files() + '/' + call.from).isEmpty()))) {
                isOver = true;
                return EIO;
            }
            const bool isLook = call.function == "statx" && call.folder == files();
            return isOver && isLook && (call.flags & AT_STATX_FORCE_SYNC) != 0 ? ENOENT : 0;
        });
        QVERIFY(isOver);
        QCOMPARE(result.failures.size(), 1);
        const QString reason = result.failures[0].reason;
        QCOMPARE(result.failures[0].error, FileActionError::OtherError);
        QVERIFY2(!reason.contains(QLatin1String("another program")), qPrintable(reason));
        QVERIFY2(reason.contains(QLatin1String("The disk does not tell if it is deleted")), qPrintable(reason));
        QVERIFY(!names(info()).isEmpty());
    }

    /// Only a question to the server works after the error, and it gives the proof.
    void newLookIsTheProof()
    {
        QVERIFY(putEntry(false));
        std::atomic<bool> isOver = false;
        FileCalls::setStatError([&](const QByteArray&, int flags) {
            return isOver && (flags & AT_STATX_FORCE_SYNC) == 0 ? EIO : 0;
        });
        const FileActionResult result = empty(false, [&](const Call& call) {
            if (isTop(call) && removeNow(call)) {
                isOver = true;
                return EIO;
            }
            return 0;
        });
        QVERIFY(isOver);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(info()), List());
    }

    void anotherEntryHasTheName_data()
    {
        QTest::addColumn<bool>("isHeld");
        QTest::newRow("open entry") << true;
        QTest::newRow("NFS") << false;
    }

    /// Nobody can tell if the entry is deleted, and another one has its name now. That one is no
    /// proof that the first one is still there.
    void anotherEntryHasTheName()
    {
        QFETCH(bool, isHeld);
        QVERIFY(putEntry(false));
        FileCalls::setDiskKind(isHeld ? 0 : NFS_SUPER_MAGIC);
        std::atomic<bool> isOver = false;
        int looks = 0;
        FileCalls::setStatError([&](const QByteArray&, int) {
            return isOver ? EIO : 0;
        });
        const FileActionResult result = empty(true, [&](const Call& call) {
            if (!isOver && isTop(call) && removeNow(call)) {
                isOver = put(files() + "/a", "new");
                return EIO;
            }
            const bool isLook = call.function == "statx" && call.folder == files();
            return isOver && isLook && ++looks == 1 && isHeld ? EIO : 0;
        });
        QVERIFY(isOver && looks > 1);
        QCOMPARE(result.failures.size(), 1);
        QVERIFY(!result.failures[0].isInTrash);
        QVERIFY2(result.failures[0].reason.contains(QLatin1String("The disk does not tell if it is deleted")),
                 qPrintable(result.failures[0].reason));
        QCOMPARE(content(files() + "/a"), QByteArray("new"));
        QCOMPARE(names(info()), List{"a.trashinfo"});
    }

    void laterLookFindsIt_data()
    {
        kinds();
    }

    /// The disk deletes nothing, and only the first look after the error fails.
    void laterLookFindsIt()
    {
        QFETCH(bool, isDirect);
        QFETCH(bool, isFolder);
        QVERIFY(putEntry(isFolder));
        int looks = -1;
        const FileActionResult result = empty(isDirect, [&](const Call& call) {
            if (isTop(call) && (!isFolder || names(files() + '/' + call.from).isEmpty())) {
                looks = 0;
                return EIO;
            }
            const bool isLook = call.function == "statx" && call.folder == files();
            return looks >= 0 && isLook && ++looks == 1 ? EIO : 0;
        });
        QVERIFY(looks > 1);
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QVERIFY(failure.isInTrash);
        QVERIFY2(!failure.reason.contains(QLatin1String("does not tell")), qPrintable(failure.reason));
        QCOMPARE(names(files()), List{"a"});
        QCOMPARE(names(info()), List{"a.trashinfo"});
    }

    void fileOnNfsIsNotOpen_data()
    {
        QTest::addColumn<bool>("isNfs");
        QTest::newRow("NFS") << true;
        QTest::newRow("other disk") << false;
    }

    /// NFS gives an open file another name and does not delete it.
    void fileOnNfsIsNotOpen()
    {
        QFETCH(bool, isNfs);
        QVERIFY(putEntry(false));
        FileCalls::setDiskKind(isNfs ? NFS_SUPER_MAGIC : 0);
        std::optional<bool> isOpen;
        const FileActionResult result = empty(false, [&](const Call& call) {
            if (isTop(call)) {
                isOpen = FileCalls::isOpen(call.folder + '/' + call.from);
            }
            return 0;
        });
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(isOpen, std::optional(!isNfs));
    }

    /// Each folder goes with an error, and there are more of them than looks at a damaged list.
    void manyFoldersGoWithAnError()
    {
        QVERIFY(putFolder(files() + "/a") && putFolder(info()));
        for (int i = 0; i < 250; ++i) {
            QVERIFY(putFolder(files() + "/a/" + QByteArray::number(i)));
        }
        std::array<bool, 250> isTried{};
        const FileActionResult result = empty(false, [&](const Call& call) {
            const bool isInner = call.function == "unlinkat" && call.folder.startsWith(QByteArray(files() + '/'));
            // A file call does not remove a folder, and says so.
            if (!isInner || !std::exchange(isTried[call.from.toInt()], true)) {
                return 0;
            }
            return removeNow(call) ? EIO : 0;
        });
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
    }

    void infoFileGoesWithAnError_data()
    {
        QTest::addColumn<bool>("isTopRemoved");
        QTest::newRow("entry stays") << false;
        QTest::newRow("entry goes") << true;
    }

    /// The disk deletes each info file and reports an error. So no failure tells that one stays.
    void infoFileGoesWithAnError()
    {
        QFETCH(bool, isTopRemoved);
        QVERIFY(putEntry(false));
        const FileActionResult result = empty(false, [&](const Call& call) {
            if (isTop(call)) {
                return isTopRemoved ? 0 : EPERM;
            }
            return call.function == "unlinkat" && call.folder == info() && removeNow(call) ? EIO : 0;
        });
        QCOMPARE(result.error, isTopRemoved ? FileActionError::NoError : FileActionError::NoPermission);
        QVERIFY2(!result.reason.contains(QLatin1String("info file")), qPrintable(result.reason));
        QCOMPARE(names(info()), isTopRemoved ? List() : List{"a.trashinfo"});
    }

    /// The disk refuses to delete the info file, and then also the look at it. So it can still be there.
    void infoFileThatNobodyCanSee()
    {
        QVERIFY(putEntry(false));
        bool isRefused = false;
        const FileActionResult result = empty(false, [&](const Call& call) {
            if (call.function == "unlinkat" && call.from == "a.trashinfo") {
                isRefused = true;
                return EIO;
            }
            return isTop(call) ? EPERM : isRefused && call.function == "statx" && call.from == "a.trashinfo" ? EIO : 0;
        });
        QVERIFY(isRefused);
        QCOMPARE(result.failures.size(), 1);
        QVERIFY2(result.reason.contains(QLatin1String("\"a.trashinfo\"")), qPrintable(result.reason));
        QVERIFY(exists(info() + "/a.trashinfo"));
    }

    void undoAfterAnUnknownEnd_data()
    {
        QTest::addColumn<bool>("isDirect");
        QTest::newRow("hidden name") << false;
        QTest::newRow("full disk") << true;
    }

    /// Nobody can tell if the file is deleted, so the undo does not say that it left the trash.
    void undoAfterAnUnknownEnd()
    {
        QFETCH(bool, isDirect);
        QVERIFY(put(desktop() + "/a", "text"));
        SUCCEEDS((*m_actions)->moveToTrash({"a"}, FileCalls::idsIn(desktop(), {"a"})));
        std::atomic<bool> isOver = false;
        FileCalls::setStatError([&](const QByteArray&, int) {
            return isOver ? EIO : 0;
        });
        const FileActionResult result = empty(isDirect, [&](const Call& call) {
            if (!isOver && isTop(call) && removeNow(call)) {
                isOver = true;
                return EIO;
            }
            return 0;
        });
        QVERIFY(isOver);
        QCOMPARE(result.error, FileActionError::OtherError);
        const FileActionResult undone = m_actions->wait((*m_actions)->undo());
        QCOMPARE(undone.error, FileActionError::NotInTrash);
        QVERIFY2(!undone.reason.contains(QLatin1String("any more")), qPrintable(undone.reason));
    }

    void takenAwayWithAnError_data()
    {
        kinds();
    }

    /// The disk deletes nothing, and another program moves the entry at that moment. It can need the
    /// info file.
    void takenAwayWithAnError()
    {
        QFETCH(bool, isDirect);
        QFETCH(bool, isFolder);
        QVERIFY(putEntry(isFolder));
        const QByteArray to = root() + "/moved";
        const FileActionResult result = empty(isDirect, [&](const Call& call) {
            if (!isTop(call) || exists(to)) {
                return 0;
            }
            // The first try for a folder is a call for a file, which does nothing.
            const QByteArray from = call.folder + '/' + call.from;
            return ::rename(from.constData(), to.constData()) == 0 ? EIO : 0;
        });
        QVERIFY(exists(to));
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(names(info()).size(), 1);
        QVERIFY(content(info() + '/' + names(info())[0]).contains("Path="));
    }

    void otherLinkGoes_data()
    {
        QTest::addColumn<bool>("isDirect");
        QTest::newRow("hidden name") << false;
        QTest::newRow("full disk") << true;
    }

    /// The disk deletes nothing, and another program deletes the other hard link of the file. So the
    /// file has one link less, and it is still in the trash.
    void otherLinkGoes()
    {
        QFETCH(bool, isDirect);
        const QByteArray other = root() + "/moved";
        QVERIFY(putEntry(false) && ::link(QByteArray(files() + "/a").constData(), other.constData()) == 0);
        const FileActionResult result = empty(isDirect, [&](const Call& call) {
            return isTop(call) && ::unlink(other.constData()) == 0 ? EIO : 0;
        });
        QVERIFY(!exists(other));
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(result.failures.size(), 1);
        QVERIFY(result.failures[0].isInTrash);
        QCOMPARE(names(files()), List{"a"});
        QCOMPARE(names(info()), List{"a.trashinfo"});
    }

    /// The file has another hard link outside, and that one stays.
    void linkInTheTrashIsDeleted()
    {
        const QByteArray other = root() + "/moved";
        QVERIFY(putEntry(false) && ::link(QByteArray(files() + "/a").constData(), other.constData()) == 0);
        const FileActionResult result = empty(false, [&](const Call& call) {
            return isTop(call) && removeNow(call) ? EIO : 0;
        });
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QVERIFY(exists(other));
        QCOMPARE(names(files()) + names(info()), List());
    }

    static void ways()
    {
        QTest::addColumn<bool>("isDirect");
        QTest::addColumn<int>("error");
        QTest::addColumn<bool>("isNfs");
        for (const bool isDirect : {false, true}) {
            for (const int error : {EIO, ENOENT}) {
                for (const bool isNfs : {false, true}) {
                    QTest::addRow("%s, %s, %s", isDirect ? "full disk" : "hidden name", std::strerror(error),
                                  isNfs ? "NFS" : "local")
                        << isDirect << error << isNfs;
                }
            }
        }
    }

    void partIsTold_data()
    {
        ways();
    }

    /// The first file goes with an error, and the second cannot go. So a part is gone.
    void partIsTold()
    {
        QFETCH(bool, isDirect);
        QFETCH(int, error);
        QFETCH(bool, isNfs);
        QVERIFY(putParts({"1", "2"}));
        FileCalls::setDiskKind(isNfs ? NFS_SUPER_MAGIC : 0);
        int count = 0;
        const FileActionResult result = empty(isDirect, [&](const Call& call) {
            return !isPart(call) ? 0 : ++count == 1 && removeNow(call) ? error : EPERM;
        });
        QCOMPARE(result.error, FileActionError::NoPermission);
        QCOMPARE(names(files() + "/a").size(), 1);
        checkFailure(result, true);
    }

    void emptyFolderIsAPart_data()
    {
        ways();
    }

    /// The same for the folders in the entry.
    void emptyFolderIsAPart()
    {
        QFETCH(bool, isDirect);
        QFETCH(int, error);
        QFETCH(bool, isNfs);
        QVERIFY(putParts({}) && putFolder(files() + "/a/1") && putFolder(files() + "/a/2"));
        FileCalls::setDiskKind(isNfs ? NFS_SUPER_MAGIC : 0);
        bool hasRemoved = false;
        const FileActionResult result = empty(isDirect, [&, asked = List()](const Call& call) mutable {
            if (!isRemovedAsFolder(call, asked)) {
                return 0;
            }
            if (hasRemoved) {
                return EPERM;
            }
            hasRemoved = removeNow(call);
            return error;
        });
        QVERIFY(hasRemoved);
        QCOMPARE(result.error, FileActionError::NoPermission);
        QCOMPARE(names(files() + "/a").size(), 1);
        checkFailure(result, true);
    }

    /// The disk removes each folder and always tells that it was not there. That is no endless work.
    void manyFoldersThatWereNotThere()
    {
        QVERIFY(putParts({}));
        for (int i = 0; i < 150; ++i) {
            QVERIFY(putFolder(files() + "/a/" + QByteArray::number(i)));
        }
        const FileActionResult result = empty(false, [asked = List()](const Call& call) mutable {
            return isRemovedAsFolder(call, asked) && removeNow(call) ? ENOENT : 0;
        });
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
    }

    void nothingIsAPart_data()
    {
        QTest::addColumn<QByteArray>("how");
        QTest::addColumn<bool>("isNfs");
        for (const char* const how : {"never there", "still there", "no look"}) {
            QTest::addRow("%s", how) << QByteArray(how) << false;
            QTest::addRow("%s, NFS", how) << QByteArray(how) << true;
        }
        // NFS does not tell where a file went.
        QTest::newRow("moved") << QByteArray("moved") << false;
    }

    /// The disk does not find a name of its list, and no look tells that a file was there and is
    /// deleted. Then the result does not say it.
    void nothingIsAPart()
    {
        QFETCH(QByteArray, how);
        QFETCH(bool, isNfs);
        QVERIFY(putParts({"1", "2"}) && putFolder(root() + "/moved"));
        FileCalls::setDiskKind(isNfs ? NFS_SUPER_MAGIC : 0);
        QByteArray ghost; // the one that comes first in the list
        bool hasTried = false;
        const FileActionResult result = empty(false, [&](const Call& call) {
            if (call.from != "1" && call.from != "2") {
                return 0;
            }
            if (ghost.isEmpty()) {
                ghost = call.from;
            }
            if (call.from != ghost) {
                return isPart(call) ? EPERM : 0;
            }
            if (isPart(call)) {
                hasTried = true;
                const QByteArray moved = root() + "/moved/ghost";
                return how != "moved"
                        || ::rename(QByteArray(call.folder + '/' + ghost).constData(), moved.constData()) == 0
                    ? ENOENT
                    : EBUSY;
            }
            if (how == "no look") {
                return hasTried ? ENOENT : EIO;
            }
            return how == "never there" ? ENOENT : 0;
        });
        QVERIFY(hasTried);
        QCOMPARE(result.error, FileActionError::NoPermission);
        checkFailure(result, false);
        QCOMPARE(exists(root() + "/moved/ghost"), how == "moved");
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    DeleteFaultsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_deletefaults.moc"
