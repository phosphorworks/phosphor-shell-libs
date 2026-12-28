// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The guard of the file tests. A child process shows that it really ends the
// program: this program starts itself with GUARD_BREAK set.

#include "filetestguard.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTest>

#include <csignal>
#include <cstdio>

#include <fcntl.h>
#include <unistd.h>

namespace {
const FileTestGuard* s_guard = nullptr;
}

class FileTestGuardTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        s_guard->resetDesktop();
        s_guard->checkEnvironment();
    }

    void everyPathIsInTheFolder()
    {
        QCOMPARE(QDir::homePath(), s_guard->home());
        QCOMPARE(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), s_guard->desktop());
        QCOMPARE(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QLatin1String("/Trash"),
                 s_guard->trash());
        QVERIFY(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation).startsWith(s_guard->root()));
        QVERIFY(QDir(s_guard->desktop()).exists());
    }

    void resetRemovesEachFile()
    {
        const QByteArray folder = QFile::encodeName(s_guard->desktop());
        const QString kept = s_guard->home() + QLatin1String("/kept");
        QVERIFY(QDir().mkpath(kept + QLatin1String("/x")));
        QVERIFY(QFile::link(kept, s_guard->desktop() + QLatin1String("/link")));
        const QByteArray name = folder + "/bad-\xff";
        const int file = ::open(name.constData(), O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
        if (file >= 0) { // some file systems take only UTF-8 names
            ::close(file);
        }
        s_guard->resetDesktop();
        QVERIFY(::access(name.constData(), F_OK) != 0);
        QVERIFY(
            QDir(s_guard->desktop()).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot));
        QVERIFY(QDir(kept + QLatin1String("/x")).exists()); // the target of the link
    }

    void theRealSessionIsOutOfReach()
    {
        QProcess child;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("GUARD_BREAK"), QStringLiteral("print session"));
        environment.insert(QStringLiteral("TMPDIR"), s_guard->root());
        // The variables of a session, with names that lead nowhere.
        environment.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), QStringLiteral("unix:path=/real/bus"));
        environment.insert(QStringLiteral("WAYLAND_DISPLAY"), QStringLiteral("/real/wayland"));
        environment.insert(QStringLiteral("WAYLAND_SOCKET"), QStringLiteral("99"));
        environment.insert(QStringLiteral("DISPLAY"), QStringLiteral(":99"));
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY(child.waitForFinished());
        QCOMPARE(child.exitCode(), 0);
        const QByteArrayList lines = child.readAllStandardOutput().split('\n');
        QCOMPARE(lines.size(), 6);
        QVERIFY2(lines[0].startsWith(QByteArray("unix:path=" + QFile::encodeName(s_guard->root()) + '/')),
                 lines[0].constData());
        QCOMPARE(lines[1], QByteArray("offscreen"));
        QCOMPARE(lines[2], QByteArray("unset"));
        QCOMPARE(lines[3], QByteArray("unset"));
        QCOMPARE(lines[4], QByteArray("unset"));
    }

    void containsResolvesLinks()
    {
        const QString desktop = s_guard->desktop();
        QVERIFY(s_guard->contains(desktop));
        QVERIFY(s_guard->contains(desktop + QLatin1String("/not/there/yet")));
        QVERIFY(!s_guard->contains(QStringLiteral("/")));
        QVERIFY(!s_guard->contains(QStringLiteral("relative")));
        QVERIFY(!s_guard->contains(s_guard->root() + QLatin1String("-other")));
        QVERIFY(!s_guard->contains(desktop + QLatin1String("/../../../x")));

        QVERIFY(QFile::link(QStringLiteral("/"), desktop + QLatin1String("/out")));
        QVERIFY(!s_guard->contains(desktop + QLatin1String("/out/x")));
        QVERIFY(QFile::link(QStringLiteral("/not-there-at-all/x"), desktop + QLatin1String("/dangling")));
        QVERIFY(!s_guard->contains(desktop + QLatin1String("/dangling")));
        QVERIFY(QFile::link(QStringLiteral("loop"), desktop + QLatin1String("/loop")));
        QVERIFY(!s_guard->contains(desktop + QLatin1String("/loop")));
        QVERIFY(QFile::link(s_guard->home(), desktop + QLatin1String("/in")));
        QVERIFY(s_guard->contains(desktop + QLatin1String("/in/x")));
    }

    void endsTheProgram_data()
    {
        QTest::addColumn<QString>("fault");
        QTest::addColumn<bool>("ends");
        QTest::newRow("no fault") << QStringLiteral("none") << false;
        QTest::newRow("home") << QStringLiteral("home") << true;
        QTest::newRow("data home") << QStringLiteral("data") << true;
        QTest::newRow("runtime folder") << QStringLiteral("runtime") << true;
        QTest::newRow("desktop value") << QStringLiteral("desktop") << true;
        QTest::newRow("desktop link") << QStringLiteral("desktop-link") << true;
        QTest::newRow("trash link") << QStringLiteral("trash-link") << true;
        QTest::newRow("no limit for the library") << QStringLiteral("no-root") << true;
        QTest::newRow("other limit for the library") << QStringLiteral("other-root") << true;
        QTest::newRow("disk") << QStringLiteral("disk") << true;
        QTest::newRow("session bus") << QStringLiteral("bus") << true;
        QTest::newRow("one path") << QStringLiteral("path") << true;
    }

    void endsTheProgram()
    {
        QFETCH(QString, fault);
        QFETCH(bool, ends);
        QProcess child;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("GUARD_BREAK"), fault);
        // The child cannot remove its folder when it aborts.
        environment.insert(QStringLiteral("TMPDIR"), s_guard->root());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY(child.waitForFinished());
        const QByteArray errors = child.readAllStandardError();
        QCOMPARE(child.exitStatus(), ends ? QProcess::CrashExit : QProcess::NormalExit);
        QCOMPARE(child.exitCode(), ends ? SIGABRT : 0);
        const bool hasLimit = !fault.endsWith(QLatin1String("-root"));
        QCOMPARE(errors.contains(hasLimit ? "outside of the test folder" : "does not know the test folder"), ends);
    }
};

