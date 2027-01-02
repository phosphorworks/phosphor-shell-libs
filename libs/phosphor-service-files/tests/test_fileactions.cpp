// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The file actions against real folders in the temporary folder of
// FileTestGuard. FileCalls plays the other program and the bad disk.

#include "filecalls.h"
#include "filetestguard.h"

#include <PhosphorServiceFiles/FileActions.h>
#include <PhosphorServiceFiles/FileName.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <memory>
#include <thread>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

constexpr int kTimeoutMs = 30000;

/// The path of an entry itself, for a call that does not follow a link.
QByteArray entryPath(const QByteArray& name)
{
    return QByteArray(QFile::encodeName(s_guard->desktop()) + '/' + name);
}

/// The path of an entry of the desktop folder, checked by the guard.
QByteArray at(const QByteArray& name)
{
    const QByteArray path = entryPath(name);
    s_guard->check(QFile::decodeName(path));
    return path;
}

// These also run in the hook, so they are plain calls.

bool put(const QByteArray& name, const QByteArray& content = {})
{
    const int file = ::open(at(name).constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    const bool ok = file >= 0 && ::write(file, content.constData(), size_t(content.size())) == content.size();
    ::close(file);
    return ok;
}

/// See FileCalls::waitForALaterTime().
bool waitForALaterTime(const QByteArray& path)
{
    return FileCalls::waitForALaterTime(QFile::encodeName(s_guard->root()), path);
}

bool putFolder(const QByteArray& name)
{
    return ::mkdir(at(name).constData(), 0700) == 0;
}

bool putLink(const QByteArray& name, const QByteArray& target)
{
    s_guard->check(s_guard->desktop());
    return ::symlink(target.constData(), entryPath(name).constData()) == 0;
}

/// Another program saves a file as editors do, with a new file in its place.
bool replace(const QByteArray& name, const QByteArray& content)
{
    return put(name + ".new", content) && ::rename(at(name + ".new").constData(), at(name).constData()) == 0;
}

QByteArray content(const QByteArray& name)
{
    QFile file(QFile::decodeName(at(name)));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(no file)");
}

QByteArray linkText(const QByteArray& name)
{
    QByteArray text(PATH_MAX, Qt::Uninitialized);
    const QByteArray path = entryPath(name);
    text.truncate(qMax(ssize_t(0), ::readlink(path.constData(), text.data(), size_t(text.size()))));
    return text;
}

mode_t modeOf(const QByteArray& name)
{
    struct stat info{};
    return ::lstat(entryPath(name).constData(), &info) == 0 ? info.st_mode : 0;
}

/// The content of a file in the trash.
QByteArray trashed(const QByteArray& name)
{
    const QString path = s_guard->trash() + QStringLiteral("/files/") + QFile::decodeName(name);
    s_guard->check(path);
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(no file)");
}

/// The names in the desktop folder, hidden ones too, in the order of bytes.
QByteArrayList names()
{
    QByteArrayList list;
    DIR* const listing = ::opendir(QFile::encodeName(s_guard->desktop()).constData());
    while (const dirent* const item = listing ? ::readdir(listing) : nullptr) {
        if (qstrcmp(item->d_name, ".") != 0 && qstrcmp(item->d_name, "..") != 0) {
            list.append(item->d_name);
        }
    }
    if (listing) {
        ::closedir(listing);
    }
    std::ranges::sort(list);
    return list;
}

using List = QByteArrayList;

/// Runs once, before the first call that fits.
template<typename Act>
FileCalls::Hook once(const QByteArray& function, const QByteArray& name, Act act)
{
    return [=, done = false](const Call& call) mutable {
        if (!done && call.function == function && (call.from == name || call.to == name)) {
            done = true;
            act();
        }
        return 0;
    };
}

FileCalls::Hook refuse(const QByteArray& function, int error)
{
    return [=](const Call& call) {
        return call.function == function ? error : 0;
    };
}

/// Counts the calls that move an entry. A check that fails before the move must
/// leave the entry where it is, also for a moment.
FileCalls::Hook countMoves(int& count)
{
    return [&count](const Call& call) {
        count += call.function == "renameat2" ? 1 : 0;
        return 0;
    };
}

/// The id of an entry of the desktop folder, as the model gives it.
QString idOf(const QByteArray& name)
{
    return FileCalls::idAt(QFile::encodeName(s_guard->desktop()) + '/' + name);
}

} // namespace

#define SUCCEEDS(call)                                                                                                 \
    do {                                                                                                               \
        const FileActionResult r = wait(call);                                                                         \
        QVERIFY2(r.error == FileActionError::NoError, qPrintable(r.reason));                                           \
    } while (false)

#define FAILS(call, expected)                                                                                          \
    do {                                                                                                               \
        const FileActionResult r = wait(call);                                                                         \
        QCOMPARE(r.error, FileActionError::expected);                                                                  \
        QVERIFY(!r.reason.isEmpty());                                                                                  \
    } while (false)

class FileActionsTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<FileActions> m_actions;
    QList<FileActionResult> m_results;

    /// Waits for the end of the action with this id.
    FileActionResult wait(quint64 id)
    {
        const auto isOf = [id](const FileActionResult& result) {
            return result.id == id;
        };
        if (!QTest::qWaitFor(
                [&] {
                    return std::ranges::any_of(m_results, isOf);
                },
                kTimeoutMs)) {
            FileActionResult none;
            none.error = FileActionError::OtherError;
            none.reason = QStringLiteral("no result");
            return none;
        }
        return *std::ranges::find_if(m_results, isOf);
    }

    /// Calls one of the actions that make an entry. "source" is there for the
    /// link.
    quint64 makeEntry(FileAction action, const QString& base)
    {
        switch (action) {
        case FileAction::NewFolder:
            return m_actions->makeFolder(base);
        case FileAction::NewTextFile:
            return m_actions->makeTextFile(base);
        default:
            return m_actions->makeLink("source", base);
        }
    }

    static void makingActions()
    {
        QTest::addColumn<FileAction>("action");
        QTest::addColumn<QByteArray>("function");
        QTest::newRow("folder") << FileAction::NewFolder << QByteArray("mkdirat");
        QTest::newRow("text file") << FileAction::NewTextFile << QByteArray("openat");
        QTest::newRow("link") << FileAction::MakeLink << QByteArray("symlinkat");
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->resetDesktop();
        s_guard->removeTrash();
        m_results.clear();
        m_actions = std::make_unique<FileActions>();
        connect(m_actions.get(), &FileActions::finished, this, [this](const FileActionResult& result) {
            m_results.append(result);
        });
        m_actions->setFolder(s_guard->desktop());
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
    }

    // ── New folder ─────────────────────────────────────────────────────────

    void folderIsMadeAndUndone()
    {
        const mode_t before = ::umask(027);
        const FileActionResult made = wait(m_actions->makeFolder(QStringLiteral("New folder")));
        QCOMPARE(made.fileIds, QStringList{FileCalls::idAt(at("New folder"))});
        ::umask(before);
        QVERIFY2(made.error == FileActionError::NoError, qPrintable(made.reason));
        QCOMPARE(made.action, FileAction::NewFolder);
        QVERIFY(!made.isUndo);
        QCOMPARE(made.fileName, QByteArray("New folder"));
        QCOMPARE(modeOf("New folder"), mode_t(S_IFDIR | 0750));

        const FileActionResult undone = wait(m_actions->undo());
        QVERIFY2(undone.error == FileActionError::NoError, qPrintable(undone.reason));
        QCOMPARE(undone.action, FileAction::NewFolder);
        QVERIFY(undone.isUndo);
        QCOMPARE(names(), List());
    }

    void folderNumberGoesAtTheEnd()
    {
        QVERIFY(putFolder("Version 1.2"));
        QCOMPARE(wait(m_actions->makeFolder(QStringLiteral("Version 1.2"))).fileName, QByteArray("Version 1.2 2"));
        QCOMPARE(wait(m_actions->makeFolder(QStringLiteral("Version 1.2"))).fileName, QByteArray("Version 1.2 3"));
    }

    void folderWithContentStays()
    {
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("New folder")));
        QVERIFY(put("New folder/letter", "text"));
        int moves = 0;
        FileCalls::setHook(countMoves(moves));
        FAILS(m_actions->undo(), ChangedSince);
        QCOMPARE(moves, 0);
        QCOMPARE(names(), List{"New folder"});
        QCOMPARE(content("New folder/letter"), QByteArray("text"));
        FAILS(m_actions->undo(), NothingToUndo);
    }

    void folderThatGetsAFileDuringUndoStays()
    {
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("New folder")));
        // Just before the folder goes, a program that has it open puts a file
        // into it.
        const int folder = ::open(at("New folder").constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        QVERIFY(folder >= 0);
        bool ok = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat") {
                const int file = ::openat(folder, "letter", O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
                ok = ok || (file >= 0 && ::write(file, "text", 4) == 4);
                ::close(file);
            }
            return 0;
        });
        FAILS(m_actions->undo(), ChangedSince);
        ::close(folder);
        QVERIFY(ok);
        QCOMPARE(names(), List{"New folder"});
        QCOMPARE(content("New folder/letter"), QByteArray("text"));
    }

    // ── New text file ──────────────────────────────────────────────────────

    void textFileIsMadeAndUndone()
    {
        const mode_t before = ::umask(027);
        const FileActionResult made = wait(m_actions->makeTextFile(QStringLiteral("New text file.txt")));
        ::umask(before);
        QVERIFY2(made.error == FileActionError::NoError, qPrintable(made.reason));
        QCOMPARE(made.action, FileAction::NewTextFile);
        QCOMPARE(made.fileName, QByteArray("New text file.txt"));
        QCOMPARE(modeOf("New text file.txt"), mode_t(S_IFREG | 0640));
        QCOMPARE(content("New text file.txt"), QByteArray());
        SUCCEEDS(m_actions->undo());
        QCOMPARE(names(), List());
    }

    void textFileNumberGoesBeforeTheExtension_data()
    {
        QTest::addColumn<QString>("base");
        QTest::addColumn<QByteArray>("second");
        QTest::newRow("extension") << QStringLiteral("New text file.txt") << QByteArray("New text file 2.txt");
        QTest::newRow("archive") << QStringLiteral("Backup.tar.gz") << QByteArray("Backup 2.tar.gz");
        QTest::newRow("no extension") << QStringLiteral("Notes") << QByteArray("Notes 2");
        QTest::newRow("hidden") << QStringLiteral(".profile") << QByteArray(".profile 2");
        QTest::newRow("sentence") << QStringLiteral("To St. Mary") << QByteArray("To St. Mary 2");
        QTest::newRow("dot at the end") << QStringLiteral("Notes.") << QByteArray("Notes. 2");
    }

    void textFileNumberGoesBeforeTheExtension()
    {
        QFETCH(QString, base);
        QFETCH(QByteArray, second);
        QCOMPARE(wait(m_actions->makeTextFile(base)).fileName, base.toUtf8());
        QCOMPARE(wait(m_actions->makeTextFile(base)).fileName, second);
        QCOMPARE(names().size(), 2);
    }

    void textFileWithContentStays()
    {
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a.txt")));
        QVERIFY(put("a.txt", "text"));
        FAILS(m_actions->undo(), ChangedSince);
        QCOMPARE(content("a.txt"), QByteArray("text"));
        QCOMPARE(names(), List{"a.txt"});
    }

    void textFileThatWasWrittenAndEmptiedStays()
    {
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a.txt")));
        QVERIFY(waitForALaterTime(at("a.txt")));
        QVERIFY(put("a.txt", "text"));
        QVERIFY(put("a.txt"));
        FAILS(m_actions->undo(), ChangedSince);
        QCOMPARE(names(), List{"a.txt"});
    }

    void textFileThatIsWrittenDuringUndoStays()
    {
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a.txt")));
        // After the first check.
        bool ok = false;
        FileCalls::setHook(once("renameat2", "a.txt", [&] {
            ok = put("a.txt", "text");
        }));
        FAILS(m_actions->undo(), ChangedSince);
        QVERIFY(ok);
        QCOMPARE(names(), List{"a.txt"});
        QCOMPARE(content("a.txt"), QByteArray("text"));
    }

    void textFileThatIsReplacedDuringUndoStays()
    {
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a.txt")));
        bool ok = false;
        FileCalls::setHook(once("renameat2", "a.txt", [&] {
            ok = replace("a.txt", {}); // an empty file too
        }));
        FAILS(m_actions->undo(), ChangedSince);
        QVERIFY(ok);
        QCOMPARE(names(), List{"a.txt"});
    }

    /// The program goes on to write into the same file.
    void textOfAProgramThatHasTheFileOpenIsKept()
    {
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a.txt")));
        const int file = ::open(at("a.txt").constData(), O_WRONLY | O_CLOEXEC);
        QVERIFY(file >= 0);
        const FileActionResult result = wait(m_actions->undo());
        const bool wrote = ::write(file, "text", 4) == 4;
        ::close(file);
        QVERIFY(wrote);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(), List());
        QCOMPARE(trashed("a.txt"), QByteArray("text"));
    }

    /// A program begins to open the file before the undo, and gets it only after
    /// the last check. No check can see it, so the undo must not delete.
    void textThatAProgramWritesAfterTheLastCheckIsKept()
    {
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a.txt")));
        // The program found the file, and has it not open to write.
        const int found = ::open(at("a.txt").constData(), O_PATH | O_CLOEXEC);
        QVERIFY(found >= 0);
        std::thread writer;
        bool wrote = false;
        const auto write = [&] {
            writer = std::thread([&wrote, found] {
                const QByteArray path = "/proc/self/fd/" + QByteArray::number(found);
                const int file = ::open(path.constData(), O_WRONLY | O_CLOEXEC);
                wrote = file >= 0 && ::write(file, "text", 4) == 4;
                ::close(file);
            });
        };
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && !call.from.endsWith(".trashinfo") && !writer.joinable()) {
                write(); // after the last check of an undo that deletes
            }
            return 0;
        });
        const FileActionResult result = wait(m_actions->undo());
        if (!writer.joinable()) {
            write(); // after the last check of an undo that moves
        }
        writer.join();
        struct stat info{};
        const bool isKnown = ::fstat(found, &info) == 0;
        ::close(found);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QVERIFY(wrote && isKnown);
        QCOMPARE(names(), List());
        QVERIFY2(info.st_nlink == 1, "the file with the text has no name");
        QCOMPARE(trashed("a.txt"), QByteArray("text"));
    }

    /// Without a trash, the file stays. No call can delete it.
    void undoOfATextFileNeedsATrash_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<int>("error");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("no folder for the trash") << QByteArray("mkdirat") << EACCES << FileActionError::NoTrash;
        QTest::newRow("no safe rename") << QByteArray("renameat2") << EINVAL << FileActionError::NoTrash;
        QTest::newRow("other disk") << QByteArray("renameat2") << EXDEV << FileActionError::NoTrash;
        QTest::newRow("full disk") << QByteArray("write") << ENOSPC << FileActionError::DiskFull;
    }

    void undoOfATextFileNeedsATrash()
    {
        QFETCH(QByteArray, function);
        QFETCH(int, error);
        QFETCH(FileActionError, expected);
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a.txt")));
        int removals = 0;
        FileCalls::setHook([&](const Call& call) {
            removals += call.function == "unlinkat" && !call.from.endsWith(".trashinfo") ? 1 : 0;
            return call.function == function ? error : 0;
        });
        const FileActionResult result = wait(m_actions->undo());
        QCOMPARE(result.error, expected);
        QVERIFY(!result.reason.isEmpty());
        QCOMPARE(removals, 0);
        QCOMPARE(names(), List{"a.txt"});
        QVERIFY(!m_actions->canUndo());
    }

    /// A network disk can keep old data of a file for some seconds.
    void lastCheckAsksTheDisk()
    {
        QVERIFY(put("old"));
        SUCCEEDS(m_actions->rename("old", idOf("old"), QStringLiteral("new")));
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a.txt")));
        bool isMoved = false;
        int checks = 0;
        int asked = 0;
        FileCalls::setHook([&](const Call& call) {
            isMoved = isMoved || call.function == "renameat2";
            if (isMoved && call.function == "statx") {
                ++checks;
                asked += (call.flags & AT_STATX_SYNC_TYPE) == AT_STATX_FORCE_SYNC ? 1 : 0;
            }
            return 0;
        });
        for (int i = 0; i < 2; ++i) {
            isMoved = false;
            SUCCEEDS(m_actions->undo());
        }
        QCOMPARE(checks, 2);
        QCOMPARE(asked, 2);
    }

    /// The old name is taken when the changed file wants to go back.
    void changedFileStaysInTheTrashWhenItsNameIsTaken()
    {
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a.txt")));
        int renames = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && ++renames <= 2) {
                put("a.txt", renames == 1 ? "first" : "second");
            }
            return 0;
        });
        const FileActionResult result = wait(m_actions->undo());
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QVERIFY2(result.reason.contains(QLatin1String("in the trash")), qPrintable(result.reason));
        QCOMPARE(names(), List{"a.txt"});
        QCOMPARE(content("a.txt"), QByteArray("second"));
        QCOMPARE(trashed("a.txt"), QByteArray("first"));
    }

    void changedFolderGetsANumberWhenItsNameIsTaken()
    {
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("a")));
        int renames = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && ++renames <= 2) {
                renames == 1 ? put("a/letter", "text") : putFolder("a");
            }
            return 0;
        });
        const FileActionResult result = wait(m_actions->undo());
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.fileName, QByteArray("a 2"));
        QCOMPARE(names(), (List{"a", "a 2"}));
        QCOMPARE(content("a 2/letter"), QByteArray("text"));
    }

    // ── Link ───────────────────────────────────────────────────────────────

    void linkIsMadeAndUndone()
    {
        QVERIFY(put("Notes.txt", "text"));
        const FileActionResult made = wait(m_actions->makeLink("Notes.txt", QStringLiteral("Link to Notes.txt")));
        QVERIFY2(made.error == FileActionError::NoError, qPrintable(made.reason));
        QCOMPARE(made.action, FileAction::MakeLink);
        QCOMPARE(made.fileName, QByteArray("Link to Notes.txt"));
        QCOMPARE(linkText("Link to Notes.txt"), at("Notes.txt"));
        QCOMPARE(wait(m_actions->makeLink("Notes.txt", QStringLiteral("Link to Notes.txt"))).fileName,
                 QByteArray("Link to Notes 2.txt"));
        SUCCEEDS(m_actions->undo());
        SUCCEEDS(m_actions->undo());
        QCOMPARE(names(), List{"Notes.txt"});
        QCOMPARE(content("Notes.txt"), QByteArray("text"));
    }

    void linkToAFolderHasItsNumberAtTheEnd()
    {
        QVERIFY(putFolder("v1.2") && put("to v1.2"));
        QCOMPARE(wait(m_actions->makeLink("v1.2", QStringLiteral("to v1.2"))).fileName, QByteArray("to v1.2 2"));
    }

    void linkToALinkLeadsToThatLink()
    {
        QVERIFY(put("file") && putLink("first", "file"));
        SUCCEEDS(m_actions->makeLink("first", QStringLiteral("second")));
        QCOMPARE(linkText("second"), at("first"));
    }

    void linkToANameThatIsNotUtf8()
    {
        QVERIFY(put("caf\xE9"));
        SUCCEEDS(m_actions->makeLink("caf\xE9", QStringLiteral("link")));
        QCOMPARE(linkText("link"), at("caf\xE9"));
    }

    void linkToNoFileIsRefused()
    {
        QVERIFY(putLink("dangling", "gone") && putLink("loop", "loop"));
        FAILS(m_actions->makeLink("dangling", QStringLiteral("link")), DanglingTarget);
        FAILS(m_actions->makeLink("loop", QStringLiteral("link")), DanglingTarget);
        FAILS(m_actions->makeLink("gone", QStringLiteral("link")), SourceMissing);
        QCOMPARE(names(), (List{"dangling", "loop"}));
        QVERIFY(!m_actions->canUndo());
    }

    void linkOnADiskWithoutLinks()
    {
        QVERIFY(put("source"));
        FileCalls::setHook(refuse("symlinkat", EPERM));
        FAILS(m_actions->makeLink("source", QStringLiteral("link")), NotSupported);
    }

    void replacedLinkStays()
    {
        QVERIFY(put("source"));
        SUCCEEDS(m_actions->makeLink("source", QStringLiteral("link")));
        QVERIFY(::unlink(entryPath("link").constData()) == 0);
        QVERIFY(putLink("link", "elsewhere"));
        FAILS(m_actions->undo(), ChangedSince);
        QCOMPARE(linkText("link"), QByteArray("elsewhere"));
    }

    // ── Each action that makes an entry ────────────────────────────────────

    void takenNameGetsANumber_data()
    {
        makingActions();
    }

    void takenNameGetsANumber()
    {
        QFETCH(FileAction, action);
        QVERIFY(put("source") && put("name", "text") && putFolder("name 2") && putLink("name 3", "gone"));
        QCOMPARE(wait(makeEntry(action, QStringLiteral("name"))).fileName, QByteArray("name 4"));
        QCOMPARE(content("name"), QByteArray("text"));
        QCOMPARE(linkText("name 3"), QByteArray("gone"));
        QCOMPARE(names(), (List{"name", "name 2", "name 3", "name 4", "source"}));
    }

    void nameThatIsTakenInARaceGetsANumber_data()
    {
        makingActions();
    }

    void nameThatIsTakenInARaceGetsANumber()
    {
        QFETCH(FileAction, action);
        QFETCH(QByteArray, function);
        QVERIFY(put("source"));
        bool ok = false;
        FileCalls::setHook(once(function, "name", [&] {
            ok = put("name", "text");
        }));
        QCOMPARE(wait(makeEntry(action, QStringLiteral("name"))).fileName, QByteArray("name 2"));
        QVERIFY(ok);
        QCOMPARE(content("name"), QByteArray("text"));
    }

    void longBaseGetsShorter_data()
    {
        QTest::addColumn<QString>("base");
        QTest::addColumn<QByteArray>("first");
        QTest::addColumn<QByteArray>("second");
        const QByteArray a(300, 'a');
        QTest::newRow("just fits") << QString::fromLatin1(a.first(251)) + QStringLiteral(".txt")
                                   << QByteArray(a.first(251) + ".txt") << QByteArray(a.first(249) + " 2.txt");
        QTest::newRow("too long") << QString::fromLatin1(a) + QStringLiteral(".txt")
                                  << QByteArray(a.first(251) + ".txt") << QByteArray(a.first(249) + " 2.txt");
        // Three bytes for each character: 251 bytes hold 83, and 249 hold 83.
        const QString euro = QString(100, QChar(0x20AC));
        QTest::newRow("three bytes") << QString(euro + QStringLiteral(".txt"))
                                     << QByteArray(euro.first(83).toUtf8() + ".txt")
                                     << QByteArray(euro.first(83).toUtf8() + " 2.txt");
        // Four bytes: 251 hold 62, and 249 hold 62.
        const QString smile = QStringLiteral("\U0001F600").repeated(80);
        QTest::newRow("surrogates") << QString(smile + QStringLiteral(".txt"))
                                    << QByteArray(smile.first(124).toUtf8() + ".txt")
                                    << QByteArray(smile.first(124).toUtf8() + " 2.txt");
        // A letter with its accent has 3 bytes. The cut at 251 would leave the
        // letter 84 with no accent.
        const QString accent = QStringLiteral("e\u0301").repeated(100);
        QTest::newRow("accents") << QString(accent + QStringLiteral(".txt"))
                                 << QByteArray(accent.first(166).toUtf8() + ".txt")
                                 << QByteArray(accent.first(166).toUtf8() + " 2.txt");
    }

    void longBaseGetsShorter()
    {
        QFETCH(QString, base);
        QFETCH(QByteArray, first);
        QFETCH(QByteArray, second);
        QCOMPARE(wait(m_actions->makeTextFile(base)).fileName, first);
        QCOMPARE(wait(m_actions->makeTextFile(base)).fileName, second);
        QVERIFY(names().contains(first) && names().contains(second));
    }

    void invalidBase_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<FileNameError>("error");
        QTest::newRow("empty") << QString() << FileNameError::Empty;
        QTest::newRow("slash") << QStringLiteral("../a") << FileNameError::HasSlash;
        QTest::newRow("dots") << QStringLiteral("..") << FileNameError::IsDotOrDotDot;
        QTest::newRow("nul") << QStringLiteral("a\0b") << FileNameError::HasNul;
        QTest::newRow("surrogate") << QString(QChar(0xD800)) << FileNameError::NotUnicode;
    }

    void invalidBase()
    {
        QFETCH(QString, name);
        QFETCH(FileNameError, error);
        QVERIFY(put("source"));
        int calls = 0;
        FileCalls::setHook([&](const Call&) {
            ++calls;
            return 0;
        });
        for (const quint64 id :
             {m_actions->makeFolder(name), m_actions->makeTextFile(name), m_actions->makeLink("source", name),
              m_actions->rename("source", idOf("source"), name)}) {
            const FileActionResult result = wait(id);
            QCOMPARE(result.error, FileActionError::InvalidName);
            QCOMPARE(result.nameError, error);
        }
        QCOMPARE(calls, 0);
        QCOMPARE(names(), List{"source"});
    }

    void invalidEntry_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<FileNameError>("error");
        QTest::newRow("empty") << QByteArray() << FileNameError::Empty;
        QTest::newRow("path") << QByteArray("../Desktop/source") << FileNameError::HasSlash;
        QTest::newRow("dot") << QByteArray(".") << FileNameError::IsDotOrDotDot;
        QTest::newRow("dots") << QByteArray("..") << FileNameError::IsDotOrDotDot;
        QTest::newRow("nul") << QByteArray("source\0x", 8) << FileNameError::HasNul;
        QTest::newRow("long") << QByteArray(256, 'a') << FileNameError::TooLong;
    }

    void invalidEntry()
    {
        QFETCH(QByteArray, name);
        QFETCH(FileNameError, error);
        QVERIFY(put("source"));
        int calls = 0;
        FileCalls::setHook([&](const Call&) {
            ++calls;
            return 0;
        });
        for (const quint64 id : {m_actions->rename(name, idOf(name), QStringLiteral("b")),
                                 m_actions->makeLink(name, QStringLiteral("b"))}) {
            const FileActionResult result = wait(id);
            QCOMPARE(result.error, FileActionError::InvalidName);
            QCOMPARE(result.nameError, error);
        }
        QCOMPARE(calls, 0);
        QCOMPARE(names(), List{"source"});
    }

    // ── Rename ─────────────────────────────────────────────────────────────

    void renameAndUndo_data()
    {
        QTest::addColumn<QByteArray>("kind");
        QTest::newRow("file") << QByteArray("file");
        QTest::newRow("folder") << QByteArray("folder");
        QTest::newRow("link") << QByteArray("link");
    }

    void renameAndUndo()
    {
        QFETCH(QByteArray, kind);
        if (kind == "file") {
            QVERIFY(put("old", "text"));
        } else if (kind == "folder") {
            QVERIFY(putFolder("old") && put("old/inside", "text"));
        } else {
            QVERIFY(putLink("old", "gone"));
        }
        const mode_t mode = modeOf("old");
        const FileActionResult renamed = wait(m_actions->rename("old", idOf("old"), QStringLiteral("new")));
        QVERIFY2(renamed.error == FileActionError::NoError, qPrintable(renamed.reason));
        QCOMPARE(renamed.action, FileAction::Rename);
        QCOMPARE(renamed.fileName, QByteArray("new"));
        QCOMPARE(names(), List{"new"});
        QCOMPARE(modeOf("new"), mode);

        const FileActionResult undone = wait(m_actions->undo());
        QVERIFY2(undone.error == FileActionError::NoError, qPrintable(undone.reason));
        QCOMPARE(undone.fileName, QByteArray("old"));
        QCOMPARE(names(), List{"old"});
        QCOMPARE(modeOf("old"), mode);
        if (kind == "link") {
            QCOMPARE(linkText("old"), QByteArray("gone"));
        } else {
            QCOMPARE(content(kind == "file" ? "old" : "old/inside"), QByteArray("text"));
        }
    }

    void renameToATakenName_data()
    {
        QTest::addColumn<QByteArray>("source");
        QTest::addColumn<QByteArray>("taken");
        QTest::addColumn<bool>("isRace");
        for (const char* const source : {"file", "folder"}) {
            for (const char* const taken : {"file", "folder", "link"}) {
                for (const bool isRace : {false, true}) {
                    QTest::addRow("%s to %s%s", source, taken, isRace ? ", race" : "")
                        << QByteArray(source) << QByteArray(taken) << isRace;
                }
            }
        }
    }

    void renameToATakenName()
    {
        QFETCH(QByteArray, source);
        QFETCH(QByteArray, taken);
        QFETCH(bool, isRace);
        QVERIFY(source == "file" ? put("old", "mine") : putFolder("old"));
        bool ok = false;
        const auto take = [&ok, taken] {
            ok = taken == "file" ? put("new", "theirs") : taken == "folder" ? putFolder("new") : putLink("new", "gone");
        };
        if (isRace) {
            FileCalls::setHook(once("renameat2", "new", take));
        } else {
            take();
        }
        FAILS(m_actions->rename("old", idOf("old"), QStringLiteral("new")), Exists);
        QVERIFY(ok);
        QCOMPARE(names(), (List{"new", "old"}));
        if (source == "file") {
            QCOMPARE(content("old"), QByteArray("mine"));
        }
        if (taken == "file") {
            QCOMPARE(content("new"), QByteArray("theirs"));
        } else if (taken == "link") {
            QCOMPARE(linkText("new"), QByteArray("gone"));
        }
        QVERIFY(!m_actions->canUndo());
    }

    void sameNameChangesNothing()
    {
        QVERIFY(put("a") && put("caf\xE9"));
        QCOMPARE(wait(m_actions->rename("a", idOf("a"), QStringLiteral("a"))).fileName, QByteArray("a"));
        // The view shows this name with U+FFFD, and the user pressed Enter.
        const FileActionResult result =
            wait(m_actions->rename("caf\xE9", idOf("caf\xE9"), QStringLiteral("caf\uFFFD")));
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.fileName, QByteArray("caf\xE9"));
        QVERIFY(!m_actions->canUndo());
        QCOMPARE(names(), (List{"a", "caf\xE9"}));
        FAILS(m_actions->rename("gone", idOf("gone"), QStringLiteral("gone")), SourceMissing);
    }

    void namesThatAreNotUtf8AndControlCharacters()
    {
        QVERIFY(put("caf\xE9", "text"));
        QCOMPARE(wait(m_actions->rename("caf\xE9", idOf("caf\xE9"), QStringLiteral("a\nb"))).fileName,
                 QByteArray("a\nb"));
        QCOMPARE(names(), List{"a\nb"});
        QCOMPARE(wait(m_actions->undo()).fileName, QByteArray("caf\xE9"));
        QCOMPARE(names(), List{"caf\xE9"});

        // The reason is safe for a log.
        QVERIFY(put("x\n\x1B[31m"));
        const FileActionResult result =
            wait(m_actions->rename("x\n\x1B[31m", idOf("x\n\x1B[31m"), QStringLiteral("caf/\n")));
        QCOMPARE(result.error, FileActionError::InvalidName);
        QCOMPARE(result.reason, displayText(result.reason));
        QVERIFY(put("taken"));
        const FileActionResult taken =
            wait(m_actions->rename("x\n\x1B[31m", idOf("x\n\x1B[31m"), QStringLiteral("taken")));
        QCOMPARE(taken.error, FileActionError::Exists);
        QCOMPARE(taken.reason, displayText(taken.reason));
    }

    void longNewNameIsRefused()
    {
        QVERIFY(put("a"));
        const FileActionResult result = wait(m_actions->rename("a", idOf("a"), QString(256, u'a')));
        QCOMPARE(result.error, FileActionError::InvalidName);
        QCOMPARE(result.nameError, FileNameError::TooLong);
        SUCCEEDS(m_actions->rename("a", idOf("a"), QString(255, u'a')));
    }

    void sourceThatDisappears()
    {
        FAILS(m_actions->rename("gone", idOf("gone"), QStringLiteral("b")), SourceMissing);
        QVERIFY(put("a"));
        FileCalls::setHook(once("renameat2", "a", [] {
            ::unlink(at("a").constData());
        }));
        FAILS(m_actions->rename("a", idOf("a"), QStringLiteral("b")), SourceMissing);
        QCOMPARE(names(), List());
    }

    // ── A disk that does not know RENAME_NOREPLACE ─────────────────────────

    void renameOnAnOldDisk_data()
    {
        QTest::addColumn<QByteArray>("kind");
        QTest::addColumn<int>("error");
        for (const char* const kind : {"file", "folder", "link"}) {
            QTest::addRow("%s, EINVAL", kind) << QByteArray(kind) << EINVAL;
            QTest::addRow("%s, ENOSYS", kind) << QByteArray(kind) << ENOSYS;
            QTest::addRow("%s, EOPNOTSUPP", kind) << QByteArray(kind) << EOPNOTSUPP;
        }
    }

    void renameOnAnOldDisk()
    {
        QFETCH(QByteArray, kind);
        QFETCH(int, error);
        if (kind == "file") {
            QVERIFY(put("old", "text"));
        } else if (kind == "folder") {
            QVERIFY(putFolder("old") && put("old/inside", "text"));
        } else {
            QVERIFY(putLink("old", "gone"));
        }
        const mode_t mode = modeOf("old");
        const auto isUnchanged = [&](const QByteArray& name) {
            return names() == List{name} && modeOf(name) == mode
                && (kind == "link"         ? linkText(name) == "gone"
                        : kind == "folder" ? content(name + "/inside") == "text"
                                           : content(name) == "text");
        };
        FileCalls::setHook(refuse("renameat2", error));
        FAILS(m_actions->rename("old", idOf("old"), QStringLiteral("new")), NotSupported);
        QVERIFY(isUnchanged("old"));
        QVERIFY(!m_actions->canUndo());

        FileCalls::setHook({});
        SUCCEEDS(m_actions->rename("old", idOf("old"), QStringLiteral("new")));
        FileCalls::setHook(refuse("renameat2", error));
        FAILS(m_actions->undo(), NotSupported);
        QVERIFY(isUnchanged("new"));
    }

    void newEntriesOnAnOldDisk_data()
    {
        makingActions();
    }

    void newEntriesOnAnOldDisk()
    {
        QFETCH(FileAction, action);
        QVERIFY(put("source", "text"));
        FileCalls::setHook(refuse("renameat2", EINVAL));
        SUCCEEDS(makeEntry(action, QStringLiteral("made")));
        QCOMPARE(names(), (List{"made", "source"}));
        const FileActionResult undone = wait(m_actions->undo());
        QCOMPARE(undone.error,
                 action == FileAction::NewTextFile ? FileActionError::NoTrash : FileActionError::NotSupported);
        QCOMPARE(names(), (List{"made", "source"}));
        QCOMPARE(content("source"), QByteArray("text"));
    }

    /// The kernel finds the taken name before it asks the disk.
    void changeOfCaseOnAnOldDisk_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::newRow("file") << false;
        QTest::newRow("folder") << true;
    }

    void changeOfCaseOnAnOldDisk()
    {
        QFETCH(bool, isFolder);
        QVERIFY(isFolder ? putFolder("notes") : put("notes", "text"));
        FileCalls::setIgnoresCase(true);
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" && call.to != "Notes" ? EINVAL : 0;
        });
        FAILS(m_actions->rename("notes", idOf("notes"), QStringLiteral("Notes")), NotSupported);
        QCOMPARE(names(), List{"notes"});
    }

    // ── Case ───────────────────────────────────────────────────────────────

    void changeOfCase_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::newRow("file") << false;
        QTest::newRow("folder") << true;
    }

    void changeOfCase()
    {
        QFETCH(bool, isFolder);
        QVERIFY(isFolder ? putFolder("notes") : put("notes", "text"));
        FileCalls::setIgnoresCase(true);
        SUCCEEDS(m_actions->rename("notes", idOf("notes"), QStringLiteral("Notes")));
        QCOMPARE(names(), List{"Notes"});
        SUCCEEDS(m_actions->undo());
        QCOMPARE(names(), List{"notes"});
        if (!isFolder) {
            QCOMPARE(content("notes"), QByteArray("text"));
        }
    }

    void changeOfCaseGoesBack()
    {
        QVERIFY(put("notes", "text"));
        FileCalls::setIgnoresCase(true);
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" && call.to == "Notes" && call.from != "notes" ? EIO : 0;
        });
        FAILS(m_actions->rename("notes", idOf("notes"), QStringLiteral("Notes")), OtherError);
        QCOMPARE(names(), List{"notes"});
        QCOMPARE(content("notes"), QByteArray("text"));
    }

    /// Another program makes the new name while the file has its temporary one.
    void changeOfCaseReplacesNothing()
    {
        QVERIFY(put("notes", "mine"));
        FileCalls::setIgnoresCase(true);
        bool ok = false;
        FileCalls::setHook([&](const Call& call) {
            if (!ok && call.function == "renameat2" && call.to == "Notes" && call.from != "notes") {
                ok = put("Notes", "theirs");
            }
            return 0;
        });
        const FileActionResult result = wait(m_actions->rename("notes", idOf("notes"), QStringLiteral("Notes")));
        QVERIFY(ok);
        QCOMPARE(result.error, FileActionError::Exists);
        QCOMPARE(result.fileName, QByteArray("notes 2"));
        QCOMPARE(names(), (List{"Notes", "notes 2"}));
        QCOMPARE(content("Notes"), QByteArray("theirs"));
        QCOMPARE(content("notes 2"), QByteArray("mine"));
    }

    void twoHardLinksAreTwoFiles()
    {
        QVERIFY(put("notes", "text"));
        QVERIFY(::link(at("notes").constData(), at("Notes").constData()) == 0);
        int moves = 0;
        FileCalls::setHook(countMoves(moves));
        FAILS(m_actions->rename("notes", idOf("notes"), QStringLiteral("Notes")), Exists);
        QCOMPARE(moves, 1); // only the try that the kernel refuses
        QCOMPARE(names(), (List{"Notes", "notes"}));
    }

    // ── The disk refuses ───────────────────────────────────────────────────

    void diskErrors_data()
    {
        QTest::addColumn<int>("error");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("full") << ENOSPC << FileActionError::DiskFull;
        QTest::newRow("quota") << EDQUOT << FileActionError::DiskFull;
        QTest::newRow("read-only") << EROFS << FileActionError::ReadOnlyDisk;
        QTest::newRow("no right") << EACCES << FileActionError::NoPermission;
        QTest::newRow("other") << EIO << FileActionError::OtherError;
    }

    void diskErrors()
    {
        QFETCH(int, error);
        QFETCH(FileActionError, expected);
        QVERIFY(put("source", "text"));
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("made")));
        FileCalls::setHook([error](const Call& call) {
            return !call.to.isEmpty() ? error : 0;
        });
        for (const quint64 id :
             {m_actions->makeFolder(QStringLiteral("a")), m_actions->makeTextFile(QStringLiteral("a")),
              m_actions->makeLink("source", QStringLiteral("a")),
              m_actions->rename("source", idOf("source"), QStringLiteral("a")), m_actions->undo()}) {
            const FileActionResult result = wait(id);
            QCOMPARE(result.error, expected);
            QVERIFY(result.fileName.isEmpty());
        }
        QCOMPARE(names(), (List{"made", "source"}));
        QVERIFY(!m_actions->canUndo());
    }

    /// The entry has its private name when the removal fails.
    void failedRemovalPutsTheEntryBack()
    {
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("a")));
        FileCalls::setHook(refuse("unlinkat", EIO));
        FAILS(m_actions->undo(), OtherError);
        QCOMPARE(names(), List{"a"});
    }

    void shortNameLimitOfADisk()
    {
        FileCalls::setHook(refuse("mkdirat", ENAMETOOLONG));
        const FileActionResult result = wait(m_actions->makeFolder(QStringLiteral("a")));
        QCOMPARE(result.error, FileActionError::InvalidName);
        QCOMPARE(result.nameError, FileNameError::TooLong);
    }

    void characterThatTheDiskRefuses()
    {
        QVERIFY(put("source"));
        FileCalls::setHook([](const Call& call) {
            return call.to.contains(':') ? EINVAL : 0;
        });
        for (const quint64 id :
             {m_actions->makeFolder(QStringLiteral("a:b")), m_actions->makeTextFile(QStringLiteral("a:b"))}) {
            const FileActionResult result = wait(id);
            QCOMPARE(result.error, FileActionError::InvalidName);
            QCOMPARE(result.nameError, FileNameError::RefusedByDisk);
        }
        // Here EINVAL has two meanings, and the log tells both.
        const FileActionResult result = wait(m_actions->rename("source", idOf("source"), QStringLiteral("a:b")));
        QCOMPARE(result.error, FileActionError::NotSupported);
        QVERIFY2(result.reason.contains(QLatin1String("character")) && result.reason.contains(QLatin1String("replace")),
                 qPrintable(result.reason));
        QCOMPARE(names(), List{"source"});
    }

    void missingRight()
    {
        if (::geteuid() == 0) {
            QSKIP("root has each right");
        }
        QVERIFY(put("source"));
        const QByteArray folder = QFile::encodeName(s_guard->desktop());
        QVERIFY(::chmod(folder.constData(), 0500) == 0);
        const quint64 ids[] = {m_actions->makeFolder(QStringLiteral("a")), m_actions->makeTextFile(QStringLiteral("a")),
                               m_actions->makeLink("source", QStringLiteral("a")),
                               m_actions->rename("source", idOf("source"), QStringLiteral("a"))};
        for (const quint64 id : ids) {
            FAILS(id, NoPermission);
        }
        QVERIFY(::chmod(folder.constData(), 0700) == 0);
        QCOMPARE(names(), List{"source"});
    }

    // ── The folder ─────────────────────────────────────────────────────────

    void unusableFolder_data()
    {
        QTest::addColumn<QString>("folder");
        QTest::addColumn<FolderState>("state");
        QTest::newRow("home") << s_guard->home() << FolderState::HomeFolder;
        QTest::newRow("home with a slash") << s_guard->home() + u'/' << FolderState::HomeFolder;
        QTest::newRow("link to home") << s_guard->root() + QStringLiteral("/to home") << FolderState::HomeFolder;
        QTest::newRow("missing") << s_guard->root() + QStringLiteral("/gone") << FolderState::Missing;
        QTest::newRow("not set") << QString() << FolderState::Missing;
        QTest::newRow("relative") << QStringLiteral("Desktop") << FolderState::Missing;
        QTest::newRow("file") << s_guard->home() + QStringLiteral("/.config/user-dirs.dirs") << FolderState::NotAFolder;
    }

    void unusableFolder()
    {
        QFETCH(QString, folder);
        QFETCH(FolderState, state);
        const QString link = s_guard->root() + QStringLiteral("/to home");
        s_guard->check(link);
        ::symlink(QFile::encodeName(s_guard->home()).constData(), QFile::encodeName(link).constData());
        m_actions->setFolder(folder);
        const QStringList before = QDir(s_guard->home()).entryList(QDir::AllEntries | QDir::Hidden);
        for (const quint64 id :
             {m_actions->makeFolder(QStringLiteral("a")), m_actions->makeTextFile(QStringLiteral("a")),
              m_actions->makeLink("Desktop", QStringLiteral("a")),
              m_actions->rename("Desktop", idOf("Desktop"), QStringLiteral("a"))}) {
            const FileActionResult result = wait(id);
            QCOMPARE(result.error, FileActionError::FolderUnusable);
            QCOMPARE(result.folderState, state);
            QVERIFY(!result.reason.isEmpty());
        }
        QCOMPARE(QDir(s_guard->home()).entryList(QDir::AllEntries | QDir::Hidden), before);
    }

    void folderThatDisappearsDuringTheAction()
    {
        FileCalls::setHook(once("mkdirat", "a", [] {
            ::rmdir(QFile::encodeName(s_guard->desktop()).constData());
        }));
        const FileActionResult result = wait(m_actions->makeFolder(QStringLiteral("a")));
        QCOMPARE(result.error, FileActionError::FolderUnusable);
        QCOMPARE(result.folderState, FolderState::Missing);
    }

    void undoWorksInTheFolderOfItsAction()
    {
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("inner")));
        m_actions->setFolder(s_guard->desktop() + QStringLiteral("/inner"));
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("a")));
        m_actions->setFolder(s_guard->desktop());
        QVERIFY(put("a", "text"));
        SUCCEEDS(m_actions->undo());
        QCOMPARE(content("a"), QByteArray("text"));
        QCOMPARE(content("inner/a"), QByteArray("(no file)"));
        SUCCEEDS(m_actions->undo());
        QCOMPARE(names(), List{"a"});
    }

    // ── Undo ───────────────────────────────────────────────────────────────

    void undoOfARenameNeedsTheSameFile()
    {
        QVERIFY(put("old", "text"));
        SUCCEEDS(m_actions->rename("old", idOf("old"), QStringLiteral("new")));
        QVERIFY(replace("new", "saved"));
        int moves = 0;
        FileCalls::setHook(countMoves(moves));
        FAILS(m_actions->undo(), ChangedSince);
        QCOMPARE(moves, 0);
        QCOMPARE(names(), List{"new"});
        QCOMPARE(content("new"), QByteArray("saved"));
        FAILS(m_actions->undo(), NothingToUndo);
    }

    void undoOfARenameKeepsNewContent()
    {
        QVERIFY(put("old", "text"));
        SUCCEEDS(m_actions->rename("old", idOf("old"), QStringLiteral("new")));
        QVERIFY(put("new", "more")); // the same file
        SUCCEEDS(m_actions->undo());
        QCOMPARE(content("old"), QByteArray("more"));
    }

    void undoOfARenameNeedsItsOldPlace()
    {
        QVERIFY(put("old", "mine"));
        SUCCEEDS(m_actions->rename("old", idOf("old"), QStringLiteral("new")));
        QVERIFY(put("old", "theirs"));
        FAILS(m_actions->undo(), Exists);
        QCOMPARE(content("old"), QByteArray("theirs"));
        QCOMPARE(content("new"), QByteArray("mine"));
    }

    void undoOfARenameInARace()
    {
        QVERIFY(put("old", "mine"));
        SUCCEEDS(m_actions->rename("old", idOf("old"), QStringLiteral("new")));
        bool ok = false;
        FileCalls::setHook(once("renameat2", "new", [&] {
            ok = replace("new", "theirs");
        }));
        FAILS(m_actions->undo(), ChangedSince);
        QVERIFY(ok);
        QCOMPARE(names(), List{"new"});
        QCOMPARE(content("new"), QByteArray("theirs"));
    }

    /// Another program takes the name again before its file can go back.
    void undoOfARenameThatCannotGoBack()
    {
        QVERIFY(put("old", "mine"));
        SUCCEEDS(m_actions->rename("old", idOf("old"), QStringLiteral("new")));
        int moves = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2") {
                ++moves;
                moves == 1 ? replace("new", "second") : put("new", "third");
            }
            return 0;
        });
        const FileActionResult result = wait(m_actions->undo());
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.fileName, QByteArray("old"));
        QVERIFY2(result.reason.contains(QLatin1String("It has the name \"old\"")), qPrintable(result.reason));
        QCOMPARE(names(), (List{"new", "old"}));
        QCOMPARE(content("old"), QByteArray("second"));
        QCOMPARE(content("new"), QByteArray("third"));
    }

    void undoAfterTheEntryIsGone()
    {
        QVERIFY(put("old"));
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("folder")));
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("file")));
        SUCCEEDS(m_actions->rename("old", idOf("old"), QStringLiteral("new")));
        QVERIFY(::unlink(at("new").constData()) == 0 && ::unlink(at("file").constData()) == 0
                && ::rmdir(at("folder").constData()) == 0);
        for (int i = 0; i < 3; ++i) {
            FAILS(m_actions->undo(), SourceMissing);
        }
        QCOMPARE(names(), List());
    }

    void undoOfAReplacedNewEntry()
    {
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("folder")));
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("file")));
        QVERIFY(::rename(at("folder").constData(), at("moved").constData()) == 0 && putFolder("folder"));
        QVERIFY(replace("file", {}));
        FAILS(m_actions->undo(), ChangedSince);
        FAILS(m_actions->undo(), ChangedSince);
        QCOMPARE(names(), (List{"file", "folder", "moved"}));
    }

    void undoSeesANewFileWithTheSameInode()
    {
        FileCalls::setSameInode(true);
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("folder")));
        QVERIFY(::rmdir(at("folder").constData()) == 0);
        QVERIFY(waitForALaterTime(QFile::encodeName(s_guard->desktop())));
        QVERIFY(putFolder("folder"));
        FAILS(m_actions->undo(), ChangedSince);
        QCOMPARE(names(), List{"folder"});
    }

    void newEntryThatWasRenamedIsUndoneInSteps()
    {
        SUCCEEDS(m_actions->makeTextFile(QStringLiteral("New.txt")));
        SUCCEEDS(m_actions->rename("New.txt", idOf("New.txt"), QStringLiteral("Notes.txt")));
        QCOMPARE(m_actions->undoAction(), FileAction::Rename);
        SUCCEEDS(m_actions->undo());
        QCOMPARE(names(), List{"New.txt"});
        QCOMPARE(m_actions->undoAction(), FileAction::NewTextFile);
        SUCCEEDS(m_actions->undo());
        QCOMPARE(names(), List());
        QVERIFY(!m_actions->canUndo());
        QCOMPARE(m_actions->undoAction(), FileAction::NoAction);
    }

    /// A text for the user names the entry, also when the undo does nothing.
    void anUndoTellsItsNames()
    {
        const auto failedUndo = [this] {
            const FileActionResult result = wait(m_actions->undo());
            return result.error == FileActionError::NoError ? QByteArrayList{"no error"} : result.undoNames;
        };
        const auto made = [this](quint64 id, const QByteArray& name) {
            const FileActionResult result = wait(id);
            return result.error == FileActionError::NoError && result.undoNames.isEmpty() && result.fileName == name;
        };
        const FileActionResult nothing = wait(m_actions->undo());
        QCOMPARE(nothing.error, FileActionError::NothingToUndo);
        QCOMPARE(nothing.undoNames, QByteArrayList());

        QVERIFY(made(m_actions->makeFolder(QStringLiteral("Work")), "Work"));
        QCOMPARE(::rmdir(at("Work").constData()), 0);
        QCOMPARE(failedUndo(), QByteArrayList{"Work"});

        QVERIFY(made(m_actions->makeTextFile(QStringLiteral("a.txt")), "a.txt"));
        QVERIFY(made(m_actions->rename("a.txt", idOf("a.txt"), QStringLiteral("b.txt")), "b.txt"));
        QCOMPARE(::unlink(at("b.txt").constData()), 0);
        QCOMPARE(failedUndo(), QByteArrayList{"b.txt"});
        QCOMPARE(failedUndo(), QByteArrayList{"a.txt"});
    }

    void undoHasALimit()
    {
        for (int i = 1; i <= 52; ++i) {
            SUCCEEDS(m_actions->makeFolder(QStringLiteral("f%1").arg(i, 2, 10, QLatin1Char('0'))));
        }
        for (int i = 0; i < 50; ++i) {
            SUCCEEDS(m_actions->undo());
        }
        FAILS(m_actions->undo(), NothingToUndo);
        QCOMPARE(names(), (List{"f01", "f02"}));
    }

    void undoPropertiesChangeBeforeTheResult()
    {
        QSignalSpy changes(m_actions.get(), &FileActions::undoActionChanged);
        FileAction atEnd = FileAction::NoAction;
        connect(m_actions.get(), &FileActions::finished, m_actions.get(), [&] {
            atEnd = m_actions->undoAction();
        });
        QVERIFY(!m_actions->canUndo());
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("a")));
        QVERIFY(m_actions->canUndo());
        QCOMPARE(atEnd, FileAction::NewFolder);
        SUCCEEDS(m_actions->makeFolder(QStringLiteral("a")));
        QCOMPARE(changes.count(), 1);
        FAILS(m_actions->rename("gone", idOf("gone"), QStringLiteral("b")), SourceMissing);
        QCOMPARE(m_actions->undoAction(), FileAction::NewFolder);
        QCOMPARE(changes.count(), 1);
    }

    // ── The queue ──────────────────────────────────────────────────────────

    void actionsRunInTheOrderOfTheCalls()
    {
        QList<quint64> ids;
        for (int i = 0; i < 100; ++i) {
            ids.append(m_actions->makeTextFile(QStringLiteral("a")));
            ids.append(m_actions->makeLink("a", QStringLiteral("b")));
            ids.append(m_actions->undo());
            ids.append(m_actions->undo());
        }
        SUCCEEDS(ids.constLast());
        QCOMPARE(m_results.size(), ids.size());
        for (qsizetype i = 0; i < ids.size(); ++i) {
            QCOMPARE(m_results[i].id, ids[i]);
            QVERIFY2(m_results[i].error == FileActionError::NoError, qPrintable(m_results[i].reason));
        }
        QCOMPARE(names(), List());
    }

    void callsDoNotWait()
    {
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook(once("mkdirat", "a", [&] {
            started.release();
            goOn.acquire();
        }));
        const quint64 first = m_actions->makeFolder(QStringLiteral("a"));
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const quint64 second = m_actions->makeFolder(QStringLiteral("b"));
        QCoreApplication::processEvents();
        const bool isEmpty = m_results.isEmpty();
        goOn.release();
        QVERIFY(isStarted && isEmpty);
        SUCCEEDS(first);
        SUCCEEDS(second);
    }

    /// The folder of the call counts, and not the one at the start of the work.
    void folderOfTheCallCounts()
    {
        QVERIFY(putFolder("inner"));
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook(once("mkdirat", "held", [&] {
            started.release();
            goOn.acquire();
        }));
        const quint64 held = m_actions->makeFolder(QStringLiteral("held"));
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const quint64 first = m_actions->makeFolder(QStringLiteral("a"));
        m_actions->setFolder(s_guard->desktop() + QStringLiteral("/inner"));
        const quint64 second = m_actions->makeFolder(QStringLiteral("b"));
        goOn.release();
        QVERIFY(isStarted);
        SUCCEEDS(held);
        SUCCEEDS(first);
        SUCCEEDS(second);
        QCOMPARE(names(), (List{"a", "held", "inner"}));
        QVERIFY(S_ISDIR(modeOf("inner/b")));
    }

    void destructorDropsWaitingActions()
    {
        QVERIFY(put("old", "text"));
        // A change of case has two steps. The first one waits for the destructor.
        // A busy machine can take more than its 500 ms for the rest, so there
        // are more tries to see that it waits.
        bool hasWaited = false;
        for (int i = 0; i < 20 && !hasWaited; ++i) {
            QVERIFY(i == 0 || ::rename(at("Old").constData(), at("old").constData()) == 0);
            m_actions = std::make_unique<FileActions>();
            connect(m_actions.get(), &FileActions::finished, this, [this](const FileActionResult& result) {
                m_results.append(result);
            });
            m_actions->setFolder(s_guard->desktop());
            QSemaphore started;
            std::atomic<bool> isEnding = false;
            FileCalls::setIgnoresCase(true);
            FileCalls::setHook([&, isFirst = true](const Call& call) mutable {
                if (call.function == "renameat2" && std::exchange(isFirst, false)) {
                    started.release();
                    FileCalls::waitUntilMainWaits(isEnding);
                }
                return 0;
            });
            m_actions->rename("old", idOf("old"), QStringLiteral("Old"));
            m_actions->makeFolder(QStringLiteral("late"));
            m_actions->undo();
            const bool isStarted = started.tryAcquire(1, kTimeoutMs);
            isEnding = true;
            m_actions.reset();
            hasWaited = names() == List{"Old"};
            FileCalls::end();
            QVERIFY(isStarted);
            QCOMPARE(names(), List{"Old"});
            QVERIFY(m_results.isEmpty());
        }
        QVERIFY(hasWaited);
    }

    /// The disk hangs, as a dead network folder does.
    void destructorDoesNotHang()
    {
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "mkdirat") {
                started.release();
                goOn.acquire();
            }
            return 0;
        });
        m_actions->makeFolder(QStringLiteral("a"));
        m_actions->makeFolder(QStringLiteral("b"));
        QVERIFY(started.tryAcquire(1, kTimeoutMs));
        QElapsedTimer timer;
        timer.start();
        m_actions.reset();
        const qint64 elapsed = timer.elapsed();
        goOn.release(10);
        QVERIFY(FileCalls::waitForThreads());
        QVERIFY2(elapsed < kTimeoutMs, qPrintable(QString::number(elapsed)));
        QCOMPARE(names(), List{"a"}); // the action still came to its end
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication app(argc, argv);
    FileActionsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_fileactions.moc"
