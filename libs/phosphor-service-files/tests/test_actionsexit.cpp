// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A program can call std::exit() while actions wait. The action that runs must
// come to its end, and the others must not start. The program starts itself
// with EXIT_MODE set, and that child exits.

#include "filecalls.h"
#include "filetestguard.h"

#include <PhosphorServiceFiles/FileActions.h>
#include <PhosphorServiceFiles/FileShare.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSemaphore>
#include <QTest>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

const FileTestGuard* s_guard = nullptr;

constexpr int kTimeoutMs = 30000;

/// True from the exit on, just before the library ends its threads.
std::atomic<bool> s_isEnding = false;

/// Only `std::exit()` sets `s_isEnding`. The handlers run in the reverse order,
/// so this one comes before that of the library. Call it when its threads run.
[[noreturn]] void exitNow()
{
    std::atexit([] {
        s_isEnding = true;
    });
    std::exit(0);
}

int runChild(const QByteArray& mode, int argc, char** argv)
{
    const rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore); // a crash leaves no core file
    const FileTestGuard guard;
    guard.check(guard.desktop());
    QFile file(guard.desktop() + QStringLiteral("/old"));
    if (!file.open(QIODevice::WriteOnly) || file.write("text") != 4) {
        return 2;
    }
    file.close();
    std::printf("%s\n", QFile::encodeName(guard.desktop()).constData());
    std::fflush(stdout);

    QCoreApplication app(argc, argv);
    static QSemaphore started;
    const bool hangs = mode == "hang";
    // A change of case on a disk that ignores case has more than one step.
    FileCalls::setIgnoresCase(true);
    FileCalls::setHook([hangs](const FileCalls::Call& call) {
        if (call.function == "renameat2") {
            started.release();
            while (hangs) {
                ::pause();
            }
            FileCalls::waitUntilMainWaits(s_isEnding);
        }
        return 0;
    });
    FileActions actions;
    actions.setFolder(guard.desktop());
    actions.rename("old", FileCalls::idAt(QFile::encodeName(guard.desktop()) + "/old"), QStringLiteral("Old"));
    actions.makeFolder(QStringLiteral("late"));
    actions.undo();
    if (!started.tryAcquire(1, kTimeoutMs)) {
        return 3;
    }
    exitNow();
}

/// Exit codes of the child of a drag.
constexpr int kOpenedTooLate = 4;
constexpr int kCalledTooLate = 5;

/// The program ends while a drag opens its files. No later file is opened, and nobody calls the bus.
int runDragChild(const QByteArray& mode, int argc, char** argv)
{
    const rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore);
    const FileTestGuard guard;
    guard.checkEnvironment();
    const QByteArray folder = QFile::encodeName(guard.desktop());
    const QByteArrayList names = mode == "drag" ? QByteArrayList{"one", "two"} : QByteArrayList{"one"};
    for (const QByteArray& name : names) {
        const QString path = QFile::decodeName(folder + '/' + name);
        guard.check(path);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write("text") != 4) {
            return 2;
        }
    }
    // A bus that only takes the connection. The address of the guard is in its own folder.
    const QByteArray socketPath = qgetenv("DBUS_SESSION_BUS_ADDRESS").sliced(qstrlen("unix:path="));
    guard.check(QFile::decodeName(socketPath));
    static int s_bus = -1;
    s_bus = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (socketPath.size() >= qsizetype(sizeof address.sun_path)) {
        std::fprintf(stderr, "The path of the temporary folder is too long for a socket\n");
        return 2;
    }
    std::memcpy(address.sun_path, socketPath.constData(), std::size_t(socketPath.size()));
    if (::bind(s_bus, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 || ::listen(s_bus, 1) != 0) {
        return 2;
    }
    // Before the first thread, so it runs after the handler of the library.
    std::atexit([] {
        if (::accept(s_bus, nullptr, nullptr) >= 0) {
            std::_Exit(kCalledTooLate);
        }
    });

    QCoreApplication app(argc, argv);
    static QSemaphore started;
    FileCalls::setHook([](const FileCalls::Call& call) {
        if (call.function == "openat" && call.from == "one") {
            started.release();
            FileCalls::waitUntilMainWaits(s_isEnding);
        } else if (call.function == "openat" && call.from == "two") {
            std::_Exit(kOpenedTooLate);
        }
        return 0;
    });
    // It lives during the exit, so nothing ends the drag.
    FileShare share;
    share.setFolder(guard.desktop());
    if (share.prepare(names, FileCalls::idsIn(folder, names)) == 0 || !started.tryAcquire(1, kTimeoutMs)) {
        return 3;
    }
    exitNow();
}

