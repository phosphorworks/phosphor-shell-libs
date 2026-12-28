// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A program can call std::exit() while actions wait. The action that runs must
// come to its end, and the others must not start. The program starts itself
// with EXIT_MODE set, and that child exits.

#include "filecalls.h"
#include "filetestguard.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSemaphore>
#include <QTest>

#include <atomic>
#include <cstdio>
#include <cstdlib>

#include <sys/resource.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

const FileTestGuard* s_guard = nullptr;

constexpr int kTimeoutMs = 30000;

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
    static std::atomic<bool> isEnding = false;
    const bool hangs = mode == "hang";
    // A change of case on a disk that ignores case has more than one step.
    FileCalls::setIgnoresCase(true);
    FileCalls::setHook([hangs](const FileCalls::Call& call) {
        if (call.function == "renameat2") {
            started.release();
            while (hangs) {
                ::pause();
            }
            FileCalls::waitUntilMainWaits(isEnding);
        }
        return 0;
    });
    FileActions actions;
    actions.setFolder(guard.desktop());
    actions.rename("old", QStringLiteral("Old"));
    actions.makeFolder(QStringLiteral("late"));
    actions.undo();
    if (!started.tryAcquire(1, kTimeoutMs)) {
        return 3;
    }
    isEnding = true;
    std::exit(0);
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
};

int main(int argc, char** argv)
{
    if (const QByteArray mode = qgetenv("EXIT_MODE"); !mode.isEmpty()) {
        return runChild(mode, argc, argv);
    }
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication app(argc, argv);
    ActionsExitTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_actionsexit.moc"
