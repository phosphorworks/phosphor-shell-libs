// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The library must never reach a trash outside of the folder of the test. The
// program starts itself with GUARD_BREAK set. That child breaks its
// environment, and then moves a file to the trash, empties the trash or counts
// it. The library must end it with SIGABRT before a file changes.
//
// "Outside" is the folder of the parent here. So no file of the user is in
// danger, also when the library has a fault.

#include "fileids.h"
#include "trashtest.h"

#include <PhosphorServiceFiles/TrashState.h>

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTest>

#include <csignal>
#include <cstdio>

#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;

namespace {

/// The ids of entries of the desktop folder, as the model gives them.
QStringList idsOf(const QByteArrayList& names)
{
    return FileIds::idsIn(desktop(), names);
}

quint64 mountOf(const QByteArray& path)
{
    struct statx info{};
    ::statx(AT_FDCWD, path.constData(), 0, STATX_MNT_ID, &info);
    return info.stx_mnt_id;
}

int runChild(const QByteArray& fault, int argc, char** argv)
{
    const rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore);
    const QByteArray outside = qgetenv("GUARD_OUTSIDE");
    const QByteArray action = qgetenv("GUARD_ACTION");
    const FileTestGuard guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    if (!put(desktop() + "/a.txt", "text") || !putTrashed(trash(), "old")) {
        return 2;
    }
    std::printf("%s\n", root().constData());
    std::fflush(stdout);

    Actions actions;
    if (fault == "no-home") {
        qunsetenv("HOME");
        qunsetenv("XDG_DATA_HOME");
    } else if (fault == "no-home-with-data") {
        qunsetenv("HOME");
    } else if (fault == "data") {
        qputenv("XDG_DATA_HOME", outside);
    } else if (fault == "data-dots") {
        qputenv("XDG_DATA_HOME", QByteArray(root() + "/home/../../outside"));
    } else if (fault == "data-link") {
        putLink(root() + "/link", outside);
        qputenv("XDG_DATA_HOME", QByteArray(root() + "/link"));
    } else if (fault == "no-guard") {
        // What CTest sets for a test that makes no guard.
        qputenv("PHOSPHOR_SERVICE_FILES_TEST_ROOT", "none");
    } else if (fault == "empty-variable") {
        // As from `VAR= program`. It must forbid all, and not switch the guard
        // off.
        qputenv("PHOSPHOR_SERVICE_FILES_TEST_ROOT", "");
    } else if (fault == "disk") {
        const QByteArray line =
            QByteArray::number(mountOf(outside)) + " 1 8:1 / " + outside + " rw - ext4 /dev/test rw\n";
        put(root() + "/mountinfo", line);
        clear(root() + "/home/.local/share/Trash");
        putLink(root() + "/home/.local/share/Trash", "nowhere"); // no trash in the home
    } else if (fault == "folder") {
        actions->setFolder(QFile::decodeName(outside));
    }
    if (action == "move") {
        return actions.wait(actions->moveToTrash({"a.txt"}, idsOf({"a.txt"}))).error == FileActionError::NoError ? 0
                                                                                                                 : 3;
    }
    if (action == "undo") {
        const quint64 made = actions->makeTextFile(QStringLiteral("a"));
        return actions.wait(made).error == FileActionError::NoError
                && actions.wait(actions->undo()).error == FileActionError::NoError
            ? 0
            : 3;
    }
    if (action == "empty") {
        return actions.empty().error == FileActionError::NoError ? 0 : 3;
    }
    TrashState state;
    return QTest::qWaitFor(
               [&state] {
                   return state.count() == 1;
               },
               2000)
        ? 0
        : 3;
}

} // namespace

class TrashGuardTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theLibraryEndsTheProgram_data()
    {
        QTest::addColumn<QByteArray>("fault");
        QTest::addColumn<QByteArray>("action");
        QTest::addColumn<bool>("ends");
        for (const char* const action : {"move", "undo", "empty", "count"}) {
            QTest::addRow("no fault, %s", action) << QByteArray("none") << QByteArray(action) << false;
            for (const char* const fault :
                 {"no-home", "no-home-with-data", "data", "data-dots", "data-link", "no-guard", "disk"}) {
                // The files are on the disk of the home, so these two do not
                // look for another trash.
                const bool looks =
                    qstrcmp(fault, "disk") != 0 || (qstrcmp(action, "move") != 0 && qstrcmp(action, "undo") != 0);
                if (looks) {
                    QTest::addRow("%s, %s", fault, action) << QByteArray(fault) << QByteArray(action) << true;
                }
            }
        }
        // Only these two. Without the guard, the others would read the list of
        // the real disks.
        QTest::newRow("empty-variable, move") << QByteArray("empty-variable") << QByteArray("move") << true;
        QTest::newRow("empty-variable, undo") << QByteArray("empty-variable") << QByteArray("undo") << true;
        QTest::newRow("folder, move") << QByteArray("folder") << QByteArray("move") << true;
        QTest::newRow("folder, undo") << QByteArray("folder") << QByteArray("undo") << true;
    }

    void theLibraryEndsTheProgram()
    {
        QFETCH(QByteArray, fault);
        QFETCH(QByteArray, action);
        QFETCH(bool, ends);
        const QByteArray outside = root() + "/outside";
        clear(outside);
        // Each form of a trash is there, with an entry.
        const QByteArray user = QByteArray::number(::getuid());
        QVERIFY(put(root() + "/keep") && putFolder(outside) && put(outside + "/a.txt", "outside"));
        for (const QByteArray& name : {QByteArray("/Trash"), QByteArray("/.Trash-" + user)}) {
            QVERIFY(putTrashed(outside + name, "precious"));
        }

        QProcess child;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("GUARD_BREAK"), QString::fromLatin1(fault));
        environment.insert(QStringLiteral("GUARD_ACTION"), QString::fromLatin1(action));
        environment.insert(QStringLiteral("GUARD_OUTSIDE"), QFile::decodeName(outside));
        environment.insert(QStringLiteral("TMPDIR"), QFile::decodeName(root()));
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY(child.waitForFinished());
        const QByteArray errors = child.readAllStandardError();
        QVERIFY2(child.exitStatus() == (ends ? QProcess::CrashExit : QProcess::NormalExit), errors.constData());
        QCOMPARE(child.exitCode(), ends ? SIGABRT : 0);
        QCOMPARE(errors.contains("the trash path is outside of the test folder"), ends);

        for (const QByteArray& name : {QByteArray("/Trash"), QByteArray("/.Trash-" + user)}) {
            QCOMPARE(names(outside + name + "/files"), QByteArrayList{"precious"});
            QCOMPARE(content(outside + name + "/files/precious"), QByteArray("text"));
        }
        QCOMPARE(names(outside), (QByteArrayList{".Trash-" + user, "Trash", "a.txt"}));
        QCOMPARE(content(outside + "/a.txt"), QByteArray("outside"));
        if (ends) {
            const QByteArray home = child.readAllStandardOutput().trimmed() + "/home";
            QVERIFY(home.startsWith(QByteArray(root() + '/')));
            QCOMPARE(content(home + "/Desktop/a.txt"), QByteArray("text"));
            QVERIFY(!exists(home + "/Desktop/a") || action == "undo");
            if (fault != "disk") {
                QCOMPARE(names(home + "/.local/share/Trash/files"), QByteArrayList{"old"});
            }
        }
    }
};

int main(int argc, char** argv)
{
    if (const QByteArray fault = qgetenv("GUARD_BREAK"); !fault.isEmpty()) {
        return runChild(fault, argc, argv);
    }
    const FileTestGuard guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    TrashGuardTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_trashguard.moc"
