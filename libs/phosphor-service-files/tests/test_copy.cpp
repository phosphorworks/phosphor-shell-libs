// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// What a copy makes, and what it leaves after a fault. FileCalls plays the other
// program and the bad disk.

#include "filecalls.h"
#include "trashtest.h"

#include <QCoreApplication>
#include <QFile>
#include <QSignalSpy>
#include <QTest>
#include <QtEndian>

#include <cerrno>
#include <limits>

#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/xattr.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

using List = QByteArrayList;

constexpr qsizetype kMiB = 1024 * 1024;

/// The folder that the files to copy come from.
QByteArray from(const QByteArray& name = {})
{
    return root() + "/source" + (name.isEmpty() ? "" : "/") + name;
}

QByteArray at(const QByteArray& name)
{
    return desktop() + '/' + name;
}

struct stat statOf(const QByteArray& path)
{
    struct stat info{};
    ::lstat(path.constData(), &info);
    return info;
}

mode_t rightsOf(const QByteArray& path)
{
    return modeOf(path) & 07777;
}

bool setTime(const QByteArray& path, time_t seconds, long nanoseconds)
{
    const timespec times[2] = {{0, UTIME_OMIT}, {seconds, nanoseconds}};
    return ::utimensat(AT_FDCWD, path.constData(), times, AT_SYMLINK_NOFOLLOW) == 0;
}

bool hasTime(const QByteArray& path, time_t seconds, long nanoseconds)
{
    const struct stat info = statOf(path);
    return info.st_mtim.tv_sec == seconds && info.st_mtim.tv_nsec == nanoseconds;
}

/// The whole content, also of a large file.
QByteArray all(const QByteArray& path)
{
    QFile file(QFile::decodeName(path));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(no file)");
}

QByteArray pattern(qsizetype size)
{
    QByteArray data(size, Qt::Uninitialized);
    for (qsizetype i = 0; i < size; ++i) {
        data[i] = char((i * 31 + (i >> 12)) & 0xFF);
    }
    return data;
}

bool isPrivate(const QByteArray& name)
{
    return name.startsWith(".phosphor-");
}

/// The hidden name of the copy that runs. For a hook.
QByteArray privateEntry()
{
    for (const QByteArray& name : names(desktop())) {
        if (isPrivate(name)) {
            return name;
        }
    }
    return {};
}