/// The program ends in the middle of a copy, at its question, or at the last step of a `pack()`.
int runCopyChild(const QByteArray& mode, int argc, char** argv)
{
    const rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore);
    const FileTestGuard guard;
    const QString source = (mode == "pack" ? guard.desktop() : guard.root()) + QStringLiteral("/old");
    guard.check(source);
    QFile file(source);
    if (!file.open(QIODevice::WriteOnly) || file.write(QByteArray(3000000, 'x')) != 3000000) {
        return 2;
    }
    file.close();
    if (mode == "question" && !QFile::copy(source, guard.desktop() + QStringLiteral("/old"))) {
        return 2;
    }
    std::printf("%s\n", QFile::encodeName(guard.desktop()).constData());
    std::fflush(stdout);

    QCoreApplication app(argc, argv);
    static std::atomic<bool> isInFile = false;
    FileCalls::setHook([](const FileCalls::Call& call) {
        const bool isLong = call.function == "copy_file_range" || call.function == "fsync";
        if (isLong && !isInFile.exchange(true)) {
            FileCalls::waitUntilMainWaits(s_isEnding);
        }
        return call.function == "ioctl" ? EOPNOTSUPP : 0; // no reflink
    });
    FileActions actions;
    actions.setFolder(guard.desktop());
    bool isAsked = false;
    QObject::connect(&actions, &FileActions::conflict, &app, [&isAsked] {
        isAsked = true;
    });
    if (mode == "pack") {
        FileCalls::setSkipsSync(true); // a slow disk could take the 500 ms that the exit gives to the removal
        actions.pack({"old"}, FileCalls::idsIn(QFile::encodeName(guard.desktop()), {"old"}), QStringLiteral("old.zip"));
    } else {
        actions.copyHere({QFile::encodeName(source)});
    }
    if (!QTest::qWaitFor(
            [&] {
                return isInFile || isAsked;
            },
            kTimeoutMs)) {
        return 3;
    }
    exitNow();
}

} // namespace

class ActionsExitTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
    }

    void exitEndsTheAction_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("slow disk") << QStringLiteral("slow");
        QTest::newRow("disk that hangs") << QStringLiteral("hang");
    }

    void exitEndsTheAction()
    {
        QFETCH(QString, mode);
        const bool hangs = mode == QLatin1String("hang");
        // The exit waits 500 ms at most. A busy machine can take more for the
        // rest of the action, so there are more tries to see that it waits.
        bool hasWaited = false;
        for (int i = 0; i < 20 && !hasWaited; ++i) {
            QProcess child;
            child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
            QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
            environment.insert(QStringLiteral("EXIT_MODE"), mode);
            // An exit skips the destructor that removes the folder of the child.
            environment.insert(QStringLiteral("TMPDIR"), s_guard->root());
            child.setProcessEnvironment(environment);
            child.start(QCoreApplication::applicationFilePath(), QStringList());
            QVERIFY2(child.waitForFinished(kTimeoutMs), "the exit does not end");
            QCOMPARE(child.exitStatus(), QProcess::NormalExit);
            QCOMPARE(child.exitCode(), 0);
            const QString folder = QFile::decodeName(child.readAllStandardOutput().trimmed());
            QVERIFY(s_guard->contains(folder));
            const QStringList names = QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
            QCOMPARE(names.size(), 1);
            QFile file(folder + QLatin1Char('/') + names[0]);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), QByteArray("text"));
            QVERIFY(!hangs || names[0] == QLatin1String("old"));
            hasWaited = hangs || names[0] == QLatin1String("Old");
        }
        QVERIFY(hasWaited);
    }

    /// No incomplete file has the name of the copy.
    void exitEndsTheCopy_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<int>("count");
        QTest::newRow("in a file") << QStringLiteral("copy") << 0;
        QTest::newRow("at the question") << QStringLiteral("question") << 1;
        QTest::newRow("at the end of an archive") << QStringLiteral("pack") << 1; // only the packed file
    }

    void exitEndsTheCopy()
    {
        QFETCH(QString, mode);
        QFETCH(int, count);
        QProcess child;
        child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("EXIT_MODE"), mode);
        environment.insert(QStringLiteral("TMPDIR"), s_guard->root());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY2(child.waitForFinished(kTimeoutMs), "the exit does not end");
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 0);
        const QString folder = QFile::decodeName(child.readAllStandardOutput().trimmed());
        QVERIFY(s_guard->contains(folder));
        QCOMPARE(QDir(folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size(), count);
        if (mode == QLatin1String("pack")) { // no hidden part too
            QCOMPARE(QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
                     QStringList{QStringLiteral("old")});
        }
    }

    void exitEndsTheDrag_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("one more file to open") << QStringLiteral("drag");
        QTest::newRow("the bus is next") << QStringLiteral("drag, last file");
    }

    void exitEndsTheDrag()
    {
        QFETCH(QString, mode);
        QProcess child;
        child.setProcessChannelMode(QProcess::ForwardedChannels);
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("EXIT_MODE"), mode);
        environment.insert(QStringLiteral("TMPDIR"), s_guard->root());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY2(child.waitForFinished(kTimeoutMs), "the exit does not end");
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 0);
    }
};

int main(int argc, char** argv)
{
    if (const QByteArray mode = qgetenv("EXIT_MODE"); !mode.isEmpty()) {
        if (mode.startsWith("drag")) {
            return runDragChild(mode, argc, argv);
        }
        const bool isCopy = mode == "copy" || mode == "question" || mode == "pack";
        return isCopy ? runCopyChild(mode, argc, argv) : runChild(mode, argc, argv);
    }
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication app(argc, argv);
    ActionsExitTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_actionsexit.moc"
