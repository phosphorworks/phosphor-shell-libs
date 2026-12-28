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
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QVariantMap>

#include <cstring>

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