/// Breaks one path, and then checks as a test does. It only reads the paths
/// that are outside.
static int breakGuard(const QByteArray& fault)
{
    const FileTestGuard guard;
    if (fault == "print session") {
        for (const char* variable :
             {"DBUS_SESSION_BUS_ADDRESS", "QT_QPA_PLATFORM", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DISPLAY"}) {
            std::puts(qEnvironmentVariableIsSet(variable) ? qgetenv(variable).constData() : "unset");
        }
        return 0;
    }
    const QString outside = QStringLiteral("/not-in-the-test-folder");
    if (fault == "home") {
        qputenv("HOME", "/not-in-the-test-folder");
    } else if (fault == "data") {
        qputenv("XDG_DATA_HOME", "/not-in-the-test-folder");
    } else if (fault == "runtime") {
        qunsetenv("XDG_RUNTIME_DIR");
    } else if (fault == "desktop") {
        guard.setDesktopValue("/not-in-the-test-folder");
    } else if (fault == "desktop-link") {
        QDir().rmdir(guard.desktop());
        QFile::link(outside, guard.desktop());
    } else if (fault == "trash-link") {
        QFile::link(outside, guard.trash());
    } else if (fault == "no-root") {
        qunsetenv("PHOSPHOR_SERVICE_FILES_TEST_ROOT");
    } else if (fault == "other-root") {
        qputenv("PHOSPHOR_SERVICE_FILES_TEST_ROOT", "/");
    } else if (fault == "disk") {
        guard.setDisks({{outside, 1}});
    } else if (fault == "bus") {
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/not-in-the-test-folder");
    } else if (fault == "path") {
        guard.check(outside);
    }
    guard.checkEnvironment();
    return 0;
}

int main(int argc, char** argv)
{
    if (const QByteArray fault = qgetenv("GUARD_BREAK"); !fault.isEmpty()) {
        return breakGuard(fault);
    }
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication app(argc, argv);
    FileTestGuardTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_filetestguard.moc"
