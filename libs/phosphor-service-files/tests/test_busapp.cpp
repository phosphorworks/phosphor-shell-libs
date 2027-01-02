// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// An app that the session bus has to start first. The bus of CTest can start no
// app, so the test runs itself again on a bus of its own. That bus knows one
// service file, in the folder of the guard. The app is a copy of this program
// in the same folder.

#include "filetestguard.h"

#include <PhosphorServiceFiles/FileOpener.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <memory>

#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

constexpr int kTimeoutMs = 30000;
constexpr const char* kFolder = "BUS_APP_FOLDER";
constexpr const char* kName = "org.example.Bus-Started";

bool put(const FileTestGuard& guard, const QString& path, const QByteArray& content)
{
    guard.check(path);
    QFile file(path);
    return QDir().mkpath(path.first(path.lastIndexOf(u'/'))) && file.open(QIODevice::WriteOnly)
        && file.write(content) == content.size() && file.flush();
}

/// The app. It writes down what it opens, and ends.
class StartedApp : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Application")

public:
    explicit StartedApp(const QString& output)
        : m_output(output)
    {
    }

public Q_SLOTS:
    void Open(const QStringList& uris, const QVariantMap& platformData)
    {
        QFile file(m_output + QLatin1String(".new"));
        if (file.open(QIODevice::WriteOnly)) {
            file.write((uris + QStringList{platformData.value(QStringLiteral("activation-token")).toString()})
                           .join(u'\n')
                           .toUtf8());
            file.close();
            QFile::rename(file.fileName(), m_output);
        }
        // The answer goes first.
        QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
    }

private:
    QString m_output;
};

int runApp(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    StartedApp app(QFile::decodeName(argv[2]));
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QStringLiteral("/org/example/Bus_Started"), &app, QDBusConnection::ExportAllSlots)
        || !bus.registerService(QLatin1String(kName))) {
        return 1;
    }
    QTimer::singleShot(kTimeoutMs, &application, [] {
        QCoreApplication::exit(1);
    });
    return QCoreApplication::exec();
}

/// A file manager. It writes down what it shows.
class FakeFileManager : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")

public:
    enum class Way {
        Shows,
        Refuses,
        IsSilent
    };
    Way way = Way::Shows;
    QList<QStringList> calls;
    /// The last call with no answer.
    QDBusMessage waiting;

public Q_SLOTS:
    void ShowItems(const QStringList& uris, const QString& startupId)
    {
        calls.append(uris + QStringList{startupId});
        if (way == Way::Refuses) {
            sendErrorReply(QDBusError::Failed, QStringLiteral("no"));
        } else if (way == Way::IsSilent) {
            setDelayedReply(true);
            waiting = message();
        }
    }
};

} // namespace

class BusAppTest : public QObject
{
    Q_OBJECT

