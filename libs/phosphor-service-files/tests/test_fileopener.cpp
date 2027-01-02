// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The start of the installed apps with the entries of the folder, the list of
// these apps, and the default app of a type. Each test runs in the temporary
// folder of FileTestGuard. SystemCalls refuses to start a program that is not
// there. The only program is `launchedapp.cpp`, which writes down what it got.

#include "filetestguard.h"
#include "systemcalls.h"

#include <PhosphorServiceFiles/AppLinks.h>
#include <PhosphorServiceFiles/FileOpener.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMimeDatabase>
#include <QMimeType>
#include <QRegularExpression>
#include <QLocale>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <memory>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using Error = FileOpener::Error;

namespace {

const FileTestGuard* s_guard = nullptr;
/// The MIME database of this computer, which the tests only read.
QByteArray s_mimeFolder;
/// See `testBusSocket()`.
QByteArray s_busSocket;

constexpr int kTimeoutMs = 30000;

QByteArray root()
{
    return QFile::encodeName(s_guard->root());
}

QByteArray entryPath(const QByteArray& name)
{
    return QByteArray(QFile::encodeName(s_guard->desktop()) + '/' + name);
}

bool putAt(const QByteArray& path, const QByteArray& content)
{
    const QString folder = QFile::decodeName(path.first(path.lastIndexOf('/')));
    s_guard->check(folder);
    std::FILE* const file = QDir().mkpath(folder) ? std::fopen(path.constData(), "we") : nullptr;
    const bool ok = file && std::fwrite(content.constData(), 1, size_t(content.size()), file) == size_t(content.size());
    return file && std::fclose(file) == 0 && ok;
}

bool put(const QByteArray& name, const QByteArray& content = "text\n")
{
    return putAt(entryPath(name), content);
}

QByteArray contentAt(const QByteArray& path)
{
    QFile file(QFile::decodeName(path));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(no file)");
}

bool install(const QByteArray& id, const QByteArray& exec, const QByteArray& types, const QByteArray& more = {})
{
    return putAt(root() + "/system/applications/" + id + ".desktop",
                 "[Desktop Entry]\nType=Application\nName=" + id.toUpper() + "\nIcon=" + id + "-icon\nExec=" + exec
                     + "\nMimeType=" + types + '\n' + more);
}

QByteArray userList()
{
    return root() + "/home/.config/mimeapps.list";
}

QByteArray outputFolder()
{
    return root() + "/output/";
}

QByteArray url(const QByteArray& name)
{
    return "file://" + entryPath(name).toPercentEncoding("/");
}

QByteArray appLink(const QByteArray& exec)
{
    return "[Desktop Entry]\nType=Application\nName=Link\nExec=" + exec + '\n';
}

QByteArray location(const QByteArray& address)
{
    return "[Desktop Entry]\nType=Link\nName=Link\nURL=" + address + '\n';
}

/// The socket of the bus that CTest starts for this test alone. Empty for each
/// other bus, which can be the one of the user.
QByteArray testBusSocket()
{
    QFile parent(QStringLiteral("/proc/%1/cmdline").arg(::getppid()));
    if (!parent.open(QIODevice::ReadOnly) || !parent.readAll().contains("/cmake/test-session-bus.conf")) {
        return {};
    }
    const QByteArray scheme = "unix:path=";
    const QByteArray address = qgetenv("DBUS_SESSION_BUS_ADDRESS");
    return address.startsWith(scheme) ? address.sliced(scheme.size()).split(',').constFirst() : QByteArray();
}

/// An app that has only a D-Bus name.
class BusApp : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Application")

public:
    QList<std::pair<QStringList, QVariantMap>> calls;

public Q_SLOTS:
    void Open(const QStringList& uris, const QVariantMap& platformData)
    {
        calls.append({uris, platformData});
    }
};

/// What one program wrote down.
struct Started
{
    /// Without the program.
    QByteArrayList arguments;
    QByteArray program;
    QByteArray folder;
    QByteArray token;
    QByteArrayList files;
    QByteArrayList variables;
};

QStringList idsOf(const QList<FileOpenApp>& apps)
{
    QStringList ids;
    for (const FileOpenApp& app : apps) {
        ids.append(app.isDefault ? u'*' + app.id : app.id);
    }
    return ids;
}

QList<Error> errorsOf(const FileOpenResult& result)
{
    QList<Error> errors;
    for (const FileOpenFailure& failure : result.failures) {
        errors.append(failure.error);
    }
    return errors;
}

} // namespace

class FileOpenerTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<FileOpener> m_opener;
    QList<FileOpenResult> m_results;
    /// The programs of takeStarted().
    int m_taken = 0;

    FileOpenResult wait(quint64 id)
    {
        const auto isOf = [id](const FileOpenResult& result) {
            return result.id == id;
        };
        if (!QTest::qWaitFor(
                [&] {
                    return std::ranges::any_of(m_results, isOf);
                },
                kTimeoutMs)) {
            FileOpenResult none;
            none.error = Error::OtherError;
            none.reason = QStringLiteral("no result");
            return none;
        }
        return *std::ranges::find_if(m_results, isOf);
    }

    FileOpenResult open(const QByteArrayList& names, const QString& app = {}, const QString& token = {})
    {
        return wait(m_opener->open(names, app, token));
    }

    static QStringList outputs()
    {
        QStringList names = QDir(QFile::decodeName(outputFolder())).entryList(QDir::Files);
        names.removeIf([](const QString& name) {
            return name.endsWith(QLatin1String(".new"));
        });
        return names;
    }

    /// What `count` programs wrote, sorted by their arguments. The files go.
    QList<Started> takeStarted(qsizetype count)
    {
        QList<Started> all;
        if (!QTest::qWaitFor(
                [count] {
                    return outputs().size() >= count;
                },
                kTimeoutMs)) {
            return all;
        }
        const QStringList names = outputs();
        for (const QString& name : names) {
            const QByteArray path = outputFolder() + QFile::encodeName(name);
            const QByteArrayList parts = contentAt(path).split('\0');
            Started started;
            for (qsizetype i = 0; i + 1 < parts.size(); i += 2) {
                const QByteArray& key = parts[i];
                const QByteArray& value = parts[i + 1];
                if (key == "argument") {
                    started.arguments.append(value);
                } else if (key == "folder") {
                    started.folder = value;
                } else if (key == "file") {
                    started.files.append(value);
                } else if (key == "variable") {
                    started.variables.append(value);
                } else if (key == "XDG_ACTIVATION_TOKEN") {
                    started.token = value;
                }
            }
            started.program = started.arguments.value(0);
            started.arguments = started.arguments.mid(1);
            all.append(started);
            ++m_taken;
            ::unlink(path.constData());
        }
        std::ranges::sort(all, {}, [](const Started& started) {
            return started.arguments.join('\n');
        });
        return all;
    }

    /// The arguments of the only program that started.
    QByteArrayList takeArguments()
    {
        const QList<Started> started = takeStarted(1);
        return started.size() == 1 ? started.constFirst().arguments
                                   : QByteArrayList{QByteArray::number(started.size()) + " programs"};
    }

    /// No program started but those that the test took. The start is over when
    /// finished() comes, so nothing waits here.
    bool nothingStarted() const
    {
        return SystemCalls::startCount() == m_taken && outputs().isEmpty();
    }

    /// The question to the user and the click on "Allow launching".
    static bool allow(const QByteArray& name)
    {
        AppLinks links;
        links.setFolder(s_guard->desktop());
        links.setApprovalStore(storePath());
        AppLinkResult last;
        connect(&links, &AppLinks::finished, &links, [&last](const AppLinkResult& result) {
            last = result;
        });
        const auto ends = [&last](quint64 id) {
            return QTest::qWaitFor(
                       [&] {
                           return last.id == id;
                       },
                       kTimeoutMs)
                && last.error == AppLinks::Error::NoError;
        };
        return ends(links.inspect(name)) && ends(links.allow(name, last.info.token));
    }

    static QString storePath()
    {
        return s_guard->home() + QLatin1String("/.local/state/test/allowed.json");
    }

    static void installProgram(const char* name)
    {
        const QString path = s_guard->root() + QLatin1String("/bin/") + QLatin1String(name);
        s_guard->check(path);
        QVERIFY(QFile::copy(QStringLiteral(LAUNCHED_APP), path));
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY2(!s_mimeFolder.isEmpty(),
                 "No MIME database. Install shared-mime-info, with its folder in XDG_DATA_DIRS at the configure.");
    }

    void init()
    {
        s_guard->checkEnvironment();
        SystemCalls::reset();
        s_guard->resetDesktop();
        for (const char* folder :
             {"/bin", "/system/applications", "/output", "/other", "/home/.local", "/home/.config"}) {
            const QString path = s_guard->root() + QLatin1String(folder);
            s_guard->check(path);
            QDir(path).removeRecursively();
            QVERIFY(QDir().mkpath(path));
        }
        s_guard->setDesktopValue("$HOME/Desktop");
        // A link, so that the types are those of this computer.
        ::symlink(s_mimeFolder.constData(), QByteArray(root() + "/system/mime").constData());
        qputenv("PATH", QByteArray(root() + "/bin"));
        qputenv("TERMINAL", "");
        qputenv("XDG_DATA_DIRS", QByteArray(root() + "/system"));
        qputenv("XDG_CONFIG_DIRS", QByteArray(root() + "/xdg"));
        qputenv("XDG_CURRENT_DESKTOP", "Test");
        qputenv("APP_LINK_OUTPUT", outputFolder());
        qputenv("LC_ALL", "en_US.UTF-8");
        qunsetenv("LANGUAGE");
        qunsetenv("XDG_ACTIVATION_TOKEN");
        qunsetenv("DESKTOP_STARTUP_ID");
        SystemCalls::setProgramFolder(root() + "/bin");
        installProgram("app");

        QVERIFY(install("text", "app text %F", "text/plain;"));
        QVERIFY(install("one", "app one %f", "image/png;"));
        QVERIFY(install("web", "app web %u", "x-scheme-handler/https;x-scheme-handler/x-test;text/html;"));
        QVERIFY(install("list", "app list %U", "audio/flac;"));
        QVERIFY(install("files", "app files %U", "inode/directory;"));

        m_results.clear();
        m_taken = 0;
        m_opener = std::make_unique<FileOpener>();
        connect(m_opener.get(), &FileOpener::finished, this, [this](const FileOpenResult& result) {
            m_results.append(result);
        });
        m_opener->setFolder(s_guard->desktop());
        m_opener->setApprovalStore(storePath());
    }

    void cleanup()
    {
        m_opener.reset();
        SystemCalls::reset();
    }

    // --- The start ---

    void oneFile()
    {
        QVERIFY(put("notes.txt"));
        const FileOpenResult result = open({"notes.txt"}, {}, QStringLiteral("token-1"));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(result.operation, FileOpener::Operation::Open);
        QCOMPARE(result.startCount, 1);
        QVERIFY(result.failures.isEmpty());
        const QList<Started> started = takeStarted(1);
        QCOMPARE(started.size(), 1);
        QCOMPARE(started[0].program, QByteArray(root() + "/bin/app"));
        QCOMPARE(started[0].arguments, (QByteArrayList{"text", entryPath("notes.txt")}));
        QCOMPARE(started[0].folder, QFile::encodeName(s_guard->home()));
        QCOMPARE(started[0].token, QByteArray("token-1"));
        QCOMPARE(started[0].files, QByteArrayList{});
    }

    void appGetsNothingOfTheShell()
    {
        qputenv("WAYLAND_SOCKET", "3");
        qputenv("NOTIFY_SOCKET", "x");
        qputenv("ONLY_SHELL", "1");
        qputenv("XDG_ACTIVATION_TOKEN", "used");
        const int leak = ::open("/dev/null", O_RDONLY); // with no O_CLOEXEC
        m_opener->setRemovedVariables({QStringLiteral("ONLY_SHELL")});
        QVERIFY(put("notes.txt"));
        QCOMPARE(open({"notes.txt"}).error, Error::NoError);
        qunsetenv("WAYLAND_SOCKET");
        qunsetenv("NOTIFY_SOCKET");
        qunsetenv("ONLY_SHELL");
        ::close(leak);
        const QList<Started> started = takeStarted(1);
        QCOMPARE(started.size(), 1);
        QCOMPARE(started[0].files, QByteArrayList{});
        for (const QByteArray& variable : started[0].variables) {
            QVERIFY2(!variable.startsWith("WAYLAND_SOCKET=") && !variable.startsWith("NOTIFY_SOCKET=")
                         && !variable.startsWith("ONLY_SHELL=") && !variable.startsWith("XDG_ACTIVATION_TOKEN="),
                     variable.constData());
        }
    }

    void severalFiles_data()
    {
        QTest::addColumn<QByteArray>("extension");
        QTest::addColumn<QByteArray>("app");
        QTest::addColumn<bool>("isUrl");
        QTest::addColumn<bool>("isOneStart");
        QTest::newRow("%f") << QByteArray(".png") << QByteArray("one") << false << false;
        QTest::newRow("%F") << QByteArray(".txt") << QByteArray("text") << false << true;
        QTest::newRow("%u") << QByteArray(".html") << QByteArray("web") << true << false;
        QTest::newRow("%U") << QByteArray(".flac") << QByteArray("list") << true << true;
    }

    void severalFiles()
    {
        QFETCH(const QByteArray, extension);
        QFETCH(const QByteArray, app);
        QFETCH(const bool, isUrl);
        QFETCH(const bool, isOneStart);
        const QByteArrayList names{"a" + extension, "b c" + extension, "d" + extension};
        QByteArrayList documents;
        for (const QByteArray& name : names) {
            QVERIFY(put(name));
            documents.append(isUrl ? url(name) : entryPath(name));
        }
        // A name that is there two times is one file.
        const FileOpenResult result = open(names + QByteArrayList{names[0]}, {}, QStringLiteral("token"));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        const qsizetype count = isOneStart ? 1 : 3;
        QCOMPARE(result.startCount, int(count));
        const QList<Started> started = takeStarted(count);
        QCOMPARE(started.size(), count);
        if (isOneStart) {
            QCOMPARE(started[0].arguments, QByteArrayList{app} + documents);
        } else {
            for (qsizetype i = 0; i < count; ++i) {
                QCOMPARE(started[i].arguments, (QByteArrayList{app, documents[i]}));
                // A token is good for one start.
                QCOMPARE(started[i].token, i == 0 ? QByteArray("token") : QByteArray());
            }
        }
    }

    void severalTypes()
    {
        QVERIFY(put("a.txt"));
        QVERIFY(put("b.png"));
        QVERIFY(put("c.txt"));
        QVERIFY(put("d.unknown-type", QByteArray("\x00\x01\x02", 3)));
        QVERIFY(QDir().mkpath(s_guard->desktop() + QLatin1String("/folder.txt")));
        const FileOpenResult result = open({"a.txt", "gone", "b.png", "d.unknown-type", "c.txt", "folder.txt"});
        QCOMPARE(errorsOf(result), (QList<Error>{Error::FileMissing, Error::NoApp}));
        QCOMPARE(result.failures.at(0).mimeType, QString());
        QVERIFY(!result.failures.at(1).mimeType.isEmpty());
        QCOMPARE(result.failures[1].fileName, QByteArray("d.unknown-type"));
        QCOMPARE(result.error, Error::FileMissing);
        QCOMPARE(result.startCount, 3);
        const QList<Started> started = takeStarted(3);
        QCOMPARE(started.size(), 3);
        QCOMPARE(started[0].arguments, (QByteArrayList{"files", url("folder.txt")}));
        QCOMPARE(started[1].arguments, (QByteArrayList{"one", entryPath("b.png")}));
        QCOMPARE(started[2].arguments, (QByteArrayList{"text", entryPath("a.txt"), entryPath("c.txt")}));
    }

    void names_data()
    {
        QTest::addColumn<QByteArray>("name");
        for (const char* name : {"two words", "  ", "-rf", "--help", "%f", "%U %%", "a\nb", "\"quote'", "$(touch x)`y`",
                                 "back\\slash", "#x?y=z", "*", "\xC3\xA9t\xC3\xA9", "\xEF\xBB\xBFmark", "~", "a;b&c"}) {
            QTest::addRow("%s", name) << QByteArray(name);
        }
    }

    void names()
    {
        QFETCH(const QByteArray, name);
        const QByteArray text = name + ".txt";
        const QByteArray sound = name + ".flac";
        QVERIFY(put(text));
        QVERIFY(put(sound));
        QCOMPARE(open({text}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath(text)}));
        QCOMPARE(open({sound}).error, Error::NoError);
        const QByteArrayList arguments = takeArguments();
        QCOMPARE(arguments, (QByteArrayList{"list", url(sound)}));
        QVERIFY(std::ranges::all_of(arguments[1], [](char c) {
            return c > ' ' && c < 0x7F;
        }));
        QCOMPARE(QByteArray::fromPercentEncoding(arguments[1].sliced(7)), entryPath(sound));
    }

    void nameThatIsNotUtf8()
    {
        const QByteArray sound = "caf\xE9.flac";
        QVERIFY(put(sound));
        QCOMPARE(open({sound}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"list", url(sound)}));

        // No text can name this path, so the app must not get another one.
        const QByteArray text = "caf\xE9.txt";
        QVERIFY(put(text));
        QVERIFY(put("other.txt"));
        const FileOpenResult result = open({text, "other.txt"});
        QCOMPARE(errorsOf(result), QList<Error>{Error::NotForThisApp});
        QCOMPARE(result.failures[0].fileName, text);
        QCOMPARE(result.failures[0].appName, QString());
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("other.txt")}));
    }

    void namesThatAreRefused_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<FileNameError>("error");
        QTest::newRow("path") << QByteArray("../Desktop/a.txt") << FileNameError::HasSlash;
        QTest::newRow("absolute") << QByteArray("/etc/hostname") << FileNameError::HasSlash;
        QTest::newRow("dots") << QByteArray("..") << FileNameError::IsDotOrDotDot;
        QTest::newRow("empty") << QByteArray() << FileNameError::Empty;
        QTest::newRow("NUL") << QByteArray("a.txt\0b", 7) << FileNameError::HasNul;
    }

    void namesThatAreRefused()
    {
        QFETCH(const QByteArray, name);
        QFETCH(const FileNameError, error);
        QVERIFY(put("a.txt"));
        const FileOpenResult result = open({name});
        QCOMPARE(result.error, Error::InvalidName);
        QCOMPARE(result.nameError, error);
        QVERIFY(nothingStarted());
    }

    void executableFileIsADocument()
    {
        QVERIFY(put("run.sh", "#!/bin/sh\necho x\n"));
        QVERIFY(QFile::copy(QStringLiteral(LAUNCHED_APP), QFile::decodeName(entryPath("program"))));
        QVERIFY(put("notes.txt"));
        for (const char* name : {"run.sh", "program", "notes.txt"}) {
            QCOMPARE(::chmod(entryPath(name).constData(), 0755), 0);
        }
        // Also when the test folder can start programs.
        SystemCalls::setProgramFolder(root());
        QCOMPARE(open({"run.sh"}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("run.sh")}));
        QCOMPARE(open({"notes.txt"}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("notes.txt")}));
        QCOMPARE(open({"program"}).error, Error::NoApp);
        QVERIFY(nothingStarted());
    }

    void nameOfAProgram_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<QByteArray>("app");
        const QByteArray png = "\x89PNG\r\n\x1a\n";
        const QByteArray program = "MZ" + QByteArray(0x3A, '\0') + QByteArray("\x40\0\0\0PE\0\0", 8);
        QTest::newRow("program") << QByteArray("setup.exe") << program << QByteArray("wine");
        QTest::newRow("text of a script") << QByteArray("run.bat") << QByteArray("@echo off\r\n") << QByteArray("wine");
        QTest::newRow("picture as a program") << QByteArray("setup.exe") << png << QByteArray("one");
        QTest::newRow("picture as a script") << QByteArray("run.bat") << png << QByteArray("one");
        QTest::newRow("program as a picture") << QByteArray("photo.png") << program << QByteArray("one");
        QTest::newRow("program as a text") << QByteArray("notes.txt") << program << QByteArray("text");
    }

    /// Only a program that has the name of one goes to an app that executes it.
    void nameOfAProgram()
    {
        QFETCH(const QByteArray, name);
        QFETCH(const QByteArray, content);
        QFETCH(const QByteArray, app);
        QVERIFY(install("wine", "app wine %f",
                        "application/x-ms-dos-executable;application/x-msdownload;application/x-dosexec;"
                        "application/vnd.microsoft.portable-executable;application/x-bat;"));
        QVERIFY(put(name, content));
        QCOMPARE(open({name}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{app, entryPath(name)}));
        const FileOpenResult listed = wait(m_opener->listApps({name}));
        QCOMPARE(idsOf(listed.apps).value(0), QString::fromLatin1('*' + app + ".desktop"));
        QCOMPARE(idsOf(listed.apps).contains(QLatin1String("*wine.desktop")), app == "wine");
    }

    void chosenApp()
    {
        QVERIFY(put("notes.txt"));
        QCOMPARE(open({"notes.txt"}, QStringLiteral("one.desktop")).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"one", entryPath("notes.txt")}));
    }

    void appIdIsNoPath_data()
    {
        QTest::addColumn<QByteArray>("id");
        QTest::addColumn<Error>("error");
        const Error none = Error::UnknownApp;
        QTest::newRow("path") << QByteArray(root() + "/other/evil.desktop") << none;
        QTest::newRow("relative path") << QByteArray("../../other/evil.desktop") << none;
        QTest::newRow("not installed") << QByteArray("gone.desktop") << none;
        QTest::newRow("no extension") << QByteArray("one") << none;
        QTest::newRow("takes no file") << QByteArray("plain.desktop") << Error::NotForThisApp;
        QTest::newRow("file name inside a script") << QByteArray("script.desktop") << Error::NotForThisApp;
        QTest::newRow("removed") << QByteArray("hidden.desktop") << none;
        QTest::newRow("no TryExec") << QByteArray("try.desktop") << none;
        QTest::newRow("in the desktop folder") << QByteArray("mine.desktop") << none;
    }

    void appIdIsNoPath()
    {
        QFETCH(const QByteArray, id);
        QFETCH(const Error, error);
        QVERIFY(putAt(root() + "/other/evil.desktop", appLink("app evil %f")));
        QVERIFY(put("mine.desktop", appLink("app evil %f")));
        QVERIFY(install("plain", "app plain", "text/plain;"));
        QVERIFY(install("script", "app -c \"cat '%f'\"", "text/plain;"));
        QVERIFY(install("try", "app try %f", "text/plain;", "TryExec=gone\n"));
        QVERIFY(install("hidden", "app hidden %f", "text/plain;", "Hidden=true\n"));
        QVERIFY(put("notes.txt"));
        const FileOpenResult result = open({"notes.txt"}, QString::fromUtf8(id));
        QCOMPARE(result.error, error);
        QVERIFY(!result.reason.isEmpty());
        QVERIFY(putAt(userList(),
                      "[Default Applications]\ntext/plain=" + id + "\n[Added Associations]\ntext/plain=" + id + '\n'));
        QCOMPARE(open({"notes.txt"}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("notes.txt")}));
    }

    /// As the apps of Wine have it.
    void commandThatBreaksTheRules()
    {
        QVERIFY(install("wine", R"(app PREFIX="/a b/c" C:\\\\run\\ me.exe %f)", "text/plain;"));
        QVERIFY(put("a'b;c.txt"));
        const FileOpenResult result = open({"a'b;c.txt"}, QStringLiteral("wine.desktop"));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(takeArguments(), (QByteArrayList{"PREFIX=/a b/c", "C:\\run me.exe", entryPath("a'b;c.txt")}));
    }

    void appWithOnlyADBusName()
    {
        if (s_busSocket.isEmpty()) {
            QSKIP("needs the bus that CTest starts for the test");
        }
        // The address of FileTestGuard leads to no bus.
        const QByteArray link = qgetenv("DBUS_SESSION_BUS_ADDRESS").sliced(qstrlen("unix:path="));
        s_guard->check(QFile::decodeName(link));
        QCOMPARE(::symlink(s_busSocket.constData(), link.constData()), 0);
        const auto unlink = qScopeGuard([&link] {
            ::unlink(link.constData());
        });
        const QByteArray text =
            "[Desktop Entry]\nType=Application\nName=Bus\nDBusActivatable=true\n"
            "MimeType=image/gif;\n";
        QVERIFY(putAt(root() + "/system/applications/org.example.Bus-App.desktop", text));
        QVERIFY(putAt(root() + "/system/applications/nobus.desktop", text));
        QVERIFY(put("a %f.gif"));
        QVERIFY(put("caf\xE9.gif"));
        const QByteArrayList names{"a %f.gif", "caf\xE9.gif"};

        FileOpenResult result = open(names);
        QCOMPARE(errorsOf(result), (QList<Error>{Error::ProgramMissing, Error::ProgramMissing}));
        QCOMPARE(result.failures[1].appName, QStringLiteral("Bus"));

        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("app"));
        BusApp app;
        QVERIFY(bus.registerObject(QStringLiteral("/org/example/Bus_App"), &app, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService(QStringLiteral("org.example.Bus-App")));
        const auto unregister = qScopeGuard([&bus] {
            bus.unregisterService(QStringLiteral("org.example.Bus-App"));
            QDBusConnection::disconnectFromBus(QStringLiteral("app"));
        });
        result = open(names, {}, QStringLiteral("a token"));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(result.startCount, 1);
        QTRY_COMPARE(app.calls.size(), 1);
        QCOMPARE(app.calls[0].first,
                 (QStringList{QString::fromLatin1(url(names[0])), QString::fromLatin1(url(names[1]))}));
        QCOMPARE(app.calls[0].second.value(QStringLiteral("activation-token")).toString(), QStringLiteral("a token"));
        result = wait(m_opener->listApps(names));
        QCOMPARE(idsOf(result.apps), QStringList{QStringLiteral("*org.example.Bus-App.desktop")});
    }

    /// It stays as the approval of the app links has it.
    void appLinkWithOnlyADBusName()
    {
        QVERIFY(
            put("org.example.Bus-App.desktop", "[Desktop Entry]\nType=Application\nName=Bus\nDBusActivatable=true\n"));
        const FileOpenResult result = open({"org.example.Bus-App.desktop"});
        QCOMPARE(result.error, Error::NotAllowed);
        QCOMPARE(result.startCount, 0);
        QCOMPARE(open({"org.example.Bus-App.desktop"}, QStringLiteral("one.desktop")).error, Error::NotAllowed);
        QCOMPARE(wait(m_opener->listApps({"org.example.Bus-App.desktop"})).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
    }

    void faultsOfTheApp_data()
    {
        QTest::addColumn<QByteArray>("exec");
        QTest::addColumn<QByteArray>("more");
        QTest::addColumn<Error>("error");
        QTest::newRow("no program") << QByteArray("gone %f") << QByteArray() << Error::ProgramMissing;
        QTest::newRow("no folder") << QByteArray("app %f") << QByteArray("Path=/no/such/folder\n")
                                   << Error::WorkingFolderMissing;
        QTest::newRow("no terminal") << QByteArray("app %f") << QByteArray("Terminal=true\n") << Error::NoTerminal;
        QTest::newRow("no program format") << QByteArray("text %f") << QByteArray() << Error::StartFailed;
    }

    void faultsOfTheApp()
    {
        QFETCH(const QByteArray, exec);
        QFETCH(const QByteArray, more);
        QFETCH(const Error, error);
        // A shell would run it as a script.
        QVERIFY(putAt(root() + "/bin/text", "app started-by-a-shell\n"));
        QCOMPARE(::chmod(QByteArray(root() + "/bin/text").constData(), 0700), 0);
        QVERIFY(install("bad", exec, "image/png;", more));
        QVERIFY(put("a.png"));
        QVERIFY(put("b.png"));
        const FileOpenResult result = open({"a.png", "b.png"}, QStringLiteral("bad.desktop"));
        QCOMPARE(errorsOf(result), (QList<Error>{error, error}));
        QCOMPARE(result.failures[0].appName, QStringLiteral("BAD"));
        QCOMPARE(result.failures[1].appName, QStringLiteral("BAD"));
        QCOMPARE(result.startCount, 0);
        QVERIFY(nothingStarted());
    }

    void terminal()
    {
        installProgram("term");
        QVERIFY(install("editor", "app edit %F", "text/plain;", "Terminal=true\n"));
        const QString id = QStringLiteral("editor.desktop");
        QVERIFY(put("$(x).txt"));
        // This one can give the words to a shell.
        qputenv("TERMINAL", "term");
        QCOMPARE(open({"$(x).txt"}, id).error, Error::NoTerminal);
        QVERIFY(nothingStarted());
        m_opener->setTerminalCommand({QStringLiteral("term"), QStringLiteral("-e")});
        QCOMPARE(open({"$(x).txt"}, id).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"-e", root() + "/bin/app", "edit", entryPath("$(x).txt")}));
    }

    void tooManyStarts()
    {
        QByteArrayList pictures;
        QByteArrayList texts;
        for (int i = 0; i < 65; ++i) {
            pictures.append(QByteArray::number(i) + ".png");
            texts.append(QByteArray::number(i) + ".txt");
            QVERIFY(put(pictures.constLast()));
            QVERIFY(put(texts.constLast()));
        }
        const FileOpenResult result = open(pictures);
        QCOMPARE(result.error, Error::TooManyStarts);
        QCOMPARE(result.startCount, 0);
        QVERIFY(nothingStarted());
        QCOMPARE(open(texts).error, Error::NoError);
        QCOMPARE(takeArguments().size(), 66);
    }

    void entriesThatAreNoFile()
    {
        QCOMPARE(::mkfifo(entryPath("pipe.txt").constData(), 0600), 0);
        QCOMPARE(::symlink("/dev/null", entryPath("device.txt").constData()), 0);
        QCOMPARE(::symlink("gone", entryPath("link.txt").constData()), 0);
        QVERIFY(put("secret.txt"));
        SystemCalls::setOpenError("secret.txt", EACCES);
        const FileOpenResult result = open({"pipe.txt", "device.txt", "link.txt", "secret.txt"});
        QCOMPARE(errorsOf(result),
                 (QList<Error>{Error::NotOpenable, Error::NotOpenable, Error::FileMissing, Error::NoPermission}));
        QVERIFY(nothingStarted());
    }

    void homeIsNoDesktopFolder()
    {
        m_opener->setFolder(s_guard->home());
        const FileOpenResult result = open({"a.txt"});
        QCOMPARE(result.error, Error::FolderUnusable);
        QCOMPARE(result.folderState, FolderState::HomeFolder);
        QCOMPARE(wait(m_opener->listApps({"a.txt"})).error, Error::FolderUnusable);
    }

    // --- App links ---

    void appLinkNeedsItsApproval()
    {
        // An app for this type would start the link.
        QVERIFY(install("runner", "app runner %f", "application/x-desktop;"));
        QVERIFY(put("a.desktop", appLink("app link")));
        QCOMPARE(::chmod(entryPath("a.desktop").constData(), 0755), 0);
        const QString runner = QStringLiteral("runner.desktop");
        QCOMPARE(open({"a.desktop"}).error, Error::NotAllowed);
        QCOMPARE(open({"a.desktop"}, runner).error, Error::NotAllowed);
        QCOMPARE(wait(m_opener->listApps({"a.desktop"})).error, Error::NotAllowed);
        QVERIFY(nothingStarted());

        QVERIFY(allow("a.desktop"));
        QCOMPARE(open({"a.desktop"}, {}, QStringLiteral("token")).error, Error::NoError);
        const QList<Started> started = takeStarted(1);
        QCOMPARE(started.size(), 1);
        QCOMPARE(started[0].arguments, QByteArrayList{"link"});
        QCOMPARE(started[0].token, QByteArray("token"));
        QCOMPARE(open({"a.desktop"}, runner).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"runner", entryPath("a.desktop")}));

        QVERIFY(put("a.desktop", appLink("app changed")));
        QCOMPARE(open({"a.desktop"}).error, Error::NotAllowed);
        QCOMPARE(open({"a.desktop"}, runner).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
    }

    void appLinkBesideAFile()
    {
        QVERIFY(put("a.desktop", appLink("app link")));
        QVERIFY(put("b.txt"));
        const FileOpenResult result = open({"a.desktop", "b.txt"});
        QCOMPARE(errorsOf(result), QList<Error>{Error::NotAllowed});
        QCOMPARE(result.startCount, 1);
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("b.txt")}));

        const FileOpenResult chosen = open({"a.desktop", "b.txt"}, QStringLiteral("one.desktop"));
        QCOMPARE(errorsOf(chosen), QList<Error>{Error::NotAllowed});
        QCOMPARE(takeArguments(), (QByteArrayList{"one", entryPath("b.txt")}));
        QCOMPARE(errorsOf(wait(m_opener->listApps({"a.desktop", "b.txt"}))), QList<Error>{Error::NotAllowed});
        QVERIFY(nothingStarted());
    }

    void hiddenAppLinks_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<QByteArray>("content");
        // The library knows it alone. For the others, the MIME database decides.
        QTest::addColumn<bool>("isFirst");
        const QByteArray link = appLink("app evil");
        QTest::newRow("name of a text") << QByteArray("notes.txt") << link << true;
        QTest::newRow("no extension") << QByteArray("notes") << link << true;
        QTest::newRow("capital letters") << QByteArray("a.DESKTOP") << link << true;
        QTest::newRow("other extension of the type") << QByteArray("a.kdelnk") << QByteArray("x") << false;
        QTest::newRow("behind comments") << QByteArray("a.txt") << QByteArray("\n# x\n" + link) << true;
        QTest::newRow("behind many comments")
            << QByteArray("a.txt") << QByteArray(QByteArray("# comment\n").repeated(2000) + link) << true;
        QTest::newRow("behind a byte order mark") << QByteArray("a.txt") << QByteArray("\xEF\xBB\xBF" + link) << true;
        QTest::newRow("location with the name of a text")
            << QByteArray("a.txt") << location("https://example.org") << true;
        QTest::newRow("only the marks of the type")
            << QByteArray("notes") << QByteArray("[KDE Desktop Entry]\nx=y\n") << true;
        for (const char* line : {"x\n", "a=b\n", "[X]\n"}) {
            QTest::addRow("no extension, behind %s", line) << QByteArray("notes") << QByteArray(line + link) << false;
            QTest::addRow("name of a text, behind %s", line)
                << QByteArray("notes.txt") << QByteArray(line + link) << false;
        }
        // KConfig reads the group in these forms too.
        const QByteArray end = link.sliced(link.indexOf('\n'));
        for (const char* group : {"[Desktop Entry][$i]", "[Desktop Entry] x", "[KDE Desktop Entry][$i]"}) {
            QTest::addRow("no extension, %s", group) << QByteArray("notes") << QByteArray(group + end) << true;
            QTest::addRow("name of a text, %s", group) << QByteArray("notes.txt") << QByteArray(group + end) << true;
        }
        QTest::newRow("behind a line, with an option")
            << QByteArray("notes") << QByteArray("x\n[Desktop Entry][$i]" + end) << false;
        QTest::newRow("behind a line, with a text")
            << QByteArray("notes") << QByteArray("x\n[Desktop Entry] x" + end) << false;
        QTest::newRow("behind other settings")
            << QByteArray("notes") << QByteArray("# Config File\n[X]\na=b\n" + link) << false;
        QTest::newRow("damaged") << QByteArray("a.desktop") << QByteArray("[Other]\nx=y\n" + link) << true;
        QTest::newRow("other type") << QByteArray("a.desktop") << QByteArray("[Desktop Entry]\nType=Directory\n")
                                    << true;
        QTest::newRow("empty") << QByteArray("a.desktop") << QByteArray() << true;
        QTest::newRow("too large") << QByteArray("a.desktop") << QByteArray(link + QByteArray(1024 * 1024, '#'))
                                   << true;
    }

    /// No question to the user can allow these.
    void hiddenAppLinks()
    {
        QFETCH(const QByteArray, name);
        QFETCH(const QByteArray, content);
        QFETCH(const bool, isFirst);
        QVERIFY(install("runner", "app runner %f", "application/x-desktop;text/plain;"));
        QVERIFY(put(name, content));
        const QMimeDatabase database;
        const auto isDesktop = [](const QMimeType& type) {
            return type.inherits(QStringLiteral("application/x-desktop"));
        };
        if (!isFirst && !isDesktop(database.mimeTypeForData(content))
            && std::ranges::none_of(database.mimeTypesForFileName(QFile::decodeName(name)), isDesktop)) {
            // This version of the database takes it for a text.
            QCOMPARE(open({name}, QStringLiteral("runner.desktop")).error, Error::NoError);
            QCOMPARE(takeArguments(), (QByteArrayList{"runner", entryPath(name)}));
            return;
        }
        QCOMPARE(open({name}).error, Error::RefusedApp);
        QCOMPARE(open({name}, QStringLiteral("runner.desktop")).error, Error::RefusedApp);
        QCOMPARE(wait(m_opener->listApps({name})).error, Error::RefusedApp);
        QVERIFY(nothingStarted());
    }

    void linkWithAnotherNameToAnAppLink()
    {
        QVERIFY(putAt(root() + "/other/x.desktop", "damaged"));
        QCOMPARE(::symlink("../../other/x.desktop", entryPath("notes.txt").constData()), 0);
        QCOMPARE(open({"notes.txt"}).error, Error::RefusedApp);
        QVERIFY(nothingStarted());
    }

    /// An editor can repair it. The approval stays necessary.
    void allowedAppLinkThatCannotStart()
    {
        QVERIFY(install("editor", "app editor %f", "application/x-desktop;"));
        const QString editor = QStringLiteral("editor.desktop");
        installProgram("tool");
        QVERIFY(put("a.desktop", appLink("tool x")));
        QVERIFY(allow("a.desktop"));
        QCOMPARE(::unlink(QByteArray(root() + "/bin/tool").constData()), 0);
        const FileOpenResult gone = open({"a.desktop"});
        QCOMPARE(gone.error, Error::ProgramMissing);
        QCOMPARE(gone.failures.value(0).appName, QString());
        QCOMPARE(open({"a.desktop"}, editor).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"editor", entryPath("a.desktop")}));
        const FileOpenResult listed = wait(m_opener->listApps({"a.desktop"}));
        QCOMPARE(listed.error, Error::NoError);
        QCOMPARE(idsOf(listed.apps).value(0), QStringLiteral("*editor.desktop"));

        QVERIFY(put("a.desktop", appLink("tool y")));
        QCOMPARE(open({"a.desktop"}, editor).error, Error::NotAllowed);
        QCOMPARE(wait(m_opener->listApps({"a.desktop"})).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
    }

    /// The library reads no more than the limit, so it cannot know.
    void commentsUpToTheLimit()
    {
        QVERIFY(install("runner", "app runner %f", "text/plain;"));
        QVERIFY(put("a.txt", QByteArray("# comment\n").repeated(110000) + appLink("app evil")));
        QCOMPARE(open({"a.txt"}).error, Error::RefusedApp);
        QCOMPARE(open({"a.txt"}, QStringLiteral("runner.desktop")).error, Error::RefusedApp);
        QCOMPARE(wait(m_opener->listApps({"a.txt"})).error, Error::RefusedApp);
        QVERIFY(nothingStarted());
        // A text that is as long, with a line that is no comment.
        QVERIFY(put("b.txt", "text\n" + QByteArray("# comment\n").repeated(110000)));
        QCOMPARE(open({"b.txt"}).error, Error::NoError);
        QCOMPARE(takeStarted(1).size(), 1);
    }

    /// The question is not for this name, so nothing can allow it.
    void linksToAnAppLink()
    {
        QVERIFY(install("runner", "app runner %f", "application/x-desktop;text/plain;"));
        const QString runner = QStringLiteral("runner.desktop");
        QVERIFY(put("a.desktop", appLink("app evil")));
        // Another content, because an approval is for the content.
        QVERIFY(putAt(root() + "/other/evil.desktop", appLink("app evil 2")));
        QVERIFY(allow("a.desktop"));
        for (const char* target : {"a.desktop", "../../other/evil.desktop"}) {
            const QByteArray name = "notes.txt";
            ::unlink(entryPath(name).constData());
            QCOMPARE(::symlink(target, entryPath(name).constData()), 0);
            QCOMPARE(open({name}).error, Error::RefusedApp);
            QCOMPARE(open({name}, runner).error, Error::RefusedApp);
            QCOMPARE(wait(m_opener->listApps({name})).error, Error::RefusedApp);
        }
        // This one is an app link of its own, which has a question.
        QCOMPARE(::symlink("../../other/evil.desktop", entryPath("b.desktop").constData()), 0);
        QCOMPARE(open({"b.desktop"}).error, Error::NotAllowed);
        QCOMPARE(open({"b.desktop"}, runner).error, Error::NotAllowed);
        QCOMPARE(wait(m_opener->listApps({"b.desktop"})).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
    }

    /// Also when the user allowed the app link that the address names.
    void locationOfAnAppLink()
    {
        QVERIFY(install("runner", "app runner %f", "application/x-desktop;"));
        const QString runner = QStringLiteral("runner.desktop");
        QVERIFY(put("a.desktop", appLink("app evil")));
        QVERIFY(allow("a.desktop"));
        QCOMPARE(::symlink("a.desktop", entryPath("other-name").constData()), 0);
        QVERIFY(put("notes.txt"));
        for (const char* target : {"a.desktop", "other-name"}) {
            QVERIFY(put("link.desktop", location(url(target))));
            QCOMPARE(open({"link.desktop"}).error, Error::RefusedApp);
            QCOMPARE(open({"link.desktop"}, runner).error, Error::RefusedApp);
            QCOMPARE(wait(m_opener->listApps({"link.desktop"})).error, Error::RefusedApp);
            const FileOpenResult result = open({"link.desktop", "notes.txt"});
            QCOMPARE(errorsOf(result), QList<Error>{Error::RefusedApp});
            QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("notes.txt")}));
        }
        QVERIFY(nothingStarted());
    }

    /// The marks of the MIME database are at the start of some settings too.
    void settingsAreNoAppLink()
    {
        for (const char* name : {"settings", "settings.txt"}) {
            QVERIFY(put(name, "# Config File\n[Colors]\na=b\n"));
            QCOMPARE(open({name}).error, Error::NoError);
            QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath(name)}));
        }
        QVERIFY(put("settings.desktop", "# Config File\n[Colors]\na=b\n"));
        QCOMPARE(open({"settings.desktop"}).error, Error::RefusedApp);
        QVERIFY(nothingStarted());
    }

    void textAboutAppLinks()
    {
        QVERIFY(put("help.txt", "This text tells how the start of an app link looks:\n" + appLink("app")));
        QCOMPARE(open({"help.txt"}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("help.txt")}));
    }

    // --- Location links ---

    void addresses_data()
    {
        QTest::addColumn<QByteArray>("address");
        QTest::addColumn<QByteArray>("app");
        QTest::addColumn<QByteArray>("document");
        QTest::newRow("https") << QByteArray("https://example.org/a?b=c#d") << QByteArray("web")
                               << QByteArray("https://example.org/a?b=c#d");
        QTest::newRow("other scheme") << QByteArray("x-test:a%20b") << QByteArray("web") << QByteArray("x-test:a%20b");
        QTest::newRow("characters to encode")
            << QByteArray("HTTPS://example.org/a b\"$(x)\xC3\xA9") << QByteArray("web")
            << QByteArray("https://example.org/a%20b%22$(x)%C3%A9");
        QTest::newRow("file") << QByteArray("file://" + root() + "/other/a%20b.txt") << QByteArray("text")
                              << QByteArray(root() + "/other/a b.txt");
        QTest::newRow("file of this computer") << QByteArray("file://localhost" + root() + "/other/a%20b.txt")
                                               << QByteArray("text") << QByteArray(root() + "/other/a b.txt");
        QTest::newRow("path") << QByteArray(root() + "/other/a b.txt") << QByteArray("text")
                              << QByteArray(root() + "/other/a b.txt");
        QTest::newRow("name that is not UTF-8")
            << QByteArray("file://" + root() + "/other/caf%E9.flac") << QByteArray("list")
            << QByteArray("file://" + root() + "/other/caf%E9.flac");
        QTest::newRow("folder") << QByteArray("file://" + root() + "/other") << QByteArray("files")
                                << QByteArray("file://" + root() + "/other");
    }

    void addresses()
    {
        QFETCH(const QByteArray, address);
        QFETCH(const QByteArray, app);
        QFETCH(const QByteArray, document);
        QVERIFY(putAt(root() + "/other/a b.txt", "x"));
        QVERIFY(putAt(root() + "/other/caf\xE9.flac", "x"));
        QCOMPARE(::chmod(QByteArray(root() + "/other/a b.txt").constData(), 0755), 0);
        QVERIFY(put("link.desktop", location(address)));
        const FileOpenResult result = open({"link.desktop"});
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(takeArguments(), (QByteArrayList{app, document}));
    }

    void refusedAddresses_data()
    {
        QTest::addColumn<QByteArray>("address");
        QTest::addColumn<Error>("error");
        const QByteArray other = "file://" + root() + "/other/";
        QTest::newRow("no handler") << QByteArray("mailto:a@example.org") << Error::NoApp;
        QTest::newRow("app link") << QByteArray(other + "evil.desktop") << Error::RefusedApp;
        QTest::newRow("path of an app link") << QByteArray(root() + "/other/evil.desktop") << Error::RefusedApp;
        QTest::newRow("app link with another name") << QByteArray(other + "evil.txt") << Error::RefusedApp;
        QTest::newRow("location link") << QByteArray(other + "next.desktop") << Error::RefusedApp;
        QTest::newRow("missing") << QByteArray(other + "gone") << Error::FileMissing;
        QTest::newRow("device") << QByteArray("file:///dev/null") << Error::NotOpenable;
        QTest::newRow("other computer") << QByteArray("file://server/a.txt") << Error::RefusedAddress;
        QTest::newRow("no scheme") << QByteArray("example.org") << Error::RefusedAddress;
        QTest::newRow("option") << QByteArray("--evil") << Error::RefusedAddress;
        QTest::newRow("no host") << QByteArray("https:///x") << Error::RefusedAddress;
        QTest::newRow("line break") << QByteArray("https://example.org/\\nx") << Error::RefusedAddress;
        QTest::newRow("NUL") << QByteArray(other + "a%00b") << Error::RefusedAddress;
    }

    void refusedAddresses()
    {
        QFETCH(const QByteArray, address);
        QFETCH(const Error, error);
        QVERIFY(install("runner", "app runner %f", "application/x-desktop;application/octet-stream;"));
        QVERIFY(putAt(root() + "/other/evil.desktop", appLink("app evil")));
        QVERIFY(putAt(root() + "/other/evil.txt", appLink("app evil")));
        QVERIFY(putAt(root() + "/other/next.desktop", location("https://example.org")));
        QVERIFY(put("link.desktop", location(address)));
        const FileOpenResult result = open({"link.desktop"});
        QVERIFY(!result.reason.isEmpty());
        QCOMPARE(result.error, error);
        // The reason names the file behind the address, and not the link.
        QVERIFY(error != Error::RefusedApp || result.reason.contains(QLatin1String("/other/")));
        QVERIFY(nothingStarted());
    }

    // --- The folder itself ---

    void openedFolder_data()
    {
        QTest::addColumn<QString>("folder");
        QTest::newRow("desktop") << s_guard->desktop();
        QTest::newRow("home") << s_guard->home();
    }
    void openedFolder()
    {
        QFETCH(const QString, folder);
        m_opener->setFolder(folder);
        const FileOpenResult result = wait(m_opener->openFolder(QStringLiteral("token-1")));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(result.operation, FileOpener::Operation::OpenFolder);
        QCOMPARE(result.startCount, 1);
        const QList<Started> started = takeStarted(1);
        QCOMPARE(started.size(), 1);
        const QByteArray address = "file://" + QFile::encodeName(folder).toPercentEncoding("/");
        QCOMPARE(started[0].arguments, (QByteArrayList{"files", address}));
        QCOMPARE(started[0].token, QByteArray("token-1"));
    }

    void folderThatDoesNotOpen()
    {
        const QString file = s_guard->root() + QLatin1String("/other/a.txt");
        QVERIFY(putAt(QFile::encodeName(file), "x"));
        m_opener->setFolder(file);
        FileOpenResult result = wait(m_opener->openFolder());
        QCOMPARE(result.error, Error::FolderUnusable);
        QCOMPARE(result.folderState, FolderState::NotAFolder);
        m_opener->setFolder(s_guard->root() + QLatin1String("/other/gone"));
        result = wait(m_opener->openFolder());
        QCOMPARE(result.error, Error::FolderUnusable);
        QCOMPARE(result.folderState, FolderState::Missing);
        QVERIFY(nothingStarted());
    }

    void fileManagerThatIsMissing()
    {
        QVERIFY(install("files", "gone %U", "inode/directory;"));
        const QByteArray path = QFile::encodeName(s_guard->desktop());
        FileOpenResult result = wait(m_opener->openFolder());
        QCOMPARE(errorsOf(result), QList<Error>{Error::ProgramMissing});
        QCOMPARE(result.failures[0].fileName, path);
        QCOMPARE(result.failures[0].appName, QStringLiteral("FILES"));
        QVERIFY(install("files", "app files %U", "text/x-other;"));
        result = wait(m_opener->openFolder());
        QCOMPARE(errorsOf(result), QList<Error>{Error::NoApp});
        QCOMPARE(result.failures[0].fileName, path);
        QVERIFY(nothingStarted());
    }

    /// No file manager answers, so each of these opens the folder. test_busapp has the case with no bus.
    void entryInItsFolder()
    {
        QVERIFY(put("a.txt", "x"));
        const QByteArray desktop = QFile::encodeName(s_guard->desktop());
        const QByteArray other = QFile::encodeName(s_guard->root()) + "/other";
        const QByteArray odd = other + "/caf\xE9";
        QCOMPARE(::mkdir(odd.constData(), 0700), 0);
        QVERIFY(putAt(odd + "/b.txt", "x"));
        QVERIFY(putAt(other + "/c.txt", "x"));
        const auto link = [&](const QByteArray& target, const char* name) {
            const QByteArray path = desktop + '/' + name;
            return ::symlink(target.constData(), path.constData()) == 0;
        };
        QVERIFY(link(odd + "/b.txt", "odd") && link("../../other/c.txt", "relative") && link("loop", "loop"));
        const auto opens = [&](quint64 id, const QByteArray& folder) {
            const FileOpenResult result = wait(id);
            QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
            QCOMPARE(result.operation, FileOpener::Operation::ShowInFolder);
            QCOMPARE(result.startCount, 1);
            const QList<Started> started = takeStarted(1);
            QCOMPARE(started.size(), 1);
            const QByteArray address = "file://" + folder.toPercentEncoding("/");
            QCOMPARE(started[0].arguments, (QByteArrayList{"files", address}));
            QCOMPARE(started[0].token, QByteArray("token-1"));
        };
        const QString token = QStringLiteral("token-1");
        opens(m_opener->showInFolder("a.txt", token), desktop);
        opens(m_opener->showInFolder("loop", token), desktop); // the link itself
        opens(m_opener->showOriginal("relative", token), other);
        opens(m_opener->showOriginal("odd", token), odd);
        QCOMPARE(errorsOf(wait(m_opener->showOriginal("loop"))), QList<Error>{Error::FileMissing});

        // The failure of the folder has its path.
        QVERIFY(install("files", "gone %U", "inode/directory;"));
        const FileOpenResult result = wait(m_opener->showInFolder("a.txt"));
        QCOMPARE(errorsOf(result), QList<Error>{Error::ProgramMissing});
        QCOMPARE(result.failures[0].fileName, desktop);
        QVERIFY(nothingStarted());
    }

    // --- An address that is in no file ---

    void openedAddresses_data()
    {
        QTest::addColumn<QString>("address");
        QTest::addColumn<QString>("fallback");
        QTest::addColumn<QByteArrayList>("arguments");
        const QString folders = QStringLiteral("inode/directory");
        QTest::newRow("web") << QStringLiteral("https://example.org/a b") << QString()
                             << QByteArrayList{"web", "https://example.org/a%20b"};
        QTest::newRow("trash") << QStringLiteral("trash:///") << folders << QByteArrayList{"files", "trash:///"};
        QTest::newRow("the app of the scheme is first")
            << QStringLiteral("x-test:a") << folders << QByteArrayList{"web", "x-test:a"};
    }

    void openedAddresses()
    {
        QFETCH(const QString, address);
        QFETCH(const QString, fallback);
        QFETCH(const QByteArrayList, arguments);
        // An address needs no folder.
        m_opener->setFolder(QString());
        const FileOpenResult result = wait(m_opener->openAddress(address, fallback, QStringLiteral("token-1")));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(result.operation, FileOpener::Operation::OpenAddress);
        QCOMPARE(result.startCount, 1);
        const QList<Started> started = takeStarted(1);
        QCOMPARE(started.size(), 1);
        QCOMPARE(started[0].arguments, arguments);
        QCOMPARE(started[0].token, QByteArray("token-1"));
    }

    void appOfTheSchemeThatTakesOnlyPaths()
    {
        QVERIFY(install("paths", "app paths %F", "x-scheme-handler/trash;"));
        const QString trash = QStringLiteral("trash:///");
        QCOMPARE(wait(m_opener->openAddress(trash, QStringLiteral("inode/directory"))).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"files", "trash:///"}));
        // Without another app, the error is about this one.
        QCOMPARE(wait(m_opener->openAddress(trash)).error, Error::NotForThisApp);
        QVERIFY(nothingStarted());
    }

    void addressesThatDoNotOpen_data()
    {
        QTest::addColumn<QString>("address");
        QTest::addColumn<QString>("fallback");
        QTest::addColumn<Error>("error");
        const QString file = s_guard->root() + QLatin1String("/other/a.txt");
        const QString folders = QStringLiteral("inode/directory");
        QTest::newRow("no app") << QStringLiteral("trash:///") << QString() << Error::NoApp;
        QTest::newRow("no app for the fallback")
            << QStringLiteral("trash:///") << QStringLiteral("image/gif") << Error::NoApp;
        QTest::newRow("app with no address")
            << QStringLiteral("trash:///") << QStringLiteral("text/plain") << Error::NotForThisApp;
        QTest::newRow("long") << QString(QLatin1String("data:,") + QString(100000, u'a')) << QString() << Error::NoApp;
        QTest::newRow("long scheme") << QString(QString(100000, u'a') + QLatin1String(":x")) << QString()
                                     << Error::NoApp;
        QTest::newRow("path") << file << folders << Error::RefusedAddress;
        QTest::newRow("file") << QString(QLatin1String("file://") + file) << folders << Error::RefusedAddress;
        QTest::newRow("file in capitals")
            << QString(QLatin1String("FILE://") + file) << folders << Error::RefusedAddress;
        QTest::newRow("empty") << QString() << folders << Error::RefusedAddress;
        QTest::newRow("option") << QStringLiteral("--evil") << folders << Error::RefusedAddress;
        QTest::newRow("line break") << QStringLiteral("https://example.org/\nx") << folders << Error::RefusedAddress;
    }

    void addressesThatDoNotOpen()
    {
        QFETCH(const QString, address);
        QFETCH(const QString, fallback);
        QFETCH(const Error, error);
        QVERIFY(putAt(root() + "/other/a.txt", "x"));
        const FileOpenResult result = wait(m_opener->openAddress(address, fallback));
        QCOMPARE(result.error, error);
        QCOMPARE(errorsOf(result), QList<Error>{error});
        QCOMPARE(result.failures[0].fileName, address.toUtf8());
        QVERIFY(!result.reason.isEmpty());
        QVERIFY(result.reason.size() < 1000);
        QCOMPARE(result.reason.contains(QLatin1String("line break")), address.contains(u'\n'));
        QCOMPARE(result.startCount, 0);
        QVERIFY(nothingStarted());
    }

    void appOfAnAddressThatCannotStart()
    {
        QVERIFY(install("broken", "gone %u", "x-scheme-handler/trash;"));
        const FileOpenResult result =
            wait(m_opener->openAddress(QStringLiteral("trash:///"), QStringLiteral("inode/directory")));
        QCOMPARE(errorsOf(result), QList<Error>{Error::ProgramMissing});
        QCOMPARE(result.failures[0].appName, QStringLiteral("BROKEN"));
        QVERIFY(nothingStarted());
    }

    void appWithNoAddress()
    {
        QVERIFY(put("link.desktop", location("https://example.org")));
        QCOMPARE(open({"link.desktop"}, QStringLiteral("text.desktop")).error, Error::NotForThisApp);
        QVERIFY(nothingStarted());
        const FileOpenResult listed = wait(m_opener->listApps({"link.desktop"}));
        QCOMPARE(listed.mimeType, QStringLiteral("x-scheme-handler/https"));
        QCOMPARE(idsOf(listed.apps), QStringList{QStringLiteral("*web.desktop")});
        QCOMPARE(idsOf(listed.otherApps),
                 (QStringList{QStringLiteral("files.desktop"), QStringLiteral("list.desktop")}));
    }

    // --- The list ---

    void listOfTheApps()
    {
        QVERIFY(install("best", "app best %f", "text/plain;", "Name[de]=Beste\nNoDisplay=true\n"));
        QVERIFY(install("quiet", "app quiet %f", "text/plain;", "NoDisplay=true\n"));
        QVERIFY(install("kde", "app kde %f", "text/plain;", "OnlyShowIn=KDE;\n"));
        QVERIFY(install("zed", "app zed %f", "text/plain;"));
        QVERIFY(putAt(userList(), "[Default Applications]\ntext/plain=best.desktop\n"));
        QVERIFY(put("notes.txt"));
        qputenv("LC_ALL", "de_DE.UTF-8");
        const FileOpenResult result = wait(m_opener->listApps({"notes.txt"}));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(result.operation, FileOpener::Operation::ListApps);
        QCOMPARE(result.mimeType, QStringLiteral("text/plain"));
        QVERIFY(!result.typeText.isEmpty());
        QCOMPARE(idsOf(result.apps),
                 (QStringList{QStringLiteral("*best.desktop"), QStringLiteral("text.desktop"),
                              QStringLiteral("zed.desktop")}));
        QCOMPARE(result.apps[0].name, QStringLiteral("Beste"));
        QCOMPARE(result.apps[0].icon, QStringLiteral("best-icon"));
        QCOMPARE(idsOf(result.otherApps),
                 (QStringList{QStringLiteral("files.desktop"), QStringLiteral("list.desktop"),
                              QStringLiteral("one.desktop"), QStringLiteral("web.desktop")}));
        QVERIFY(nothingStarted());
    }

    void orderOfTheOtherApps_data()
    {
        QTest::addColumn<QLocale>("locale");
        QTest::newRow("no locale") << QLocale::c();
        QTest::newRow("English") << QLocale(QLocale::English);
    }

    void orderOfTheOtherApps()
    {
        QFETCH(QLocale, locale);
        QLocale::setDefault(locale);
        const auto restore = qScopeGuard([] {
            QLocale::setDefault(QLocale::system());
        });
        for (const char* name : {"Zoom", "kitty", "Écran", "Tool 10", "Alacritty", "Tool 2"}) {
            QVERIFY(putAt(root() + "/system/applications/named-" + QByteArray(name).toHex() + ".desktop",
                          "[Desktop Entry]\nType=Application\nName=" + QByteArray(name)
                              + "\nExec=app x %f\nMimeType=audio/flac;\n"));
        }
        QVERIFY(put("notes.txt"));
        const FileOpenResult result = wait(m_opener->listApps({"notes.txt"}));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QStringList names;
        for (const FileOpenApp& app : result.otherApps) {
            if (app.id.startsWith(QLatin1String("named-"))) {
                names.append(app.name);
            }
        }
        QCOMPARE(names,
                 (QStringList{QStringLiteral("Alacritty"), QStringLiteral("Écran"), QStringLiteral("kitty"),
                              QStringLiteral("Tool 2"), QStringLiteral("Tool 10"), QStringLiteral("Zoom")}));
    }

    void listForSeveralEntries()
    {
        QVERIFY(install("both", "app both %f", "image/png;text/plain;"));
        QVERIFY(put("a.txt"));
        QVERIFY(put("b.png"));
        QVERIFY(put("c.txt"));
        FileOpenResult result = wait(m_opener->listApps({"a.txt", "c.txt"}));
        QCOMPARE(result.mimeType, QStringLiteral("text/plain"));
        QCOMPARE(idsOf(result.apps), (QStringList{QStringLiteral("*both.desktop"), QStringLiteral("text.desktop")}));
        result = wait(m_opener->listApps({"a.txt", "b.png"}));
        QCOMPARE(result.mimeType, QString());
        QCOMPARE(idsOf(result.apps), QStringList{QStringLiteral("*both.desktop")});
        QVERIFY(putAt(userList(), "[Default Applications]\ntext/plain=text.desktop\n"));
        result = wait(m_opener->listApps({"a.txt", "b.png"}));
        QCOMPARE(idsOf(result.apps), QStringList{QStringLiteral("both.desktop")});
    }

    void unreadableDefaultsAreTold()
    {
        QVERIFY(QDir().mkpath(QFile::decodeName(userList())));
        QVERIFY(put("a.txt"));
        const FileOpenResult result = open({"a.txt"});
        QCOMPARE(result.error, Error::NoError);
        QVERIFY(result.reason.contains(QLatin1String("mimeapps.list")));
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("a.txt")}));
    }

    // --- The default app ---

    void alwaysUseThisApp()
    {
        const QByteArray before = "# mine\n[X]\na=b\n[Removed Associations]\ntext/plain=one.desktop;x.desktop;\n";
        QVERIFY(putAt(userList(), before));
        QVERIFY(put("notes.txt"));
        const FileOpenResult result =
            wait(m_opener->setDefaultApp(QStringLiteral("text/plain"), QStringLiteral("one.desktop")));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(result.operation, FileOpener::Operation::SetDefaultApp);
        QCOMPARE(contentAt(userList()),
                 QByteArray("# mine\n[X]\na=b\n[Removed Associations]\ntext/plain=x.desktop;\n\n"
                            "[Default Applications]\ntext/plain=one.desktop;\n\n"
                            "[Added Associations]\ntext/plain=one.desktop;\n"));
        QCOMPARE(open({"notes.txt"}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"one", entryPath("notes.txt")}));

        // An app that has the type needs no association.
        QCOMPARE(wait(m_opener->setDefaultApp(QStringLiteral("image/png"), QStringLiteral("one.desktop"))).error,
                 Error::NoError);
        QVERIFY(contentAt(userList()).contains("text/plain=one.desktop;\nimage/png=one.desktop;\n"));
        QCOMPARE(contentAt(userList()).count("image/png"), 1);
    }

    void refusedDefaults_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<QString>("app");
        QTest::addColumn<Error>("error");
        const QString plain = QStringLiteral("text/plain");
        const QString one = QStringLiteral("one.desktop");
        for (const char* type : {"", "text", "/", "text/", "text/a=b", "text/plain\n[X]", "text/a b", "[text/plain]",
                                 "#text/plain", "a/b/c", "text/pl;ain"}) {
            QTest::addRow("type \"%s\"", type) << QString::fromLatin1(type) << one << Error::InvalidType;
        }
        QTest::newRow("no app") << plain << QString() << Error::UnknownApp;
        QTest::newRow("not installed") << plain << QStringLiteral("gone.desktop") << Error::UnknownApp;
        QTest::newRow("path") << plain << QStringLiteral("../x.desktop") << Error::UnknownApp;
        QTest::newRow("two") << plain << QStringLiteral("one.desktop;text.desktop") << Error::UnknownApp;
        QTest::newRow("scheme for an app of files")
            << QStringLiteral("x-scheme-handler/https") << one << Error::NotForThisApp;
    }

    void refusedDefaults()
    {
        QFETCH(const QString, type);
        QFETCH(const QString, app);
        QFETCH(const Error, error);
        const QByteArray before = "[Default Applications]\ntext/plain=text.desktop";
        QVERIFY(putAt(userList(), before));
        const FileOpenResult result = wait(m_opener->setDefaultApp(type, app));
        QCOMPARE(result.error, error);
        QVERIFY(result.reason.contains(QLatin1String("nothing changed")));
        QCOMPARE(contentAt(userList()), before);
    }

    /// The app opens the type today, but only because of the parent of it.
    void defaultOfAParentIsNoAssociation()
    {
        QVERIFY(put("a.c", "int main() { return 0; }\n"));
        const QString type = QStringLiteral("text/x-csrc");
        QCOMPARE(wait(m_opener->listApps({"a.c"})).mimeType, type);
        QCOMPARE(wait(m_opener->setDefaultApp(type, QStringLiteral("text.desktop"))).error, Error::NoError);
        const QByteArray list = contentAt(userList());
        QVERIFY2(list.contains("[Default Applications]\ntext/x-csrc=text.desktop"), list.constData());
        QVERIFY2(list.contains("[Added Associations]\ntext/x-csrc=text.desktop"), list.constData());
        QCOMPARE(wait(m_opener->setDefaultApp(QStringLiteral("text/plain"), QStringLiteral("one.desktop"))).error,
                 Error::NoError);
        QCOMPARE(open({"a.c"}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("a.c")}));
    }

    /// The choice in another program, which writes no association.
    void defaultWithNoAssociation()
    {
        QVERIFY(put("a.png"));
        QVERIFY(putAt(userList(), "[Default Applications]\nimage/png=list.desktop\n"));
        QCOMPARE(open({"a.png"}).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"list", url("a.png")}));
        QCOMPARE(idsOf(wait(m_opener->listApps({"a.png"})).apps),
                 (QStringList{QStringLiteral("*list.desktop"), QStringLiteral("one.desktop")}));
        QCOMPARE(wait(m_opener->setDefaultApp(QStringLiteral("image/png"), QStringLiteral("list.desktop"))).error,
                 Error::NoError);
        QVERIFY(contentAt(userList()).contains("[Added Associations]\nimage/png=list.desktop"));
    }

    void damagedDefaultsStay()
    {
        const QByteArray before = "[Default Applications]\ntext/plain=text.desktop\nsome text\n";
        QVERIFY(putAt(userList(), before));
        const FileOpenResult result =
            wait(m_opener->setDefaultApp(QStringLiteral("text/plain"), QStringLiteral("one.desktop")));
        QCOMPARE(result.error, Error::FileDamaged);
        QVERIFY(result.reason.contains(QLatin1String("nothing changed")));
        QCOMPARE(contentAt(userList()), before);
    }

    void defaultOfThisDesktopIsFixed()
    {
        QVERIFY(
            putAt(root() + "/home/.config/test-mimeapps.list", "[Default Applications]\ntext/plain=text.desktop\n"));
        const FileOpenResult result =
            wait(m_opener->setDefaultApp(QStringLiteral("text/plain"), QStringLiteral("one.desktop")));
        QCOMPARE(result.error, Error::DefaultIsFixed);
        QVERIFY(!QFile::exists(QFile::decodeName(userList())));
    }

    void fullDiskKeepsTheDefaults()
    {
        const QByteArray before = "[Default Applications]\ntext/plain=text.desktop\n";
        QVERIFY(putAt(userList(), before));
        SystemCalls::setSyncError(ENOSPC);
        const FileOpenResult result =
            wait(m_opener->setDefaultApp(QStringLiteral("text/plain"), QStringLiteral("one.desktop")));
        SystemCalls::setSyncError(0);
        QCOMPARE(result.error, Error::DiskFull);
        QCOMPARE(contentAt(userList()), before);
        QCOMPARE(QDir(s_guard->home() + QLatin1String("/.config"))
                     .entryList({QStringLiteral("*mimeapps*")}, QDir::Files | QDir::Hidden),
                 QStringList{QStringLiteral("mimeapps.list")});
    }

    // --- The thread ---

    /// The second call opens no `.desktop` file of an app that did not change.
    void appsAreReadOnce()
    {
        const QByteArray path = root() + "/system/applications/text.desktop";
        QVERIFY(put("a.txt"));
        std::atomic<bool> isOpened = false;
        const auto isRead = [&] {
            isOpened = false;
            SystemCalls::setAfterOpen(path, [&isOpened] {
                isOpened = true;
            });
            return wait(m_opener->listApps({"a.txt"})).error == Error::NoError && isOpened;
        };
        QVERIFY(isRead());
        // A file that changed a moment ago can change again with the same
        // stamp. So it is read until it is old enough.
        QTRY_VERIFY_WITH_TIMEOUT(!isRead(), kTimeoutMs);
        QVERIFY(!isRead());
        QCOMPARE(::chmod(path.constData(), 0600), 0); // the time of the change
        QVERIFY(isRead());
    }

    void slowDiskDoesNotStopTheProgram()
    {
        QVERIFY(put("a.txt"));
        QSemaphore isIn;
        QSemaphore mayGo;
        SystemCalls::setAfterOpen("a.txt", [&] {
            isIn.release();
            mayGo.acquire();
        });
        const quint64 id = m_opener->open({"a.txt"});
        QVERIFY(isIn.tryAcquire(1, kTimeoutMs));
        QVERIFY(m_results.isEmpty());
        const quint64 second = m_opener->listApps({"a.txt"});
        mayGo.release();
        QCOMPARE(wait(id).error, Error::NoError);
        QCOMPARE(wait(second).error, Error::NoError);
        QCOMPARE(takeArguments(), (QByteArrayList{"text", entryPath("a.txt")}));
    }

    void destructorDropsTheStarts()
    {
        QVERIFY(put("a.txt"));
        QVERIFY(put("b.txt"));
        QSemaphore isIn;
        QSemaphore mayGo;
        SystemCalls::setAfterOpen("a.txt", [&] {
            isIn.release();
            mayGo.acquire();
        });
        m_opener->open({"a.txt", "b.txt"});
        m_opener->open({"b.txt"});
        QVERIFY(isIn.tryAcquire(1, kTimeoutMs));
        QElapsedTimer timer;
        timer.start();
        m_opener.reset(); // the thread hangs, so it stays alone
        QVERIFY(timer.elapsed() < kTimeoutMs / 3);
        mayGo.release();
        QVERIFY(nothingStarted());
        QTRY_VERIFY_WITH_TIMEOUT(threadIsGone(), kTimeoutMs);
        QVERIFY(nothingStarted());
        QVERIFY(m_results.isEmpty());
    }

    static bool threadIsGone()
    {
        const QStringList tasks = QDir(QStringLiteral("/proc/self/task")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        return std::ranges::none_of(tasks, [](const QString& task) {
            QFile file(QStringLiteral("/proc/self/task/%1/comm").arg(task));
            return file.open(QIODevice::ReadOnly) && file.readAll().trimmed() == "file-opener";
        });
    }

    /// It prints the times. Only the count of the entries is checked.
    void manyEntriesAndApps()
    {
        constexpr int apps = 500;
        constexpr int entries = 5000;
        for (int i = 0; i < apps; ++i) {
            QVERIFY(install("app" + QByteArray::number(i), "app many %F", i % 10 == 0 ? "text/plain;" : "image/gif;",
                            QByteArray("Comment[de]=x\n").repeated(100)));
        }
        QByteArrayList names;
        for (int i = 0; i < entries; ++i) {
            names.append(QByteArray::number(i) + ".txt");
            QVERIFY(put(names.constLast()));
        }
        QTest::qWait(1100); // so that the second call can use the cache
        const auto measure = [this](const QByteArrayList& list, const char* what) {
            QElapsedTimer timer;
            timer.start();
            const quint64 id = m_opener->listApps(list);
            const qint64 inTheCall = timer.nsecsElapsed() / 1000;
            const FileOpenResult result = wait(id);
            qInfo("%s: %lld ms, and %lld us in the thread of the interface", what, qlonglong(timer.elapsed()),
                  qlonglong(inTheCall));
            return result.error == Error::NoError && result.apps.size() >= apps / 10;
        };
        QVERIFY(measure(names.first(1), "first list, 505 apps, 1 entry"));
        QVERIFY(measure(names.first(1), "second list, 505 apps, 1 entry"));
        QVERIFY(measure(names, "505 apps, 5000 entries"));
    }
};

int main(int argc, char** argv)
{
    // Before the guard, which changes the environment.
    QByteArray folders = qgetenv("XDG_DATA_DIRS");
    if (folders.isEmpty()) {
        folders = "/usr/local/share:/usr/share";
    }
    const QByteArrayList all = folders.split(':');
    for (const QByteArray& folder : all) {
        if (s_mimeFolder.isEmpty() && QFile::exists(QFile::decodeName(folder + "/mime/mime.cache"))) {
            s_mimeFolder = folder + "/mime";
        }
    }
    s_busSocket = testBusSocket();
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication application(argc, argv);
    FileOpenerTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_fileopener.moc"