/// Removes a tree of folders "d" that is too deep for a path.
bool removeDeep(const QByteArray& path)
{
    const int top = ::open(path.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    for (;;) {
        const int inner = ::openat(top, "d", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (inner < 0) {
            break;
        }
        ::unlinkat(inner, "end", 0);
        ::renameat(inner, "d", top, "next");
        ::close(inner);
        ::unlinkat(top, "d", AT_REMOVEDIR);
        ::renameat(top, "next", top, "d");
    }
    ::close(top);
    return ::rmdir(path.constData()) == 0;
}

/// The disk has no reflinks, and the kernel does not copy for it. So each part
/// is one pread() and one pwrite().
int onlyReadAndWrite(const Call& call)
{
    return call.function == "ioctl" || call.function == "copy_file_range" ? EOPNOTSUPP : 0;
}

/// An access list that gives one user more than the group has. It names the user
/// of the test, because a container can know no other one.
QByteArray accessList()
{
    const quint32 user = qToLittleEndian(quint32(::getuid()));
    const QByteArray userText = QByteArray(reinterpret_cast<const char*>(&user), sizeof(user)).toHex();
    // Version 2, then: owner rw-, user rw-, group ---, mask rw-, others ---.
    return QByteArray::fromHex("02000000"
                               "01000600ffffffff"
                               "02000600"
                               + userText
                               + "04000000ffffffff"
                                 "10000600ffffffff"
                                 "20000000ffffffff");
}

/// For `FileCalls::setStat()`: a disk that gives each name in the desktop folder its
/// own inode number. When it forgets, a file that nobody has open gets another
/// number at each look.
struct DiskThatNumbersNames
{
    bool forgets = false;
    int looks = 0;

    void operator()(const QByteArray& path, struct statx& info)
    {
        if (path.startsWith(desktop()) && !S_ISDIR(info.stx_mode)) {
            looks += forgets && !isOpen(path) ? 1 : 0;
            info.stx_ino = qHashMulti(1, path, info.stx_ino, isOpen(path) ? 0 : looks);
        }
    }
    static bool isOpen(const QByteArray& path)
    {
        for (int file = 3; file < 200; ++file) {
            if (linkText("/proc/self/fd/" + QByteArray::number(file)) == path) {
                return true;
            }
        }
        return false;
    }
};

} // namespace

class CopyTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Actions> m_actions;

    FileActionResult copy(const List& sources)
    {
        List paths;
        for (const QByteArray& name : sources) {
            paths.append(from(name));
        }
        return m_actions->wait((*m_actions)->copyHere(paths));
    }

    /// Nothing is on the desktop, also no hidden part, and the error is this one.
    void failsWithNothingLeft(const QByteArray& name, FileActionError error, const char* part = "")
    {
        const FileActionResult result = copy({name});
        QVERIFY2(result.error == error, qPrintable(result.reason));
        QVERIFY2(result.reason.contains(QLatin1String("is not copied, because"))
                     && result.reason.contains(QLatin1String(part)),
                 qPrintable(result.reason));
        QCOMPARE(names(desktop()), List());
        QVERIFY(result.fileNames.isEmpty());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, from(name));
        QVERIFY(!(*m_actions)->canUndo());
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(from());
        clear(desktop());
        s_guard->resetDesktop();
        QVERIFY(putFolder(from()));
        m_actions = std::make_unique<Actions>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(from());
        clear(desktop());
    }

    // ── What a copy is ─────────────────────────────────────────────────────

    void fileIsCopied_data()
    {
        QTest::addColumn<qsizetype>("size");
        QTest::addColumn<bool>("isPlain");
        for (const bool isPlain : {false, true}) {
            const char* const way = isPlain ? "read and write" : "kernel";
            QTest::addRow("empty, %s", way) << qsizetype(0) << isPlain;
            QTest::addRow("small, %s", way) << qsizetype(5) << isPlain;
            QTest::addRow("one part, %s", way) << kMiB << isPlain;
            QTest::addRow("parts, %s", way) << 3 * kMiB + 17 << isPlain;
        }
    }

    void fileIsCopied()
    {
        QFETCH(qsizetype, size);
        QFETCH(bool, isPlain);
        const QByteArray data = pattern(size);
        QVERIFY(put(from("a.bin"), data));
        QVERIFY(::chmod(from("a.bin").constData(), 0640) == 0 && setTime(from("a.bin"), 1000000000, 123456789));
        if (isPlain) {
            FileCalls::setHook(onlyReadAndWrite);
        }
        const FileActionResult result = copy({"a.bin"});
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.action, FileAction::Copy);
        QCOMPARE(result.fileNames, List{"a.bin"});
        QCOMPARE(result.count, quint64(1));
        QCOMPARE(names(desktop()), List{"a.bin"});
        QVERIFY(all(at("a.bin")) == data);
        QCOMPARE(rightsOf(at("a.bin")), mode_t(0640));
        QVERIFY(hasTime(at("a.bin"), 1000000000, 123456789));
        QVERIFY(all(from("a.bin")) == data);
    }

    void timeBefore1970()
    {
        QVERIFY(put(from("a")) && setTime(from("a"), -5, 250000000));
        QCOMPARE(copy({"a"}).error, FileActionError::NoError);
        QVERIFY(hasTime(at("a"), -5, 250000000));
    }

    void folderIsCopied()
    {
        QVERIFY(putFolder(from("top/inner/deep")) && put(from("top/inner/deep/x"), "x") && put(from("top/y"), "y")
                && putFolder(from("top/empty")) && putLink(from("top/inner/link"), "../y")
                && putLink(from("top/gone"), "nowhere") && put(from("top/caf\xE9\n"), "name"));
        QVERIFY(::chmod(from("top/inner").constData(), 0555) == 0 && ::chmod(from("top/y").constData(), 0400) == 0
                && ::chmod(from("top/empty").constData(), 01755) == 0);
        QVERIFY(setTime(from("top/inner"), 1000, 1) && setTime(from("top/inner/link"), 2000, 2)
                && setTime(from("top"), 3000, 3));
        const FileActionResult result = copy({"top"});
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(desktop()), List{"top"});
        QCOMPARE(names(at("top")), names(from("top")));
        QCOMPARE(names(at("top/inner")), (List{"deep", "link"}));
        QCOMPARE(content(at("top/inner/deep/x")), QByteArray("x"));
        QCOMPARE(content(at("top/caf\xE9\n")), QByteArray("name"));
        QCOMPARE(linkText(at("top/inner/link")), QByteArray("../y"));
        QCOMPARE(linkText(at("top/gone")), QByteArray("nowhere"));
        QCOMPARE(rightsOf(at("top/inner")), mode_t(0555));
        QCOMPARE(rightsOf(at("top/y")), mode_t(0400));
        QCOMPARE(rightsOf(at("top/empty")), mode_t(01755));
        QVERIFY(hasTime(at("top/inner"), 1000, 1) && hasTime(at("top/inner/link"), 2000, 2)
                && hasTime(at("top"), 3000, 3));
    }

    /// The link is copied, and its target outside is not.
    void linkIsCopiedAsALink()
    {
        QVERIFY(putFolder(from("folder")) && put(from("folder/x"), "x") && putLink(from("link"), from("folder")));
        QCOMPARE(copy({"link"}).error, FileActionError::NoError);
        QVERIFY(S_ISLNK(modeOf(at("link"))));
        QCOMPARE(linkText(at("link")), from("folder"));
    }

    void deepFolderIsCopied()
    {
        // More levels than a process can have open files, with a path that no
        // call takes.
        QVERIFY(putFolder(from("deep")));
        int folder = ::open(from("deep").constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        constexpr int levels = 3000;
        for (int i = 0; i < levels; ++i) {
            QVERIFY(::mkdirat(folder, "d", 0700) == 0);
            const int next = ::openat(folder, "d", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            ::close(folder);
            folder = next;
        }
        ::close(::openat(folder, "end", O_WRONLY | O_CREAT | O_CLOEXEC, 0600));
        ::close(folder);
        const FileActionResult result = copy({"deep"});
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        folder = ::open(at("deep").constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        for (int i = 0; i < levels; ++i) {
            const int next = ::openat(folder, "d", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            ::close(folder);
            folder = next;
        }
        const bool isWhole = ::faccessat(folder, "end", F_OK, 0) == 0;
        ::close(folder);
        QVERIFY(removeDeep(from("deep")) && removeDeep(at("deep")));
        QVERIFY(isWhole);
    }

    void holesStayHoles_data()
    {
        QTest::addColumn<bool>("isPlain");
        QTest::newRow("kernel") << false;
        QTest::newRow("read and write") << true;
    }

    void holesStayHoles()
    {
        QFETCH(bool, isPlain);
        const int file = ::open(from("holes").constData(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
        constexpr off_t size = 64 * kMiB;
        QVERIFY(::pwrite(file, "middle", 6, 20 * kMiB) == 6 && ::ftruncate(file, size) == 0);
        ::close(file);
        QVERIFY(statOf(from("holes")).st_blocks * 512 < kMiB);
        if (isPlain) {
            FileCalls::setHook(onlyReadAndWrite);
        }
        QSignalSpy progress(&**m_actions, &FileActions::transferProgress);
        QCOMPARE(copy({"holes"}).error, FileActionError::NoError);
        const auto last = progress.constLast().at(0).value<FileTransferProgress>();
        QCOMPARE(last.bytesDone, quint64(size));
        if (isPlain) { // else the disk can share the whole file
            QVERIFY(last.bytesCopied >= 6 && last.bytesCopied < quint64(kMiB));
        }
        const struct stat info = statOf(at("holes"));
        QCOMPARE(info.st_size, size);
        QVERIFY2(info.st_blocks * 512 < kMiB, qPrintable(QString::number(info.st_blocks)));
        QVERIFY(all(at("holes")) == all(from("holes")));
    }

    /// The disk of the test folder decides if this test runs.
    void diskSharesTheBlocks()
    {
        QVERIFY(put(from("a"), pattern(3 * kMiB)) && put(from("probe")));
        const int source = ::open(from("a").constData(), O_RDONLY | O_CLOEXEC);
        const int probe = ::open(from("probe").constData(), O_WRONLY | O_CLOEXEC);
        const bool canShare = ::ioctl(probe, FICLONE, source) == 0;
        ::close(source);
        ::close(probe);
        if (!canShare) {
            QSKIP("the disk has no reflinks");
        }
        int parts = 0;
        FileCalls::setHook([&parts](const Call& call) {
            parts += call.function == "copy_file_range" || call.function == "pwrite" ? 1 : 0;
            return 0;
        });
        QCOMPARE(copy({"a"}).error, FileActionError::NoError);
        QCOMPARE(parts, 0);
        QVERIFY(all(at("a")) == pattern(3 * kMiB));
    }

    // ── Rights and attributes ──────────────────────────────────────────────

    /// The sandbox of Nix refuses these bits. A row of rightsNeverGetWider() runs there too.
    void setuidIsNotCopied()
    {
        QVERIFY(put(from("a")));
        if (::chmod(from("a").constData(), 06755) != 0) {
            QCOMPARE(errno, EPERM);
            QSKIP("no file can get setuid here");
        }
        QCOMPARE(copy({"a"}).error, FileActionError::NoError);
        QCOMPARE(rightsOf(at("a")), mode_t(0755));
    }

    /// A folder with setgid gives its group to each new folder in it, and the bit too.
    void newFolderKeepsTheSetgidOfItsFolder()
    {
        QVERIFY(putFolder(from("top")) && ::chmod(from("top").constData(), 0755) == 0);
        if (::chmod(desktop().constData(), 02755) != 0) {
            QCOMPARE(errno, EPERM);
            QSKIP("no folder can get setgid here");
        }
        QCOMPARE(copy({"top"}).error, FileActionError::NoError);
        QCOMPARE(rightsOf(at("top")), mode_t(02755));
    }

    void rightsNeverGetWider_data()
    {
        QTest::addColumn<mode_t>("rights");
        QTest::addColumn<bool>("isOtherUser");
        QTest::addColumn<bool>("isOtherGroup");
        QTest::addColumn<mode_t>("expected");
        QTest::newRow("same user and group") << mode_t(0664) << false << false << mode_t(0664);
        // The group of the copy is another one.
        QTest::newRow("group can write") << mode_t(0664) << false << true << mode_t(0644);
        QTest::newRow("group can read") << mode_t(0640) << false << true << mode_t(0600);
        QTest::newRow("group can nothing") << mode_t(0604) << false << true << mode_t(0600);
        QTest::newRow("setuid and setgid") << mode_t(06755) << false << false << mode_t(0755);
        QTest::newRow("file of another user") << mode_t(0044) << true << false << mode_t(0444);
    }

    void rightsNeverGetWider()
    {
        QFETCH(mode_t, rights);
        QFETCH(bool, isOtherUser);
        QFETCH(bool, isOtherGroup);
        QFETCH(mode_t, expected);
        QVERIFY(put(from("a"), "text"));
        const QByteArray source = from("a");
        FileCalls::setStat([=](const QByteArray& path, struct statx& info) {
            if (path == source) {
                info.stx_mode = S_IFREG | rights;
                info.stx_uid += isOtherUser ? 1 : 0;
                info.stx_gid += isOtherGroup ? 1 : 0;
            }
        });
        QCOMPARE(copy({"a"}).error, FileActionError::NoError);
        QCOMPARE(rightsOf(at("a")), expected);
    }

    /// Nobody else can read a copy that is not complete.
    void incompleteCopyIsPrivate()
    {
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("a"), "text"));
        QVERIFY(::chmod(from("a").constData(), 0666) == 0 && ::chmod(from("top").constData(), 0777) == 0);
        QList<mode_t> rights;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "ioctl") {
                rights.append(rightsOf(at(privateEntry())));
            }
            return 0;
        });
        QCOMPARE(copy({"a", "top"}).error, FileActionError::NoError);
        QCOMPARE(rights, (QList<mode_t>{0600, 0700}));
        QCOMPARE(rightsOf(at("a")), mode_t(0666));
        QCOMPARE(rightsOf(at("top")), mode_t(0777));
    }

    /// The user takes rights away while the content is copied. The copy never has
    /// more than the source had at one of both times.
    void rightsThatChangeDuringTheCopy_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<mode_t>("before");
        QTest::addColumn<mode_t>("after");
        QTest::addColumn<mode_t>("expected");
        QTest::newRow("file, less") << QByteArray("a") << mode_t(0644) << mode_t(0600) << mode_t(0600);
        QTest::newRow("file, more") << QByteArray("a") << mode_t(0600) << mode_t(0644) << mode_t(0600);
        QTest::newRow("folder, less") << QByteArray("top") << mode_t(0755) << mode_t(0700) << mode_t(0700);
        QTest::newRow("folder, more") << QByteArray("top") << mode_t(0700) << mode_t(0755) << mode_t(0700);
        QTest::newRow("folder in it") << QByteArray("top/in") << mode_t(0755) << mode_t(0700) << mode_t(0700);
    }

    void rightsThatChangeDuringTheCopy()
    {
        QFETCH(QByteArray, name);
        QFETCH(mode_t, before);
        QFETCH(mode_t, after);
        QFETCH(mode_t, expected);
        QVERIFY(putFolder(from("top/in")) && put(from("top/in/x"), "x") && put(from("a"), "a"));
        QVERIFY(::chmod(from(name).constData(), before) == 0);
        FileCalls::setHook([=](const Call& call) {
            if (call.function == "copy_file_range") {
                ::chmod(from(name).constData(), after);
            }
            return call.function == "ioctl" ? EOPNOTSUPP : 0;
        });
        const FileActionResult result = copy({name.split('/')[0]});
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(rightsOf(at(name)), expected);
    }

    void accessListThatChangesDuringTheCopy_data()
    {
        QTest::addColumn<bool>("isThereFirst");
        QTest::newRow("comes") << false;
        QTest::newRow("goes") << true;
    }

    void accessListThatChangesDuringTheCopy()
    {
        QFETCH(bool, isThereFirst);
        QVERIFY(put(from("a"), "text") && ::chmod(from("a").constData(), 0660) == 0 && put(from("test")));
        const QByteArray list = accessList();
        if (::setxattr(from("test").constData(), "system.posix_acl_access", list.constData(), size_t(list.size()), 0)
            != 0) {
            QSKIP("the disk has no access lists");
        }
        const auto setList = [list] {
            return ::setxattr(from("a").constData(), "system.posix_acl_access", list.constData(), size_t(list.size()),
                              0)
                == 0;
        };
        QVERIFY(!isThereFirst || setList());
        FileCalls::setHook([=](const Call& call) {
            if (call.function == "copy_file_range" && isThereFirst) {
                ::removexattr(from("a").constData(), "system.posix_acl_access");
                ::chmod(from("a").constData(), 0660);
            } else if (call.function == "copy_file_range") {
                setList();
            }
            return call.function == "ioctl" ? EOPNOTSUPP : 0;
        });
        QCOMPARE(copy({"a"}).error, FileActionError::NoError);
        QCOMPARE(rightsOf(at("a")), mode_t(0600));
    }

    void attributesAreCopied()
    {
        QVERIFY(put(from("a"), "text"));
        if (::setxattr(from("a").constData(), "user.tag", "blue", 4, 0) != 0) {
            QSKIP("the disk has no attributes");
        }
        QCOMPARE(copy({"a"}).error, FileActionError::NoError);
        char value[8] = {};
        QCOMPARE(::getxattr(at("a").constData(), "user.tag", value, sizeof(value)), ssize_t(4));
        QCOMPARE(QByteArray(value), QByteArray("blue"));
    }

    /// The bits of the group are the most that the list gives, and not the right
    /// of the group.
    void accessListGivesNoWiderRights()
    {
        QVERIFY(put(from("a"), "text"));
        const QByteArray list = accessList();
        if (::setxattr(from("a").constData(), "system.posix_acl_access", list.constData(), size_t(list.size()), 0)
            != 0) {
            QSKIP("the disk has no access lists");
        }
        QCOMPARE(rightsOf(from("a")), mode_t(0660));
        QCOMPARE(copy({"a"}).error, FileActionError::NoError);
        QCOMPARE(rightsOf(at("a")), mode_t(0600));
    }

    // ── What cannot be copied ──────────────────────────────────────────────

    void specialFilesAreNotOpened_data()
    {
        QTest::addColumn<bool>("isInside");
        QTest::addColumn<bool>("isSocket");
        QTest::newRow("pipe") << false << false;
        QTest::newRow("pipe in a folder") << true << false;
        QTest::newRow("socket") << false << true;
        QTest::newRow("socket in a folder") << true << true;
    }

    void specialFilesAreNotOpened()
    {
        QFETCH(bool, isInside);
        QFETCH(bool, isSocket);
        QVERIFY(putFolder(from("top")) && put(from("top/a"), "text"));
        const QByteArray name = isInside ? "top/s" : "s";
        if (isSocket) {
            sockaddr_un address{.sun_family = AF_UNIX, .sun_path = {}};
            // A socket takes only a short path.
            const int folder = ::open(from().constData(), O_PATH | O_DIRECTORY | O_CLOEXEC);
            const QByteArray path = "/proc/self/fd/" + QByteArray::number(folder) + '/' + name;
            QVERIFY(path.size() < qsizetype(sizeof(address.sun_path)));
            qstrcpy(address.sun_path, path.constData());
            const int file = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            QCOMPARE(::bind(file, reinterpret_cast<const sockaddr*>(&address), sizeof(address)), 0);
            ::close(file);
            ::close(folder);
        } else {
            QCOMPARE(::mkfifo(from(name).constData(), 0600), 0);
        }
        failsWithNothingLeft(isInside ? "top" : "s", FileActionError::SpecialFile,
                             isInside ? "\"top/s\"" : "a pipe, a socket or a device");
    }

    void deviceIsNotOpened()
    {
        bool isOpened = false;
        FileCalls::setHook([&](const Call& call) {
            isOpened = isOpened || (call.function == "openat" && call.from.startsWith("/proc/self/fd/"));
            return 0;
        });
        const FileActionResult result = m_actions->wait((*m_actions)->copyHere({"/dev/null"}));
        QCOMPARE(result.error, FileActionError::SpecialFile);
        QVERIFY(!isOpened);
        QCOMPARE(names(desktop()), List());
    }

    /// A pipe takes the name of the file just after the look at it.
    void pipeThatTakesTheNameDoesNotHang()
    {
        QVERIFY(put(from("a"), "text"));
        const QByteArray path = from("a");
        FileCalls::setHook([=, isDone = false, looks = 0](const Call& call) mutable {
            // The count opens the name, then the transfer, and then the copy. No other call uses it.
            looks += call.function == "openat" && call.from == "a" ? 1 : 0;
            if (!isDone && call.function == "openat" && (looks == 4 || call.from.startsWith("/proc/self/fd/"))) {
                isDone = true;
                ::unlink(path.constData());
                ::mkfifo(path.constData(), 0600);
            }
            return 0;
        });
        QCOMPARE(copy({"a"}).error, FileActionError::NoError);
        QCOMPARE(content(at("a")), QByteArray("text")); // the file that was there
    }

    void folderIntoItself_data()
    {
        QTest::addColumn<QByteArray>("target");
        QTest::newRow("itself") << QByteArray("/top");
        QTest::newRow("below") << QByteArray("/top/inner/deep");
        QTest::newRow("through a link") << QByteArray("/link");
        QTest::newRow("dots") << QByteArray("/other/../top/inner");
    }

    void folderIntoItself()
    {
        QFETCH(QByteArray, target);
        QVERIFY(putFolder(at("top/inner/deep")) && put(at("top/x"), "x") && putFolder(at("other"))
                && putLink(at("link"), at("top/inner")));
        const FileActionResult result = m_actions->wait((*m_actions)->copyTo({"top"}, desktop() + target));
        QVERIFY2(result.error == FileActionError::IntoItself, qPrintable(result.reason));
        QCOMPARE(names(desktop()), (List{"link", "other", "top"}));
        QCOMPARE(names(at("top")), (List{"inner", "x"}));
        QCOMPARE(names(at("top/inner")), List{"deep"});
        QCOMPARE(names(at("top/inner/deep")), List());
    }

    /// The target folder moves into the source after the count.
    void folderIntoItselfInARace()
    {
        QVERIFY(putFolder(from("top/a")) && putFolder(at("t")));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "mkdirat") {
                isDone = true;
                ::rename(at("t").constData(), from("top/a/t").constData()); // "a" is not read yet
            }
            return 0;
        });
        const FileActionResult result = m_actions->wait((*m_actions)->copyTo({"../source/top"}, at("t")));
        QCOMPARE(result.error, FileActionError::InvalidName); // a name is no path
        s_guard->setDesktopValue("$HOME/../source");
        (*m_actions)->setFolder(QFile::decodeName(from()));
        const FileActionResult second = m_actions->wait((*m_actions)->copyTo({"top"}, at("t")));
        QVERIFY2(second.error == FileActionError::IntoItself, qPrintable(second.reason));
        QCOMPARE(names(from("top/a/t")), List());
    }

    void otherMountIsNotEntered()
    {
        QVERIFY(putFolder(from("top/usb")) && put(from("top/usb/x"), "x"));
        FileCalls::setDisks({{from("top/usb"), 77}});
        failsWithNothingLeft("top", FileActionError::OtherMount, "\"top/usb\"");
    }

    void missingRight_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::newRow("file") << QByteArray("top/x");
        QTest::newRow("folder") << QByteArray("top/inner");
    }

    /// The hook refuses the calls, because root has each right.
    void missingRight()
    {
        QFETCH(QByteArray, name);
        QVERIFY(putFolder(from("top/inner")) && put(from("top/x"), "x") && put(from("top/a"), "a"));
        FileCalls::setHook([name](const Call& call) {
            return call.function == "openat" && call.folder + '/' + call.from == from(name) ? EACCES : 0;
        });
        failsWithNothingLeft("top", FileActionError::NoPermission, name.constData());
    }

    void targetWithNoRight()
    {
        QVERIFY(put(from("a"), "a"));
        FileCalls::setHook([](const Call& call) {
            return call.function == "openat" && call.folder == desktop() && !call.to.isEmpty() ? EACCES : 0;
        });
        failsWithNothingLeft("a", FileActionError::NoPermission, "write");
    }

    void invalidPaths()
    {
        const List paths{"", "a", "/", "..", from("x") + "/..", "/a\0b", QByteArray("/a\0b", 4)};
        QVERIFY(putFolder(from("x")));
        const FileActionResult result = m_actions->wait((*m_actions)->copyHere(paths));
        QCOMPARE(result.failures.size(), 7);
        for (const FileActionFailure& failure : result.failures) {
            // "/a" is a good path that names nothing.
            QCOMPARE(failure.error,
                     failure.fileName == "/a" ? FileActionError::SourceMissing : FileActionError::InvalidName);
        }
        QCOMPARE(names(desktop()), List());
    }

    void slashAtTheEndIsNoName()
    {
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x"));
        const FileActionResult result = m_actions->wait((*m_actions)->copyHere({from("top") + "//"}));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(content(at("top/x")), QByteArray("x"));
    }

    void unusableTarget()
    {
        QVERIFY(put(at("a"), "a") && put(at("file"), "x"));
        for (const auto& [path, state] :
             QList<std::pair<QByteArray, FolderState>>{{"", FolderState::Missing},
                                                       {"relative", FolderState::Missing},
                                                       {at("gone"), FolderState::Missing},
                                                       {at("file"), FolderState::NotAFolder}}) {
            const FileActionResult result = m_actions->wait((*m_actions)->copyTo({"a"}, path));
            QCOMPARE(result.error, FileActionError::FolderUnusable);
            QCOMPARE(result.folderState, state);
        }
        QCOMPARE(names(desktop()), (List{"a", "file"}));
    }

    // ── Faults in the middle ───────────────────────────────────────────────

    /// The call with this number fails, for a file and for a folder.
    void faultLeavesNothing_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<int>("errorNumber");
        QTest::addColumn<int>("number");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("full disk") << QByteArray("pwrite") << ENOSPC << 2 << FileActionError::DiskFull;
        QTest::newRow("quota") << QByteArray("pwrite") << EDQUOT << 1 << FileActionError::DiskFull;
        QTest::newRow("full disk at the end") << QByteArray("close") << ENOSPC << 1 << FileActionError::DiskFull;
        QTest::newRow("full disk in the kernel")
            << QByteArray("copy_file_range") << ENOSPC << 2 << FileActionError::DiskFull;
        QTest::newRow("too large") << QByteArray("pwrite") << EFBIG << 2 << FileActionError::TooLarge;
        QTest::newRow("read error") << QByteArray("pread") << EIO << 2 << FileActionError::OtherError;
        QTest::newRow("disk goes away") << QByteArray("pread") << ENODEV << 1 << FileActionError::OtherError;
        QTest::newRow("target goes away") << QByteArray("pwrite") << EIO << 2 << FileActionError::OtherError;
        QTest::newRow("read-only disk") << QByteArray("fchmod") << EROFS << 1 << FileActionError::ReadOnlyDisk;
        QTest::newRow("no name") << QByteArray("renameat2") << EIO << 2 << FileActionError::OtherError;
        QTest::newRow("full disk at the name") << QByteArray("renameat2") << ENOSPC << 2 << FileActionError::DiskFull;
    }

    void faultLeavesNothing()
    {
        QFETCH(QByteArray, function);
        QFETCH(int, errorNumber);
        QFETCH(int, number);
        QFETCH(FileActionError, expected);
        QVERIFY(putFolder(from("top/inner")) && put(from("top/inner/x"), pattern(3 * kMiB))
                && put(from("x"), pattern(3 * kMiB)));
        QVERIFY(::chmod(from("top/inner").constData(), 0500) == 0);
        for (const char* const name : {"x", "top"}) {
            FileCalls::setHook([=, count = 0](const Call& call) mutable {
                const bool isOnDesktop = call.folder.startsWith(desktop());
                const bool isIt = call.function == function && (isOnDesktop || function == "pread")
                    && !(function == "fchmod" && call.folder.isEmpty());
                if (isIt && ++count == number) {
                    return errorNumber;
                }
                if (function == "copy_file_range") {
                    return call.function == "ioctl" ? EOPNOTSUPP : 0;
                }
                return onlyReadAndWrite(call);
            });
            failsWithNothingLeft(name, expected);
            if (QTest::currentTestFailed()) {
                return;
            }
        }
        QVERIFY(all(from("x")) == pattern(3 * kMiB));
    }

    /// The other entries of the call would fail too, so nothing is tried.
    void fullDiskEndsTheCall()
    {
        for (const char* const name : {"a", "b", "c", "d"}) {
            QVERIFY(put(from(name), name));
        }
        int made = 0;
        FileCalls::setHook([&made](const Call& call) {
            made += call.function == "openat" && isPrivate(call.to) ? 1 : 0;
            return call.function == "pwrite" && made == 2 ? ENOSPC : onlyReadAndWrite(call);
        });
        const FileActionResult result = copy({"a", "b", "c", "d"});
        QCOMPARE(result.error, FileActionError::DiskFull);
        QCOMPARE(result.fileNames, List{"a"});
        QCOMPARE(result.failures.size(), 3);
        QCOMPARE(result.failures[2].fileName, from("d"));
        QCOMPARE(result.failures[2].error, FileActionError::DiskFull);
        QCOMPARE(made, 2);
        QCOMPARE(names(desktop()), List{"a"});
    }

    /// Another fault concerns only its entry.
    void oneFailureDoesNotStopTheOthers()
    {
        QVERIFY(put(from("a"), "a") && put(from("c"), "c"));
        const FileActionResult result = copy({"a", "b", "c"});
        QCOMPARE(result.error, FileActionError::SourceMissing);
        QCOMPARE(result.fileNames, (List{"a", "c"}));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(names(desktop()), (List{"a", "c"}));
    }

    void fileThatDisappears_data()
    {
        QTest::addColumn<bool>("isAllGone");
        QTest::addColumn<FileActionError>("error");
        QTest::addColumn<QString>("reason");
        QTest::newRow("only its files") << false << FileActionError::ChangedSince
                                        << QStringLiteral("another program changed \"top/");
        QTest::newRow("the folder too") << true << FileActionError::SourceMissing
                                        << QStringLiteral("is not there any more");
    }

    void fileThatDisappears()
    {
        QFETCH(bool, isAllGone);
        QFETCH(FileActionError, error);
        QFETCH(QString, reason);
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y"));
        FileCalls::setHook([isAllGone](const Call& call) {
            if (call.function == "mkdirat") {
                ::unlink(from("top/x").constData());
                ::unlink(from("top/y").constData());
                if (isAllGone) {
                    ::rmdir(from("top").constData());
                }
            }
            return 0;
        });
        // Its list is read before the first folder is made.
        failsWithNothingLeft("top", error, qPrintable(reason));
    }

    void fileThatChanges_data()
    {
        QTest::addColumn<QByteArray>("change");
        QTest::newRow("grows") << QByteArray("grow");
        QTest::newRow("gets shorter") << QByteArray("cut");
        QTest::newRow("same size") << QByteArray("write");
    }

    void fileThatChanges()
    {
        QFETCH(QByteArray, change);
        QVERIFY(put(from("a"), pattern(3 * kMiB)) && setTime(from("a"), 1000, 0));
        const QByteArray path = from("a");
        FileCalls::setHook([=, count = 0](const Call& call) mutable {
            if (call.function == "pread" && ++count == 2) {
                const int file = ::open(path.constData(), O_WRONLY | O_CLOEXEC);
                const bool isDone = change == "cut" ? ::ftruncate(file, 10) == 0
                                                    : ::pwrite(file, "new", 3, change == "grow" ? 3 * kMiB : 0) == 3;
                ::close(file);
                return isDone ? 0 : EIO;
            }
            return onlyReadAndWrite(call);
        });
        failsWithNothingLeft("a", FileActionError::ChangedSince, "changed");
    }

    /// Each part gives more to read. The copy ends at the size of the start.
    void fileThatGrowsHasAnEnd()
    {
        QVERIFY(put(from("log"), pattern(kMiB)));
        const QByteArray path = from("log");
        int reads = 0;
        FileCalls::setHook([&, path](const Call& call) {
            if (call.function == "pread") {
                ++reads;
                const int file = ::open(path.constData(), O_WRONLY | O_APPEND | O_CLOEXEC);
                const ssize_t written = ::write(file, pattern(kMiB).constData(), kMiB);
                ::close(file);
                return written == kMiB && reads < 50 ? 0 : EIO;
            }
            return onlyReadAndWrite(call);
        });
        failsWithNothingLeft("log", FileActionError::ChangedSince);
        QCOMPARE(reads, 1);
    }

    void fileOfTheKernelWithNoSize()
    {
        const FileActionResult result = m_actions->wait((*m_actions)->copyHere({"/proc/version"}));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QVERIFY(content(at("version")).startsWith("Linux version"));
        QCOMPARE(content(at("version")), all("/proc/version"));
    }

    void fileWithNoEnd()
    {
        QVERIFY(put(from("a"), pattern(kMiB)));
        const QByteArray path = from("a");
        FileCalls::setStat([path](const QByteArray& of, struct statx& info) {
            info.stx_size = of == path ? 0 : info.stx_size;
        });
        const int file = ::open(path.constData(), O_WRONLY | O_CLOEXEC);
        QVERIFY(::ftruncate(file, 80 * kMiB) == 0);
        ::close(file);
        failsWithNothingLeft("a", FileActionError::TooLarge, "no end");
    }

    /// Another program moves the folder in which the work is. ".." is then a
    /// folder that does not belong to the copy.
    void folderThatMovesAwayStopsTheCopy_data()
    {
        QTest::addColumn<bool>("isSource");
        QTest::newRow("source") << true;
        QTest::newRow("copy") << false;
    }

    void folderThatMovesAwayStopsTheCopy()
    {
        QFETCH(bool, isSource);
        QVERIFY(putFolder(from("top/inner")) && put(from("top/inner/x"), "x") && putFolder(from("other"))
                && put(from("other/precious"), "text"));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            const bool isInSource = call.folder.startsWith(from());
            // Only in the copy: the count goes up from the source first.
            if (!isDone && call.function == "openat" && call.from == ".." && isInSource == isSource
                && !privateEntry().isEmpty()) {
                isDone = true;
                ::rename(call.folder.constData(), from("other/moved").constData());
            }
            return 0;
        });
        const FileActionResult result = copy({"top"});
        QVERIFY2(result.error == FileActionError::ChangedSince, qPrintable(result.reason));
        QCOMPARE(names(desktop()), List());
        QCOMPARE(names(from("other")), (List{"moved", "precious"}));
        QCOMPARE(content(from("other/moved/x")), QByteArray("x"));
        QCOMPARE(content(from("other/precious")), QByteArray("text"));
    }

    // ── The hidden name ────────────────────────────────────────────────────

    /// A failed copy leaves alone what another program put into its folder.
    void failureRemovesOnlyItsOwnFiles()
    {
        QVERIFY(putFolder(from("top/inner")) && put(from("top/inner/x"), "x") && put(from("top/y"), "y"));
        QVERIFY(::chmod(from("top/inner").constData(), 0555) == 0);
        FileCalls::setHook([](const Call& call) {
            if (call.function == "renameat2" && call.to == "top") {
                const QByteArray folder = at(privateEntry());
                ::chmod(QByteArray(folder + "/inner").constData(), 0700);
                put(folder + "/inner/foreign", "precious");
                // An editor saves a file with a new one in its place.
                put(folder + "/y.new", "edited");
                ::rename(QByteArray(folder + "/y.new").constData(), QByteArray(folder + "/y").constData());
                return EIO;
            }
            return 0;
        });
        const FileActionResult result = copy({"top"});
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(names(desktop()).size(), 1);
        const QByteArray left = names(desktop())[0];
        QVERIFY(isPrivate(left) && left.endsWith(" top"));
        QVERIFY2(result.reason.contains(QString::fromUtf8(left)), qPrintable(result.reason));
        QCOMPARE(names(at(left)), (List{"inner", "y"}));
        QCOMPARE(content(at(left + "/y")), QByteArray("edited"));
        QCOMPARE(names(at(left + "/inner")), List{"foreign"});
        QCOMPARE(content(at(left + "/inner/foreign")), QByteArray("precious"));
    }

    /// Another entry has the hidden name when the copy fails.
    void replacedHiddenEntryStays()
    {
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([](const Call& call) {
            if (call.function == "renameat2" && call.to == "a") {
                const QByteArray path = at(privateEntry());
                put(path + ".new", "precious");
                ::rename(QByteArray(path + ".new").constData(), path.constData());
                return EIO;
            }
            return 0;
        });
        QCOMPARE(copy({"a"}).error, FileActionError::OtherError);
        QCOMPARE(names(desktop()).size(), 1);
        QCOMPARE(content(at(names(desktop())[0])), QByteArray("precious"));
    }

    /// The removal steps over what it cannot take.
    void foreignEntriesDoNotStopTheRemoval()
    {
        QVERIFY(putFolder(from("top")));
        for (int i = 0; i < 20; ++i) {
            QVERIFY(put(from("top/" + QByteArray::number(i)), "x"));
        }
        // Before and after the files of the copy, because each disk lists them in
        // another order.
        const auto putForeign = [](const QByteArray& number) {
            const QByteArray folder = at(privateEntry());
            ::mkfifo(QByteArray(folder + "/pipe" + number).constData(), 0600);
            putFolder(folder + "/locked" + number);
            ::chmod(QByteArray(folder + "/locked" + number).constData(), 0);
        };
        FileCalls::setHook([putForeign, isFirst = true](const Call& call) mutable {
            if (isFirst && call.function == "openat" && !call.to.isEmpty() && isPrivate(privateEntry())) {
                isFirst = false;
                putForeign("1");
            } else if (call.function == "renameat2" && call.to == "top") {
                putForeign("2");
                return EIO;
            }
            return 0;
        });
        const FileActionResult result = copy({"top"});
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(names(desktop()).size(), 1);
        const QByteArray left = names(desktop())[0];
        QCOMPARE(names(at(left)), (List{"locked1", "locked2", "pipe1", "pipe2"}));
        QVERIFY2(result.reason.contains(QString::fromUtf8(left)), qPrintable(result.reason));
    }

    /// Another program puts its own folder at the hidden name, between the call
    /// that makes the folder of the copy and the call that opens it.
    void foreignFolderWithTheHiddenName_data()
    {
        QTest::addColumn<bool>("isTop");
        QTest::addColumn<bool>("isFull");
        QTest::addColumn<bool>("isOtherUser");
        QTest::newRow("with a file") << true << true << false;
        QTest::newRow("of another user") << true << false << true;
        QTest::newRow("inside, with a file") << false << true << false;
        QTest::newRow("inside, of another user") << false << false << true;
    }

    void foreignFolderWithTheHiddenName()
    {
        QFETCH(bool, isTop);
        QFETCH(bool, isFull);
        QFETCH(bool, isOtherUser);
        QVERIFY(putFolder(from("top/in")) && put(from("top/in/secret"), "secret"));
        QByteArray foreign;
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            const bool isIt = isTop ? isPrivate(call.from) : call.from == "in" && call.folder.startsWith(desktop());
            if (!isDone && call.function == "openat" && isIt) {
                isDone = true;
                foreign = call.folder + '/' + call.from;
                ::rename(foreign.constData(), from("moved").constData());
                putFolder(foreign, 0755);
                if (isFull) {
                    put(foreign + "/precious", "text");
                }
            }
            return 0;
        });
        FileCalls::setStat([&](const QByteArray& path, struct statx& info) {
            info.stx_uid += isOtherUser && path == foreign ? 1 : 0;
        });
        const FileActionResult result = copy({"top"});
        QVERIFY2(result.error == FileActionError::ChangedSince, qPrintable(result.reason));
        QVERIFY(exists(foreign));
        QCOMPARE(names(foreign), isFull ? List{"precious"} : List());
        QCOMPARE(rightsOf(foreign), mode_t(0755));
        QCOMPARE(names(from("moved")), List());
    }

    /// FAT shows the same owner and the same rights for each entry, and it refuses
    /// other rights. An access list of the target folder can do the same.
    void diskWithNoRights_data()
    {
        QTest::addColumn<bool>("fakesOwner");
        QTest::addColumn<uint>("file");
        QTest::addColumn<uint>("folder");
        QTest::addColumn<int>("refusal");
        QTest::newRow("owner") << true << 0600u << 0700u << 0;
        QTest::newRow("masks 0133 and 0022") << false << 0644u << 0755u << EPERM;
        QTest::newRow("masks 0137 and 0027") << false << 0640u << 0750u << EPERM;
        QTest::newRow("only folders") << false << 0600u << 0755u << EOPNOTSUPP;
        QTest::newRow("both") << true << 0640u << 0750u << EPERM;
    }

    void diskWithNoRights()
    {
        QFETCH(bool, fakesOwner);
        QFETCH(uint, file);
        QFETCH(uint, folder);
        QFETCH(int, refusal);
        QVERIFY(putFolder(from("top/in")) && put(from("top/in/x"), "x"));
        FileCalls::setHook([=](const Call& call) {
            return call.function == "fchmod" && call.folder.startsWith(desktop()) ? refusal : 0;
        });
        FileCalls::setStat([=](const QByteArray& path, struct statx& info) {
            if (path.startsWith(desktop())) {
                info.stx_uid += fakesOwner ? 1 : 0;
                info.stx_mode = (info.stx_mode & S_IFMT) | (S_ISDIR(info.stx_mode) ? folder : file);
            }
        });
        const FileActionResult result = copy({"top"});
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(desktop()), List{"top"});
        QCOMPARE(content(at("top/in/x")), QByteArray("x"));
    }

    /// The disk can give a new folder more rights than the copy asked for.
    void newFolderIsPrivateBeforeItGetsAFile()
    {
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x"));
        mode_t atFirst = 0;
        mode_t rights = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "openat" && isPrivate(call.from)) {
                atFirst = rightsOf(at(call.from));
                ::chmod(at(call.from).constData(), 0777);
            } else if (call.function == "openat" && call.to == "x") {
                rights = rightsOf(call.folder);
            }
            return 0;
        });
        const FileActionResult result = copy({"top"});
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(atFirst, mode_t(0700));
        QCOMPARE(rights, mode_t(0700));
    }

    /// The look at the new folder fails, so nobody knows whose it is. An empty one
    /// can go.
    void newFolderThatCannotBeChecked_data()
    {
        QTest::addColumn<bool>("isTop");
        QTest::addColumn<int>("errorNumber");
        QTest::addColumn<bool>("stays");
        QTest::newRow("no descriptor") << true << EMFILE << false;
        QTest::newRow("bad disk") << true << EIO << false;
        QTest::newRow("bad disk that keeps it") << true << EIO << true;
        QTest::newRow("inside") << false << EMFILE << false;
    }

    void newFolderThatCannotBeChecked()
    {
        QFETCH(bool, isTop);
        QFETCH(int, errorNumber);
        QFETCH(bool, stays);
        QVERIFY(putFolder(from("top/in")) && put(from("top/in/x"), "x"));
        FileCalls::setHook([=, opened = 0](const Call& call) mutable {
            const bool isLook =
                call.function == "openat" && call.from == "." && call.folder.startsWith(at(".phosphor-"));
            if (isLook && ++opened == (isTop ? 1 : 2)) {
                return errorNumber;
            }
            return stays && call.function == "unlinkat" ? EIO : 0;
        });
        const FileActionResult result = copy({"top"});
        QVERIFY2(result.error == FileActionError::OtherError, qPrintable(result.reason));
        QCOMPARE(names(desktop()).size(), stays ? 1 : 0);
        if (stays) {
            QVERIFY2(result.reason.contains(QString::fromUtf8(names(desktop())[0])), qPrintable(result.reason));
        }
    }

    /// The file that tells which owner the disk shows cannot be removed.
    void testFileThatStaysIsNamed_data()
    {
        QTest::addColumn<bool>("fails");
        QTest::newRow("complete") << false;
        QTest::newRow("failed") << true;
    }

    void testFileThatStaysIsNamed()
    {
        QFETCH(bool, fails);
        QVERIFY(putFolder(from("top/in")) && put(from("top/in/x"), "x"));
        FileCalls::setHook([=](const Call& call) {
            if (call.function == "unlinkat" && isPrivate(call.from) && S_ISREG(modeOf(at(call.from)))) {
                return EIO;
            }
            return fails && call.function == "openat" && call.to == "x" ? ENOSPC : 0;
        });
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            info.stx_uid += path.startsWith(desktop()) ? 1 : 0;
        });
        const FileActionResult result = copy({"top"});
        QVERIFY2(result.error == (fails ? FileActionError::DiskFull : FileActionError::NoError),
                 qPrintable(result.reason));
        List left = names(desktop());
        QCOMPARE(left.removeAll("top"), fails ? 0 : 1);
        QCOMPARE(left.size(), 1); // one file for the whole copy
        QVERIFY(isPrivate(left[0]) && content(at(left[0])).isEmpty());
        QVERIFY2(result.reason.contains(QString::fromUtf8(left[0])), qPrintable(result.reason));
    }

    /// Another program replaces that file before its removal.
    void testFileThatIsReplacedStays()
    {
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x"));
        QByteArray name;
        FileCalls::setHook([&name, isDone = false](const Call& call) mutable {
            if (name.isEmpty() && call.function == "openat" && isPrivate(call.to)) {
                name = call.to;
            } else if (!name.isEmpty() && !isDone) {
                isDone = true;
                put(at("new"), "precious");
                ::rename(at("new").constData(), at(name).constData());
            }
            return 0;
        });
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            info.stx_uid += path.startsWith(desktop()) ? 1 : 0;
        });
        const FileActionResult result = copy({"top"});
        QVERIFY(!name.isEmpty());
        QCOMPARE(content(at(name)), QByteArray("precious"));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(content(at("top/x")), QByteArray("x"));
        QVERIFY2(result.reason.contains(QString::fromUtf8(name)), qPrintable(result.reason));
    }

    /// The disk gives that file another number at each look, so nothing tells that it
    /// is the own one.
    void testFileWithAnotherNumberStays()
    {
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x"));
        FileCalls::setStat([looks = 0](const QByteArray& path, struct statx& info) mutable {
            if (path.startsWith(desktop())) {
                info.stx_uid += 1;
                const bool isTestFile = S_ISREG(info.stx_mode) && isPrivate(path.sliced(path.lastIndexOf('/') + 1));
                info.stx_ino += isTestFile ? ++looks : 0;
            }
        });
        const FileActionResult result = copy({"top"});
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(content(at("top/x")), QByteArray("x"));
        List left = names(desktop());
        QCOMPARE(left.removeAll("top"), 1);
        QCOMPARE(left.size(), 1);
        QVERIFY(isPrivate(left[0]) && content(at(left[0])).isEmpty());
        QVERIFY2(result.reason.contains(QString::fromUtf8(left[0])), qPrintable(result.reason));
    }

    /// An entry whose data cannot be read stays, and the message names it.
    void entryThatCannotBeReadIsNamed_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::newRow("link") << QByteArray("link");
        QTest::newRow("folder") << QByteArray("top");
    }

    void entryThatCannotBeReadIsNamed()
    {
        QFETCH(QByteArray, name);
        QVERIFY(putFolder(from("top")) && putLink(from("link"), "x"));
        FileCalls::setHook([](const Call& call) {
            const bool isIt = call.function == "statx" || call.function == "openat" || call.function == "unlinkat";
            return isIt && isPrivate(call.from) ? EIO : 0;
        });
        const FileActionResult result = copy({name});
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(names(desktop()).size(), 1);
        const QByteArray left = names(desktop())[0];
        QVERIFY(isPrivate(left));
        QVERIFY2(result.reason.contains(QString::fromUtf8(left)), qPrintable(result.reason));
    }

    // ── The name ───────────────────────────────────────────────────────────

    /// Another entry has the hidden name when the copy gets its name.
    void replacedEntryIsNoCopy()
    {
        QVERIFY(put(from("a"), "mine") && put(at("other"), "x"));
        FileCalls::setHook([](const Call& call) {
            if (call.function == "renameat2" && call.to == "a") {
                put(at("new"), "precious");
                ::rename(at("new").constData(), at(call.from).constData());
            }
            return 0;
        });
        const FileActionResult result = copy({"a"});
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QVERIFY2(result.reason.contains(QLatin1String("the name \"a\"")), qPrintable(result.reason));
        QVERIFY(result.fileNames.isEmpty() && !(*m_actions)->canUndo());
        QCOMPARE(names(desktop()), (List{"a", "other"}));
        QCOMPARE(content(at("a")), QByteArray("precious"));
    }

    /// A disk with no safe rename, where the old one of two hard links cannot go.
    void secondNameThatStays_data()
    {
        QTest::addColumn<int>("number");
        QTest::newRow("before the content") << 1;
        QTest::newRow("at the end") << 2;
    }

    void secondNameThatStays()
    {
        QFETCH(int, number);
        QVERIFY(put(from("a"), "text"));
        int reads = 0;
        FileCalls::setHook([&, removals = 0](const Call& call) mutable {
            reads += call.function == "ioctl" ? 1 : 0;
            if (call.function == "renameat2") {
                return EINVAL;
            }
            return call.function == "unlinkat" && ++removals >= number ? EIO : 0;
        });
        const FileActionResult result = copy({"a"});
        const bool isDone = number == 2;
        QCOMPARE(result.error, isDone ? FileActionError::NoError : FileActionError::OtherError);
        QCOMPARE(result.fileNames, isDone ? List{"a"} : List());
        QCOMPARE(reads, isDone ? 1 : 0);
        QCOMPARE(names(desktop()).size(), 2);
        for (const QByteArray& name : names(desktop())) {
            QVERIFY2(name == "a" ? isDone : result.reason.contains(QString::fromUtf8(name)), qPrintable(result.reason));
        }
    }

    /// Some FUSE disks give each name its own inode number, also when two names are
    /// hard links of one file. And they can forget the number of a file that nobody
    /// has open.
    void diskThatNumbersEachName_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<QByteArray>("fault");
        QTest::addColumn<bool>("forgets");
        for (const bool forgets : {false, true}) {
            const char* const disk = forgets ? "that forgets" : "that remembers";
            QTest::addRow("%s, file", disk) << QByteArray("a") << QByteArray() << forgets;
            QTest::addRow("%s, link", disk) << QByteArray("l") << QByteArray() << forgets;
            QTest::addRow("%s, fault in the content", disk) << QByteArray("a") << QByteArray("fchmod") << forgets;
            QTest::addRow("%s, fault at the name", disk) << QByteArray("a") << QByteArray("linkat") << forgets;
            QTest::addRow("%s, fault at the name of a link", disk)
                << QByteArray("l") << QByteArray("linkat") << forgets;
        }
    }

    void diskThatNumbersEachName()
    {
        QFETCH(QByteArray, name);
        QFETCH(QByteArray, fault);
        QFETCH(bool, forgets);
        QVERIFY(put(from("a"), "text") && putLink(from("l"), "text"));
        FileCalls::setHook([=](const Call& call) {
            const bool isFault = call.function == fault && (fault == "fchmod" || call.to == name);
            return call.function == "renameat2" ? EINVAL : isFault ? EIO : 0;
        });
        FileCalls::setStat(DiskThatNumbersNames{forgets});
        const FileActionResult result = copy({name});
        const bool isDone = fault.isEmpty();
        QVERIFY2(result.error == (isDone ? FileActionError::NoError : FileActionError::OtherError),
                 qPrintable(result.reason));
        QCOMPARE(result.fileNames, isDone ? List{name} : List());
        QCOMPARE(names(desktop()), isDone ? List{name} : List());
        QCOMPARE((*m_actions)->canUndo(), isDone);
        if (isDone) {
            QCOMPARE(name == "a" ? content(at("a")) : linkText(at("l")), QByteArray("text"));
        }
    }

    /// Another program replaces the hidden entry while it gets a second hard link.
    void hiddenNameThatIsReplacedBetweenTheLinks_data()
    {
        QTest::addColumn<bool>("isAtTheEnd");
        QTest::addColumn<bool>("isBefore");
        QTest::addColumn<bool>("isAfter");
        QTest::addColumn<bool>("numbersNames");
        for (const bool isAtTheEnd : {false, true}) {
            for (const bool numbersNames : {false, true}) {
                for (const char* const moment : {"after", "before", "twice"}) {
                    QTest::addRow("%s, %s, %s", isAtTheEnd ? "at the end" : "before the content",
                                  numbersNames ? "each name has a number" : "sure ids", moment)
                        << isAtTheEnd << (*moment != 'a') << (*moment != 'b') << numbersNames;
                }
            }
        }
    }

    void hiddenNameThatIsReplacedBetweenTheLinks()
    {
        QFETCH(bool, isAtTheEnd);
        QFETCH(bool, isBefore);
        QFETCH(bool, isAfter);
        QFETCH(bool, numbersNames);
        QVERIFY(put(from("a"), "text"));
        QByteArray old;
        const auto replaceOld = [&old](const QByteArray& text) {
            put(at("new"), text);
            ::rename(at("new").constData(), at(old).constData());
        };
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            if (call.function == "renameat2") {
                return EINVAL;
            }
            if (call.function == "linkat" && old.isEmpty() && (call.to == "a") == isAtTheEnd) {
                old = call.from;
                if (isBefore) {
                    replaceOld("first");
                }
            } else if (call.function == "statx" && !old.isEmpty() && call.from == old && isAfter && !isDone) {
                isDone = true; // the first look after the link
                replaceOld("second");
            }
            return 0;
        });
        if (numbersNames) {
            FileCalls::setStat(DiskThatNumbersNames{false});
        }
        const FileActionResult result = copy({"a"});
        // Only here, the new name surely has the copy.
        const bool isDone = !isBefore && !numbersNames;
        QVERIFY2(result.error == (isDone ? FileActionError::NoError : FileActionError::ChangedSince),
                 qPrintable(result.reason));
        List texts;
        for (const QByteArray& name : names(desktop())) {
            texts.append(content(at(name)));
            QVERIFY2(isDone || result.reason.contains(QString::fromUtf8(name)), qPrintable(result.reason));
        }
        QVERIFY(!isBefore || texts.contains("first"));
        QVERIFY(!isAfter || texts.contains("second"));
        // The own entry stays too. It has no content yet before the copy begins.
        QVERIFY(isBefore || texts.contains(isDone || isAtTheEnd ? "text" : ""));
        QVERIFY(!isDone || content(at("a")) == "text");
        QCOMPARE((*m_actions)->canUndo(), isDone);
    }

    void publicNameThatIsReplacedAfterTheLink_data()
    {
        QTest::addColumn<bool>("numbersNames");
        QTest::addColumn<QByteArray>("other");
        QTest::newRow("sure ids, the same size") << false << QByteArray("TEXT");
        QTest::newRow("sure ids, another size") << false << QByteArray("precious");
        QTest::newRow("each name has a number, another size") << true << QByteArray("precious");
    }

    /// Another program puts its own entry at the public name, directly after the
    /// link.
    void publicNameThatIsReplacedAfterTheLink()
    {
        QFETCH(bool, numbersNames);
        QFETCH(QByteArray, other);
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([other, isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "statx" && isPrivate(call.from) && exists(at("a"))) {
                isDone = true;
                put(at("new"), other);
                ::rename(at("new").constData(), at("a").constData());
            }
            return call.function == "renameat2" ? EINVAL : 0;
        });
        if (numbersNames) {
            FileCalls::setStat(DiskThatNumbersNames{false});
        }
        const FileActionResult result = copy({"a"});
        QVERIFY2(result.error == FileActionError::ChangedSince, qPrintable(result.reason));
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), other);
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// On a disk that gives each name its own number, another program replaces the
    /// second hidden name between the look at it and its opening.
    void hiddenNameThatIsReplacedBeforeItsOpening_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<bool>("hasFault");
        QTest::newRow("file") << QByteArray("a") << false;
        QTest::newRow("file, fault at the name") << QByteArray("a") << true;
        QTest::newRow("link") << QByteArray("l") << false;
        QTest::newRow("link, fault at the name") << QByteArray("l") << true;
    }

    void hiddenNameThatIsReplacedBeforeItsOpening()
    {
        QFETCH(QByteArray, name);
        QFETCH(bool, hasFault);
        QVERIFY(put(from("a"), "text") && putLink(from("l"), "text"));
        QByteArray second;
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            if (call.function == "renameat2") {
                return EINVAL;
            }
            if (call.function == "linkat" && isPrivate(call.to)) {
                second = call.to;
            } else if (call.function == "openat" && !second.isEmpty() && call.from == second && !isDone) {
                isDone = true;
                put(at("new"), "precious");
                ::rename(at("new").constData(), at(second).constData());
            }
            return hasFault && call.function == "linkat" && call.to == name ? EIO : 0;
        });
        FileCalls::setStat(DiskThatNumbersNames{false});
        const FileActionResult result = copy({name});
        QVERIFY2(result.error == FileActionError::ChangedSince, qPrintable(result.reason));
        QCOMPARE(names(desktop()), List{second});
        QCOMPARE(content(at(second)), QByteArray("precious"));
        QVERIFY2(result.reason.contains(QString::fromUtf8(second)), qPrintable(result.reason));
    }

    void newLinkThatIsReplacedIsNoCopy_data()
    {
        QTest::addColumn<bool>("isLink");
        QTest::newRow("a file") << false;
        QTest::newRow("a link to another place") << true;
    }

    /// Another program replaces a new link before the first look at it.
    void newLinkThatIsReplacedIsNoCopy()
    {
        QFETCH(bool, isLink);
        QVERIFY(putLink(from("l"), "text"));
        QByteArray old;
        FileCalls::setHook([&old, isLink](const Call& call) {
            if (old.isEmpty() && (call.function == "statx" || call.function == "openat") && isPrivate(call.from)) {
                old = call.from;
                isLink ? putLink(at("new"), "TEXT") : put(at("new"), "precious");
                ::rename(at("new").constData(), at(old).constData());
            }
            return 0;
        });
        const FileActionResult result = copy({"l"});
        QVERIFY2(result.error == FileActionError::ChangedSince, qPrintable(result.reason));
        QCOMPARE(names(desktop()), List{old});
        QCOMPARE(isLink ? linkText(at(old)) : content(at(old)), QByteArray(isLink ? "TEXT" : "precious"));
        QVERIFY2(result.reason.contains(QString::fromUtf8(old)), qPrintable(result.reason));
    }

    void nameThatIsTakenDuringTheCopyGetsANumber_data()
    {
        QTest::addColumn<bool>("isOldDisk");
        QTest::newRow("safe rename") << false;
        QTest::newRow("only links") << true;
    }

    void nameThatIsTakenDuringTheCopyGetsANumber()
    {
        QFETCH(bool, isOldDisk);
        QVERIFY(put(from("a.txt"), "copy"));
        FileCalls::setHook([=](const Call& call) {
            if ((call.function == "renameat2" || call.function == "linkat") && call.to == "a.txt") {
                put(at("a.txt"), "precious");
            }
            return isOldDisk && call.function == "renameat2" ? EINVAL : 0;
        });
        const FileActionResult result = copy({"a.txt"});
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.fileNames, List{"a 2.txt"});
        QCOMPARE(names(desktop()), (List{"a 2.txt", "a.txt"}));
        QCOMPARE(content(at("a.txt")), QByteArray("precious"));
        QCOMPARE(content(at("a 2.txt")), QByteArray("copy"));
    }

    /// NFS and some FUSE disks. A second hard link replaces nothing too, but a
    /// folder can have none.
    void diskWithNoSafeRename_data()
    {
        QTest::addColumn<int>("errorNumber");
        QTest::addColumn<bool>("hasLinks");
        for (const int error : {EINVAL, ENOSYS, EOPNOTSUPP}) {
            QTest::addRow("%d with links", error) << error << true;
            QTest::addRow("%d without links", error) << error << false;
        }
    }

    void diskWithNoSafeRename()
    {
        QFETCH(int, errorNumber);
        QFETCH(bool, hasLinks);
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("a"), "text")
                && putLink(from("link"), "a"));
        int reads = 0;
        int plainRenames = 0;
        FileCalls::setHook([&, errorNumber, hasLinks](const Call& call) {
            reads += call.function == "ioctl" ? 1 : 0;
            plainRenames += call.function == "renameat" ? 1 : 0;
            if (call.function == "renameat2") {
                return errorNumber;
            }
            return call.function == "linkat" && !hasLinks ? EPERM : 0;
        });
        const FileActionResult result = copy({"top", "a", "link"});
        QCOMPARE(result.error, FileActionError::NotSupported);
        QCOMPARE(result.failures.size(), hasLinks ? 1 : 3);
        QCOMPARE(names(desktop()), hasLinks ? (List{"a", "link"}) : List());
        QCOMPARE(reads, hasLinks ? 1 : 0); // the refusal comes before the content
        QCOMPARE(plainRenames, 0);
        if (hasLinks) {
            QCOMPARE(content(at("a")), QByteArray("text"));
            QCOMPARE(linkText(at("link")), QByteArray("a"));
        }
    }

    void nameThatTheDiskRefuses_data()
    {
        QTest::addColumn<bool>("isLookRefused");
        QTest::newRow("the rename") << false;
        QTest::newRow("the look too") << true;
    }

    /// FAT takes no ":". The disk tells it before the content is copied.
    void nameThatTheDiskRefuses()
    {
        QFETCH(const bool, isLookRefused);
        QVERIFY(put(from("a:b"), "text") && putFolder(from("top")) && put(from("top/a:b"), "text"));
        int reads = 0;
        FileCalls::setHook([&reads, isLookRefused](const Call& call) {
            reads += call.function == "ioctl" ? 1 : 0;
            const bool isLook = isLookRefused && call.function == "statx" && call.from.contains(':');
            const bool isMade = (call.to.contains(':') || isLook) && !call.folder.startsWith(from());
            return isMade ? EINVAL : 0;
        });
        failsWithNothingLeft("a:b", FileActionError::InvalidName, "refuses");
        failsWithNothingLeft("top", FileActionError::InvalidName, "\"top/a:b\"");
        QCOMPARE(reads, 0);
    }

    void longNames()
    {
        const QByteArray name = QByteArray(251, 'x') + ".txt";
        QVERIFY(put(from(name), "text"));
        QCOMPARE(copy({name}).fileNames, List{name});
        const FileActionResult second = m_actions->wait((*m_actions)->duplicate({name}));
        QCOMPARE(second.fileNames, List{QByteArray(249, 'x') + " 2.txt"});
        // A disk that takes only shorter names.
        FileCalls::setHook([](const Call& call) {
            const bool isLong = call.to.size() > 143 || call.from.size() > 143;
            return isLong && !call.folder.startsWith(from()) ? ENAMETOOLONG : 0;
        });
        QVERIFY(::unlink(at(name).constData()) == 0);
        const FileActionResult third = copy({name});
        QCOMPARE(third.error, FileActionError::InvalidName);
        QCOMPARE(third.nameError, FileNameError::TooLong);
        QCOMPARE(names(desktop()), second.fileNames);
    }

    void noDescriptorStaysOpen()
    {
        QVERIFY(putFolder(from("top/inner")) && put(from("top/inner/x"), "x")
                && ::mkfifo(from("p").constData(), 0600) == 0);
        QCOMPARE(copy({"top"}).error, FileActionError::NoError);
        const qsizetype before = descriptors().size();
        for (int i = 0; i < 20; ++i) {
            QCOMPARE(m_actions->wait((*m_actions)->duplicate({"top"})).error, FileActionError::NoError);
            QCOMPARE(copy({"p"}).error, FileActionError::SpecialFile);
        }
        QTRY_VERIFY_WITH_TIMEOUT(descriptors().size() <= before, 30000);
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    CopyTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_copy.moc"