    const FileTestGuard& m_guard;
    /// The socket of the own bus, or empty in the first process.
    QByteArray m_busSocket;

public:
    BusAppTest(const FileTestGuard& guard, const QByteArray& busSocket)
        : m_guard(guard)
        , m_busSocket(busSocket)
    {
    }

private Q_SLOTS:
    /// Qt keeps the first connection of a process, and this process makes no other one.
    void showInAFolderWithNoBus()
    {
        if (!m_busSocket.isEmpty()) {
            return; // it has a bus
        }
        const QString root = m_guard.root();
        const QString program = root + QLatin1String("/bin/files");
        const QString output = root + QLatin1String("/shown");
        QVERIFY(put(m_guard, program,
                    "#!/bin/sh\nprintf %s \"$1\" > '" + QFile::encodeName(output) + ".new'\nmv '"
                        + QFile::encodeName(output) + ".new' '" + QFile::encodeName(output) + "'\n"));
        QVERIFY(QFile::setPermissions(program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const QByteArray before = qgetenv("XDG_DATA_DIRS");
        const auto restore = qScopeGuard([&before] {
            qputenv("XDG_DATA_DIRS", before);
        });
        qputenv("XDG_DATA_DIRS", QByteArray(QFile::encodeName(root) + "/no-bus"));
        QVERIFY(put(m_guard, root + QLatin1String("/no-bus/applications/files.desktop"),
                    "[Desktop Entry]\nType=Application\nName=Files\nMimeType=inode/directory;\nExec="
                        + QFile::encodeName(program) + " %U\n"));
        QVERIFY(put(m_guard, m_guard.desktop() + QLatin1String("/a.txt"), "x"));

        FileOpener opener;
        QList<FileOpenResult> results;
        connect(&opener, &FileOpener::finished, this, [&results](const FileOpenResult& result) {
            results.append(result);
        });
        opener.setFolder(m_guard.desktop());
        opener.showInFolder("a.txt");
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, kTimeoutMs);
        QVERIFY(!QDBusConnection::sessionBus().isConnected());
        QVERIFY2(results[0].error == FileOpener::Error::NoError, qPrintable(results[0].reason));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(output), kTimeoutMs);
        QFile file(output);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("file://" + QFile::encodeName(m_guard.desktop())));
    }

    void onABusOfItsOwn()
    {
        if (!m_busSocket.isEmpty()) {
            return; // startedByTheBus() has the test
        }
        const QString runner = QStandardPaths::findExecutable(QStringLiteral("dbus-run-session"));
        if (runner.isEmpty()) {
            QSKIP("needs dbus-run-session");
        }
        const QString root = m_guard.root();
        const QString app = root + QLatin1String("/bin/app");
        QVERIFY(QDir().mkpath(root + QLatin1String("/bin")));
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), app));
        QVERIFY(put(m_guard, root + QLatin1String("/services/") + QLatin1String(kName) + QLatin1String(".service"),
                    "[D-BUS Service]\nName=" + QByteArray(kName) + "\nExec=" + QFile::encodeName(app) + " --app "
                        + QFile::encodeName(root) + "/opened\n"));
        // The address of a socket is short. It names no "tmpdir", because an older
        // bus makes a socket with no file then.
        QTemporaryDir socketFolder(QStringLiteral("/tmp/bus-XXXXXX"));
        QVERIFY(socketFolder.isValid());
        const QString settings = root + QLatin1String("/bus.conf");
        QVERIFY(put(m_guard, settings,
                    "<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\"\n"
                    "\"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
                    "<busconfig><type>session</type><listen>unix:path="
                        + QFile::encodeName(socketFolder.path())
                        + "/bus</listen><auth>EXTERNAL</auth>\n"
                          "<servicedir>"
                        + QFile::encodeName(root)
                        + "/services</servicedir>\n"
                          "<policy context=\"default\"><allow send_destination=\"*\" eavesdrop=\"true\"/>\n"
                          "<allow eavesdrop=\"true\"/><allow own=\"*\"/></policy></busconfig>\n"));
        QProcess child;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QLatin1String(kFolder), root);
        child.setProcessEnvironment(environment);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(runner,
                    {QStringLiteral("--config-file=") + settings, QStringLiteral("--"),
                     QCoreApplication::applicationFilePath()});
        QVERIFY(child.waitForFinished(3 * kTimeoutMs));
        const QByteArray output = child.readAll();
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
    }

    void startedByTheBus()
    {
        if (m_busSocket.isEmpty()) {
            return; // onABusOfItsOwn() runs it
        }
        // The address of FileTestGuard leads to no bus.
        const QByteArray link = qgetenv("DBUS_SESSION_BUS_ADDRESS").sliced(qstrlen("unix:path="));
        m_guard.check(QFile::decodeName(link));
        QCOMPARE(::symlink(m_busSocket.constData(), link.constData()), 0);

        const QString apps = m_guard.root() + QLatin1String("/system/applications/");
        qputenv("XDG_DATA_DIRS", QByteArray(QFile::encodeName(m_guard.root()) + "/system"));
        const QByteArray text = "[Desktop Entry]\nType=Application\nName=Bus\nDBusActivatable=true\nMimeType=";
        // The MIME database is not there, so Qt knows only this type.
        QVERIFY(put(m_guard, apps + QLatin1String(kName) + QLatin1String(".desktop"), text + "inode/directory;\n"));
        QVERIFY(put(m_guard, apps + QLatin1String("org.example.Unknown.desktop"), text + "audio/flac;\n"));
        QVERIFY(QDir().mkpath(m_guard.desktop() + QLatin1String("/a folder")));

        FileOpener opener;
        QList<FileOpenResult> results;
        connect(&opener, &FileOpener::finished, this, [&results](const FileOpenResult& result) {
            results.append(result);
        });
        opener.setFolder(m_guard.desktop());
        opener.open({"a folder"}, QStringLiteral("org.example.Unknown.desktop"));
        opener.open({"a folder"}, {}, QStringLiteral("a token"));
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 2, kTimeoutMs);
        QCOMPARE(results[0].error, FileOpener::Error::ProgramMissing);
        QVERIFY2(results[1].error == FileOpener::Error::NoError, qPrintable(results[1].reason));
        QCOMPARE(results[1].startCount, 1);

        const QString output = qEnvironmentVariable(kFolder) + QLatin1String("/opened");
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(output), kTimeoutMs);
        QFile file(output);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("file://" + QFile::encodeName(m_guard.desktop()) + "/a%20folder\na token"));
    }

    /// After startedByTheBus(), which makes the bus and the app for folders.
    void showInTheFileManager()
    {
        if (m_busSocket.isEmpty()) {
            return; // onABusOfItsOwn() runs it
        }
        const QString other = m_guard.root() + QLatin1String("/other");
        QVERIFY(put(m_guard, m_guard.desktop() + QLatin1String("/a 1%.txt"), "x"));
        QVERIFY(put(m_guard, other + QLatin1String("/b.txt"), "x"));
        const auto link = [&](const QString& target, const char* name) {
            return QFile::link(target, m_guard.desktop() + u'/' + QLatin1String(name));
        };
        QVERIFY(link(other + QLatin1String("/b.txt"), "link"));
        QVERIFY(link(m_guard.desktop() + QLatin1String("/link"), "link to the link"));
        QVERIFY(link(other + QLatin1String("/gone"), "broken"));
        const QString desktopUri = QLatin1String("file://") + m_guard.desktop();
        const QString otherUri = QLatin1String("file://") + QFileInfo(other).canonicalFilePath();

        FileOpener opener;
        QList<FileOpenResult> results;
        connect(&opener, &FileOpener::finished, this, [&results](const FileOpenResult& result) {
            results.append(result);
        });
        opener.setFolder(m_guard.desktop());
        const QString output = qEnvironmentVariable(kFolder) + QLatin1String("/opened");
        QFile::remove(output);
        // The app writes its file, and then it ends. A call in this moment gets lost.
        const auto hasEnded = [] {
            return QTest::qWaitFor(
                [] {
                    const QDBusReply<bool> isThere =
                        QDBusConnection::sessionBus().interface()->isServiceRegistered(QLatin1String(kName));
                    return isThere.isValid() && !isThere.value();
                },
                kTimeoutMs);
        };
        // The app for folders starts for each fallback. It gets the folder, and not the entry.
        const auto opened = [&](const QString& uri) {
            QFile file(output);
            const bool isRight = QTest::qWaitFor(
                                     [&] {
                                         return file.exists();
                                     },
                                     kTimeoutMs)
                && file.open(QIODevice::ReadOnly) && file.readAll() == (uri + QLatin1String("\na token")).toUtf8();
            file.remove();
            return isRight && hasEnded();
        };
        const QString token = QStringLiteral("a token");

        QVERIFY(hasEnded()); // the one of the test before

        // No file manager has the interface.
        opener.showInFolder("a 1%.txt", token);
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, kTimeoutMs);
        QVERIFY2(results[0].error == FileOpener::Error::NoError, qPrintable(results[0].reason));
        QCOMPARE(results[0].operation, FileOpener::Operation::ShowInFolder);
        QCOMPARE(results[0].startCount, 1);
        QVERIFY(opened(desktopUri));

        FakeFileManager manager;
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("manager"));
        const auto leave = qScopeGuard([] {
            QDBusConnection::disconnectFromBus(QStringLiteral("manager"));
        });
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/FileManager1"), &manager,
                                   QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.FileManager1")));
        opener.showInFolder("a 1%.txt", token);
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 2, kTimeoutMs);
        QCOMPARE(results[1].error, FileOpener::Error::NoError);
        QCOMPARE(results[1].startCount, 1);
        opener.showInFolder("link", token);
        opener.showOriginal("link to the link", token);
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 4, kTimeoutMs);
        QCOMPARE(manager.calls,
                 (QList<QStringList>{{desktopUri + QLatin1String("/a%201%25.txt"), token},
                                     {desktopUri + QLatin1String("/link"), token},
                                     {otherUri + QLatin1String("/b.txt"), token}}));
        QVERIFY(!QFile::exists(output));

        // What is not there is shown nowhere.
        opener.showInFolder("gone.txt");
        opener.showOriginal("broken");
        opener.showInFolder("../other/b.txt");
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 7, kTimeoutMs);
        QCOMPARE(results[4].error, FileOpener::Error::FileMissing);
        QCOMPARE(results[4].failures.value(0).fileName, QByteArray("gone.txt"));
        QCOMPARE(results[5].error, FileOpener::Error::FileMissing);
        QCOMPARE(results[5].failures.value(0).fileName, QByteArray("broken"));
        QCOMPARE(results[6].error, FileOpener::Error::InvalidName);
        QCOMPARE(manager.calls.size(), 3);

        manager.way = FakeFileManager::Way::Refuses;
        opener.showOriginal("link", token);
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 8, kTimeoutMs);
        QCOMPARE(results[7].error, FileOpener::Error::NoError);
        QVERIFY(opened(otherUri));

        // The wait holds no other call.
        manager.way = FakeFileManager::Way::IsSilent;
        opener.setShowTimeout(std::chrono::milliseconds(2000));
        const quint64 slow = opener.showInFolder("link", token);
        const quint64 quick = opener.listApps({"a 1%.txt"});
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 10, kTimeoutMs);
        QCOMPARE(results[8].id, quick);
        QCOMPARE(results[9].id, slow);
        QCOMPARE(results[9].error, FileOpener::Error::NoError);
        QVERIFY(opened(desktopUri));
        // The late answer ends nothing a second time.
        QVERIFY(bus.send(manager.waiting.createReply()));
        QVERIFY(QDBusConnection::sessionBus().interface()->isServiceRegistered(QLatin1String(kName)).isValid());
        QTest::qWait(100);
        QCOMPARE(results.size(), 10);

        // An object that goes away waits for no file manager, and opens nothing.
        qint64 shortest = std::numeric_limits<qint64>::max();
        for (int i = 0; i < 3; ++i) {
            auto gone = std::make_unique<FileOpener>();
            gone->setFolder(m_guard.desktop());
            gone->setShowTimeout(std::chrono::minutes(1));
            const qsizetype before = manager.calls.size();
            gone->showInFolder("link");
            QTRY_COMPARE_WITH_TIMEOUT(manager.calls.size(), before + 1, kTimeoutMs);
            QElapsedTimer time;
            time.start();
            gone.reset();
            shortest = std::min(shortest, time.elapsed());
        }
        // A worker that hangs gets 500 ms each time. A busy computer can be slow once.
        QVERIFY(shortest < 400);
        QTest::qWait(300);
        QVERIFY(!QFile::exists(output));
    }
};

int main(int argc, char** argv)
{
    if (argc == 3 && std::strcmp(argv[1], "--app") == 0) {
        return runApp(argc, argv);
    }
    QByteArray socket;
    if (qEnvironmentVariableIsSet(kFolder)) {
        const QByteArray address = qgetenv("DBUS_SESSION_BUS_ADDRESS");
        const QByteArray scheme = "unix:path=";
        if (!address.startsWith(scheme)) {
            return 1;
        }
        socket = address.sliced(scheme.size()).split(',').constFirst();
    }
    const FileTestGuard guard;
    QCoreApplication application(argc, argv);
    BusAppTest test(guard, socket);
    return QTest::qExec(&test, argc, argv);
}

#include "test_busapp.moc"
