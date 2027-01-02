// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The start of an app. Each app and each terminal here is the program
// LAUNCHED_APP under another name. It only writes its arguments and its
// variables into a file. PATH, HOME and TERMINAL point into a temporary folder,
// so no program of the system can start.

#include <PhosphorShellLauncher/AppsProvider.h>
#include <PhosphorShellLauncher/CommandProvider.h>
#include <PhosphorShellLauncher/DesktopEntry.h>
#include <PhosphorShellLauncher/PreparedStart.h>

#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QFuture>
#include <QTemporaryDir>
#include <QTest>
#include <QVariantMap>

#include <optional>
#include <utility>

using namespace PhosphorShellLauncher;
using PhosphorRegistry::ILauncherProvider;

namespace {

/// What the program of the tests got.
struct Run
{
    QStringList arguments;
    QString folder;
    QMap<QString, QString> variables;
};

/// An app that has only a D-Bus name.
class BusApp : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Application")

public:
    QList<QVariantMap> calls;

public Q_SLOTS:
    void Activate(const QVariantMap& platformData)
    {
        calls.append(platformData);
    }
};

/// The bus of `dbus-run-session`, which each test of CTest gets. The bus that
/// the service manager starts for the user has its address in /run/user.
bool hasPrivateBus()
{
    const QByteArray address = qgetenv("DBUS_SESSION_BUS_ADDRESS");
    return !address.isEmpty() && !address.contains("/run/user/");
}

} // namespace

class AppLaunchTest : public QObject
{
    Q_OBJECT

private:
    std::optional<QTemporaryDir> m_folder;

    [[nodiscard]] QString path(const QString& name) const
    {
        return m_folder->path() + u'/' + name;
    }

    /// Puts the program of the tests into the folder.
    QString install(const QString& name)
    {
        const QString target = path(name);
        QDir().mkpath(QFileInfo(target).path());
        return QFile::copy(QStringLiteral(LAUNCHED_APP), target) ? target : QString();
    }

    /// Writes a `.desktop` file and reads it.
    std::optional<DesktopEntry> entryOf(const QByteArray& keys,
                                        const QString& name = QStringLiteral("org.example.App.desktop"))
    {
        QDir().mkpath(path(QStringLiteral("applications")));
        QFile file(path(QStringLiteral("applications/") + name));
        if (!file.open(QIODevice::WriteOnly)) {
            return std::nullopt;
        }
        file.write("[Desktop Entry]\nType=Application\nName=My \"best\" app\nIcon=an icon\n" + keys + '\n');
        file.close();
        return DesktopEntry::parse(file.fileName(), QString());
    }

    std::optional<Run> takeRun()
    {
        QFile file(path(QStringLiteral("output")));
        if (!QTest::qWaitFor([&file] {
                return file.exists();
            })
            || !file.open(QIODevice::ReadOnly)) {
            return std::nullopt;
        }
        const QByteArrayList parts = file.readAll().split('\0');
        file.remove();
        Run run;
        for (qsizetype i = 0; i + 1 < parts.size(); i += 2) {
            const QString value = QString::fromUtf8(parts[i + 1]);
            if (parts[i] == "argument") {
                run.arguments.append(value);
            } else if (parts[i] == "folder") {
                run.folder = value;
            } else if (parts[i] == "variable") {
                run.variables.insert(value.section(u'=', 0, 0), value.section(u'=', 1));
            }
        }
        return run;
    }

    bool hasNoRun()
    {
        QTest::qWait(300);
        return !QFile::exists(path(QStringLiteral("output")));
    }

private Q_SLOTS:
    void init()
    {
        m_folder.emplace();
        QVERIFY(m_folder->isValid());
        QVERIFY(QDir().mkpath(path(QStringLiteral("home"))));
        QVERIFY(qputenv("PATH", path(QStringLiteral("bin")).toUtf8()));
        QVERIFY(qputenv("HOME", path(QStringLiteral("home")).toUtf8()));
        QVERIFY(qputenv("APP_LINK_OUTPUT", path(QStringLiteral("output")).toUtf8()));
        for (const char* name : {"TERMINAL", "XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID", "NOTIFY_SOCKET"}) {
            QVERIFY(qunsetenv(name));
        }
        if (!hasPrivateBus()) {
            const QString address = QLatin1String("unix:path=") + path(QStringLiteral("no-bus"));
            QVERIFY(qputenv("DBUS_SESSION_BUS_ADDRESS", address.toUtf8()));
            m_hasBus = false;
        }
        QVERIFY(!install(QStringLiteral("bin/app")).isEmpty());
    }

    void fieldCodesHaveTheirValues()
    {
        const auto entry = entryOf("Exec=app --title %c %i --file %k 100%% %U");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments,
                 (QStringList{path(QStringLiteral("bin/app")), QStringLiteral("--title"),
                              QStringLiteral("My \"best\" app"), QStringLiteral("--icon"), QStringLiteral("an icon"),
                              QStringLiteral("--file"), entry->filePath, QStringLiteral("100%")}));
    }

    void onlyASpaceDividesTheArguments()
    {
        const auto entry = entryOf("Exec=app a\u00A0b \"c  d\"");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.sliced(1), (QStringList{QStringLiteral("a\u00A0b"), QStringLiteral("c  d")}));
    }

    /// Lines that break the specification. Installed apps have some of them,
    /// and they must go on to start.
    void faultyLinesStart_data()
    {
        QTest::addColumn<QByteArray>("exec");
        QTest::addColumn<QStringList>("arguments");
        const auto row = [](const char* name, const QByteArray& exec, const QStringList& arguments) {
            QTest::newRow(name) << exec << arguments;
        };
        row("quotes in a word, as Wine writes", "app PREFIX=\"/home/a b/.wine\" C:\\\\\\\\windows\\\\\\\\a.lnk",
            {QStringLiteral("PREFIX=/home/a b/.wine"), QStringLiteral("C:\\windows\\a.lnk")});
        row("space and parentheses, as Wine writes", R"(app C:\\\\Program\\ Files\\ \\(x86\\)\\\\a.lnk)",
            {QStringLiteral("C:\\Program Files (x86)\\a.lnk")});
        row("path that nobody escaped", R"(app C:\\Games\\(new)\\a.exe --dir=C:\\b\\ --c)",
            {QStringLiteral("C:\\Games\\(new)\\a.exe"), QStringLiteral("--dir=C:\\b\\"), QStringLiteral("--c")});
        row("path of a server", R"(app \\\\server\\share\\a.exe)", {QStringLiteral("\\\\server\\share\\a.exe")});
        row("escaped semicolon in quotes", R"(app -c "cd /a\; ./run")",
            {QStringLiteral("-c"), QStringLiteral("cd /a; ./run")});
        row("semicolon for find", R"(app -c "find -exec a {} \\;")",
            {QStringLiteral("-c"), QStringLiteral("find -exec a {} \\;")});
        row("backslash before a letter", R"(app C:\\a\\b c\\)", {QStringLiteral("C:\\a\\b"), QStringLiteral("c\\")});
        row("characters with no quotes", "app --a=b;c ~/d *.e $F #g (h) i&j 'k l'",
            {QStringLiteral("--a=b;c"), QStringLiteral("~/d"), QStringLiteral("*.e"), QStringLiteral("$F"),
             QStringLiteral("#g"), QStringLiteral("(h)"), QStringLiteral("i&j"), QStringLiteral("'k"),
             QStringLiteral("l'")});
        row("quote with no end", "app \"a b", {QStringLiteral("a b")});
        row("text behind quotes", "app \"a b\"c", {QStringLiteral("a bc")});
        row("needless escape in quotes", "app \"C:\\\\path\\\\$x\"", {QStringLiteral("C:\\path$x")});
        row("document in quotes", "app \"%f\" a", {QStringLiteral("a")});
        row("document in a word", "app --file=%F a", {QStringLiteral("--file="), QStringLiteral("a")});
        row("two documents", "app %f %u a", {QStringLiteral("a")});
        row("unknown code", "app a%zb 5%", {QStringLiteral("ab"), QStringLiteral("5%")});
        row("tab", "app a\\tb", {QStringLiteral("a"), QStringLiteral("b")});
        row("code before the program", "%f app a", {QStringLiteral("a")});
        row("name before the program", "%c app a", {QStringLiteral("a")});
        row("long", "app " + QByteArray(5000, 'a'), {QString(5000, u'a')});
    }
    void faultyLinesStart()
    {
        QFETCH(const QByteArray, exec);
        QFETCH(const QStringList, arguments);
        const auto entry = entryOf("Exec=" + exec);
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments, QStringList{path(QStringLiteral("bin/app"))} + arguments);
        QCOMPARE(entry->execArgs(), QStringList{QStringLiteral("app")} + arguments);
    }

    void nameInAFaultyLine()
    {
        const auto entry = entryOf("Exec=app -caption \"%c\" --icon=%i");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(
            run->arguments.sliced(1),
            (QStringList{QStringLiteral("-caption"), QStringLiteral("My \"best\" app"), QStringLiteral("--icon=")}));
    }

    /// The word can be a script for a shell. A name such as "Don't Starve"
    /// would break it, and one with "$(...)" would run.
    void nameInsideAFaultyWord()
    {
        const auto entry = entryOf("Exec=app -c \"run '%c' %k\"");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.sliced(1), (QStringList{QStringLiteral("-c"), QStringLiteral("run '' ")}));
    }

    /// The line is valid, but no program has such a name.
    void otherBlankBehindTheProgram()
    {
        const auto entry = entryOf("Exec=app\u3000a b");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.sliced(1), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
    }

    /// A value of the file never selects the program.
    void nameIsNotTheProgram()
    {
        QVERIFY(!install(QStringLiteral("bin/My \"best\" app")).isEmpty());
        const auto entry = entryOf("Exec=\"%c\"");
        QVERIFY(entry);
        QVERIFY(!AppsProvider::launch(*entry));
        QVERIFY(hasNoRun());
    }

    void programInTheWorkingFolder()
    {
        const QString program = install(QStringLiteral("game/run"));
        const auto entry = entryOf("Exec=./run a\nPath=" + path(QStringLiteral("game")).toUtf8());
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(QFileInfo(QDir(run->folder), run->arguments.constFirst()).canonicalFilePath(),
                 QFileInfo(program).canonicalFilePath());
        QCOMPARE(run->folder, path(QStringLiteral("game")));
    }

    void programWithAnEqualSign()
    {
        const QString program = install(QStringLiteral("a=b/run"));
        const auto entry = entryOf("Exec=" + program.toUtf8());
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments, QStringList{program});
    }

    /// The folders of PATH that are relative count from this program.
    void relativeFolderInPath()
    {
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(m_folder->path()));
        QVERIFY(qputenv("PATH", "bin"));
        const auto entry = entryOf("Exec=app");
        const bool isStarted = entry && AppsProvider::launch(*entry);
        QVERIFY(QDir::setCurrent(before));
        QVERIFY(isStarted);
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(QFileInfo(run->arguments.constFirst()).canonicalFilePath(),
                 QFileInfo(path(QStringLiteral("bin/app"))).canonicalFilePath());
    }

    void missingProgramIsAReason()
    {
        QVERIFY(!install(QStringLiteral("bin/xterm")).isEmpty());
        QVERIFY(qputenv("TERMINAL", "xterm"));
        // No terminal finds a program at an absolute path that is not there.
        for (const char* keys : {"Exec=nowhere", "Exec=/nowhere/app", "Exec=/nowhere/app\nTerminal=true"}) {
            const auto entry = entryOf(keys);
            QVERIFY(entry);
            const auto done = AppsProvider::start(*entry);
            QVERIFY2(!done, keys);
            QVERIFY2(done.error().contains(QStringLiteral("The program is missing")), qPrintable(done.error()));
        }
        QVERIFY(hasNoRun());
    }

    void folderOfThisProgramWithNoPath()
    {
        const auto entry = entryOf("Exec=app");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->folder, QDir::currentPath());
    }

    /// A shell that another user started can be in a folder that it cannot
    /// enter again.
    void folderOfThisProgramThatNobodyEnters()
    {
        const auto entry = entryOf("Exec=app");
        QVERIFY(entry);
        const QString before = QDir::currentPath();
        const QString closed = path(QStringLiteral("closed"));
        QVERIFY(QDir().mkpath(closed + QLatin1String("/in")));
        QVERIFY(QDir::setCurrent(closed + QLatin1String("/in")));
        QVERIFY(QFile::setPermissions(closed, {}));
        const bool isStarted = AppsProvider::launch(*entry);
        QVERIFY(QFile::setPermissions(closed, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(QDir::setCurrent(before));
        QVERIFY(isStarted);
        QVERIFY(takeRun());
    }

    void missingFolderIsAReason()
    {
        const auto entry = entryOf("Exec=app\nPath=/nowhere/at/all");
        QVERIFY(entry);
        const auto done = AppsProvider::start(*entry);
        QVERIFY(!done);
        QVERIFY2(done.error().contains(QStringLiteral("/nowhere/at/all")), qPrintable(done.error()));
        QVERIFY(hasNoRun());
    }

    /// The terminal then needs no PATH for it.
    void terminalGetsTheAbsoluteProgram()
    {
        const QString terminal = install(QStringLiteral("bin/xterm"));
        QVERIFY(qputenv("TERMINAL", "xterm"));
        const auto entry = entryOf("Exec=app a \"b c\"\nTerminal=true");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments,
                 (QStringList{terminal, QStringLiteral("-e"), path(QStringLiteral("bin/app")), QStringLiteral("a"),
                              QStringLiteral("b c")}));
    }

    /// The terminal can have a PATH with more folders than this program.
    void terminalLooksForAMissingProgram()
    {
        QVERIFY(!install(QStringLiteral("bin/someterminal")).isEmpty());
        QVERIFY(qputenv("TERMINAL", "someterminal"));
        const auto entry = entryOf("Exec=onlythere a b\nTerminal=true");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(
            run->arguments.sliced(1),
            (QStringList{QStringLiteral("-e"), QStringLiteral("onlythere"), QStringLiteral("a"), QStringLiteral("b")}));

        // The terminal would read this name as an option of its own.
        const auto option = entryOf("Exec=--onlythere\nTerminal=true");
        QVERIFY(option);
        QVERIFY(!AppsProvider::launch(*option));
        QVERIFY(hasNoRun());
    }

    /// Some terminals give the word to a shell.
    void terminalExpandsTheProgram()
    {
        QVERIFY(!install(QStringLiteral("bin/someterminal")).isEmpty());
        QVERIFY(qputenv("TERMINAL", "someterminal"));
        for (const char* program :
             {"~/bin/tool", "$HOME/bin/tool", "/nowhere/run --menu", "cd /nowhere; ./run", "~/my tool"}) {
            const auto entry = entryOf("Exec=\"" + QByteArray(program) + "\"\nTerminal=true");
            QVERIFY(entry);
            QVERIFY(AppsProvider::launch(*entry));
            const auto run = takeRun();
            QVERIFY(run);
            QCOMPARE(run->arguments.sliced(1), (QStringList{QStringLiteral("-e"), QString::fromLatin1(program)}));
        }
    }

    /// Another terminal can give all words to a shell. A name such as "Don't
    /// Starve" would break the command, and one with "$(...)" would run.
    void terminalGetsOnlyPlainValues()
    {
        for (const char* name : {"someterminal", "xterm"}) {
            QVERIFY(!install(QLatin1String("bin/") + QLatin1String(name)).isEmpty());
        }
        const auto entry = entryOf("Exec=app %c --name=%c %i %k\nTerminal=true");
        QVERIFY(entry);
        QVERIFY(qputenv("TERMINAL", "someterminal"));
        QVERIFY(AppsProvider::launch(*entry));
        auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(
            run->arguments.sliced(1),
            (QStringList{QStringLiteral("-e"), QStringLiteral("app"), QStringLiteral("--name="), entry->filePath}));
        // This one starts exactly the words.
        const QStringList all{QStringLiteral("My \"best\" app"), QStringLiteral("--name=My \"best\" app"),
                              QStringLiteral("--icon"), QStringLiteral("an icon"), entry->filePath};
        QVERIFY(qputenv("TERMINAL", "xterm"));
        QVERIFY(AppsProvider::launch(*entry));
        run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.sliced(3), all);
        QVERIFY(qputenv("TERMINAL", "someterminal"));
        LaunchOptions options;
        options.terminalCommand = {QStringLiteral("someterminal")};
        QVERIFY(AppsProvider::start(*entry, options));
        run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.sliced(2), all);
        QVERIFY(!install(QStringLiteral("bin/xdg-terminal-exec")).isEmpty());
        QVERIFY(AppsProvider::launch(*entry));
        run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.sliced(2), all);
    }

    /// Another terminal can divide the command at the space of the folder.
    void terminalAndAFolderWithASpace()
    {
        const QString program = install(QStringLiteral("my game/run"));
        QVERIFY(!install(QStringLiteral("bin/someterminal")).isEmpty());
        QVERIFY(!install(QStringLiteral("bin/xterm")).isEmpty());
        QVERIFY(qputenv("PATH", (path(QStringLiteral("bin")) + u':' + path(QStringLiteral("my game"))).toUtf8()));
        const auto relative = entryOf("Exec=./run a\nTerminal=true\nPath=" + path(QStringLiteral("my game")).toUtf8(),
                                      QStringLiteral("a.desktop"));
        const auto name = entryOf("Exec=run a\nTerminal=true", QStringLiteral("b.desktop"));
        QVERIFY(relative && name);
        QVERIFY(qputenv("TERMINAL", "someterminal"));
        QVERIFY(AppsProvider::launch(*relative));
        auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.sliced(1),
                 (QStringList{QStringLiteral("-e"), QStringLiteral("./run"), QStringLiteral("a")}));
        QCOMPARE(run->folder, path(QStringLiteral("my game")));
        QVERIFY(AppsProvider::launch(*name));
        run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.sliced(1),
                 (QStringList{QStringLiteral("-e"), QStringLiteral("run"), QStringLiteral("a")}));
        // This one starts exactly the words.
        QVERIFY(qputenv("TERMINAL", "xterm"));
        QVERIFY(AppsProvider::launch(*name));
        run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.sliced(1), (QStringList{QStringLiteral("-e"), program, QStringLiteral("a")}));
    }

    /// With no PATH, the default folders of the system count. Only the terminal
    /// of the test starts, and it does not start the program.
    void noPathVariable()
    {
        const auto entry = entryOf("Exec=sh a\nTerminal=true");
        QVERIFY(entry);
        LaunchOptions options;
        options.terminalCommand = {path(QStringLiteral("bin/app"))};
        QVERIFY(qunsetenv("PATH"));
        QVERIFY(AppsProvider::start(*entry, options));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments.size(), 3);
        QVERIFY2(run->arguments[1].startsWith(u'/') && run->arguments[1].endsWith(QLatin1String("/sh")),
                 qPrintable(run->arguments[1]));
    }

    void terminalProgramOfTheDesktopIsFirst()
    {
        const QString terminal = install(QStringLiteral("bin/xdg-terminal-exec"));
        QVERIFY(!install(QStringLiteral("bin/xterm")).isEmpty());
        QVERIFY(qputenv("TERMINAL", "xterm"));
        const auto entry = entryOf("Exec=app a\nTerminal=true");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments, (QStringList{terminal, path(QStringLiteral("bin/app")), QStringLiteral("a")}));
    }

    void terminalOfTheHost()
    {
        const QString terminal = install(QStringLiteral("bin/hostterm"));
        QVERIFY(!install(QStringLiteral("bin/xdg-terminal-exec")).isEmpty());
        const auto entry = entryOf("Exec=app a\nTerminal=true");
        QVERIFY(entry);
        LaunchOptions options;
        options.terminalCommand = {QStringLiteral("hostterm"), QStringLiteral("run"), QStringLiteral("--")};
        QVERIFY(AppsProvider::start(*entry, options));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments,
                 (QStringList{terminal, QStringLiteral("run"), QStringLiteral("--"), path(QStringLiteral("bin/app")),
                              QStringLiteral("a")}));
    }

    void missingTerminalIsAReason()
    {
        const auto entry = entryOf("Exec=app\nTerminal=true");
        QVERIFY(entry);
        auto done = AppsProvider::start(*entry);
        QVERIFY(!done);
        QVERIFY2(done.error().contains(QStringLiteral("TERMINAL")), qPrintable(done.error()));
        QVERIFY(qputenv("TERMINAL", "nowhere-term"));
        done = AppsProvider::start(*entry);
        QVERIFY(!done);
        QVERIFY2(done.error().contains(QStringLiteral("nowhere-term")), qPrintable(done.error()));
        QVERIFY(hasNoRun());
    }

    void activationToken()
    {
        const auto entry = entryOf("Exec=app");
        QVERIFY(entry);
        LaunchOptions options;
        options.activationToken = QStringLiteral("a token");
        QVERIFY(AppsProvider::start(*entry, options));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->variables.value(QStringLiteral("XDG_ACTIVATION_TOKEN")), QStringLiteral("a token"));
        QCOMPARE(run->variables.value(QStringLiteral("DESKTOP_STARTUP_ID")), QStringLiteral("a token"));
    }

    /// The token that this program got, and the socket of its service manager.
    void variablesOfThisProgramStayHere()
    {
        for (const char* name : {"XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID", "NOTIFY_SOCKET", "OF_THE_SHELL"}) {
            QVERIFY(qputenv(name, "x"));
        }
        const auto entry = entryOf("Exec=app");
        QVERIFY(entry);
        LaunchOptions options;
        options.removedVariables = {QStringLiteral("OF_THE_SHELL")};
        const auto done = AppsProvider::start(*entry, options);
        QVERIFY(qunsetenv("OF_THE_SHELL"));
        QVERIFY(done);
        const auto run = takeRun();
        QVERIFY(run);
        QVERIFY(run->variables.contains(QStringLiteral("HOME")));
        for (const char* name : {"XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID", "NOTIFY_SOCKET", "OF_THE_SHELL"}) {
            QVERIFY2(!run->variables.contains(QString::fromLatin1(name)), name);
        }
    }

    void preparedAppStarts()
    {
        QVERIFY(qputenv("OF_THE_SHELL", "x"));
        const auto entry = entryOf("Exec=app a %c\nPath=" + path(QStringLiteral("home")).toUtf8());
        QVERIFY(entry);
        LaunchOptions options;
        options.activationToken = QStringLiteral("not this one");
        options.removedVariables = {QStringLiteral("OF_THE_SHELL")};
        const auto future = AppsProvider::prepare(*entry, options);
        QTRY_VERIFY(future.isFinished());
        QVERIFY(qunsetenv("OF_THE_SHELL"));
        const auto prepared = future.result();
        QVERIFY(prepared);
        QVERIFY(hasNoRun());

        QVERIFY(prepared->start(QStringLiteral("a token")));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(
            run->arguments,
            (QStringList{path(QStringLiteral("bin/app")), QStringLiteral("a"), QStringLiteral("My \"best\" app")}));
        QCOMPARE(run->folder, path(QStringLiteral("home")));
        QCOMPARE(run->variables.value(QStringLiteral("XDG_ACTIVATION_TOKEN")), QStringLiteral("a token"));
        QVERIFY(!run->variables.contains(QStringLiteral("OF_THE_SHELL")));
    }

    /// The thread reads no environment, because this program can change it.
    void prepareTakesTheEnvironmentOfTheCall()
    {
        QVERIFY(qputenv("OF_THE_CALL", "before"));
        const auto entry = entryOf("Exec=app");
        QVERIFY(entry);
        const auto future = AppsProvider::prepare(*entry);
        QVERIFY(qputenv("PATH", "/nowhere"));
        QVERIFY(qputenv("OF_THE_CALL", "after"));
        QTRY_VERIFY(future.isFinished());
        const auto prepared = future.result();
        QVERIFY(prepared);
        const auto started = prepared->start({});
        QVERIFY(qunsetenv("OF_THE_CALL"));
        QVERIFY(started);
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->variables.value(QStringLiteral("OF_THE_CALL")), QStringLiteral("before"));
    }

    /// The look-up in so many folders takes much longer than the call.
    void prepareDoesNotWaitForTheFiles()
    {
        QVERIFY(qputenv("PATH", QByteArray("/nowhere/at/all:").repeated(500000)));
        const auto entry = entryOf("Exec=nowhere");
        QVERIFY(entry);
        const auto future = AppsProvider::prepare(*entry);
        const bool isOver = future.isFinished();
        QVERIFY(qputenv("PATH", path(QStringLiteral("bin")).toUtf8()));
        QVERIFY(!isOver);
        QTRY_VERIFY_WITH_TIMEOUT(future.isFinished(), 60000);
        QVERIFY(!future.result());
    }

    void prepareTellsTheReason_data()
    {
        QTest::addColumn<QByteArray>("lines");
        QTest::addColumn<StartError>("error");
        QTest::addColumn<QString>("reason");
        QTest::newRow("program") << QByteArray("Exec=nowhere") << StartError::ProgramMissing
                                 << QStringLiteral("The program is missing");
        QTest::newRow("terminal") << QByteArray("Exec=app\nTerminal=true") << StartError::NoTerminal
                                  << QStringLiteral("there is no xdg-terminal-exec and no $TERMINAL");
        QTest::newRow("folder") << QByteArray("Exec=app\nPath=/nowhere/at/all") << StartError::WorkingFolderMissing
                                << QStringLiteral("/nowhere/at/all");
        QTest::newRow("program in the folder") << QByteArray("Exec=./app\nPath=/nowhere/at/all")
                                               << StartError::WorkingFolderMissing << QStringLiteral("/nowhere/at/all");
        QTest::newRow("command") << QByteArray("Exec=%U") << StartError::OtherError << QString();
    }
    void prepareTellsTheReason()
    {
        QFETCH(QByteArray, lines);
        QFETCH(StartError, error);
        QFETCH(QString, reason);
        const auto entry = entryOf(lines);
        QVERIFY(entry);
        const auto future = AppsProvider::prepare(*entry);
        QTRY_VERIFY(future.isFinished());
        QVERIFY(!future.result());
        const StartFailure failure = future.result().error();
        QCOMPARE(failure.error, error);
        QVERIFY(!failure.reason.isEmpty());
        QVERIFY2(failure.reason.contains(reason), qPrintable(failure.reason));
    }

    /// A start can come long after the look-up.
    void preparedAppThatIsGone()
    {
        const QString program = install(QStringLiteral("bin/gone"));
        const auto entry = entryOf("Exec=gone");
        QVERIFY(entry);
        const auto future = AppsProvider::prepare(*entry);
        QTRY_VERIFY(future.isFinished());
        const auto prepared = future.result();
        QVERIFY(prepared);
        QVERIFY(QFile::remove(program));
        const auto started = prepared->start({});
        QVERIFY(!started);
        QVERIFY2(started.error().contains(program), qPrintable(started.error()));

        const QString folder = path(QStringLiteral("folder"));
        QVERIFY(QDir().mkpath(folder));
        const auto other = entryOf("Exec=app\nPath=" + folder.toUtf8());
        QVERIFY(other);
        const auto second = AppsProvider::prepare(*other);
        QTRY_VERIFY(second.isFinished());
        QVERIFY(second.result());
        QVERIFY(QDir().rmdir(folder));
        QVERIFY(!second.result()->start({}));
        QVERIFY(hasNoRun());
    }

    void preparedStartIsAValue()
    {
        const auto entry = entryOf("Exec=app");
        QVERIFY(entry);
        const auto future = AppsProvider::prepare(*entry);
        QTRY_VERIFY(future.isFinished());
        QVERIFY(future.result());
        PreparedStart first = *future.result();
        const PreparedStart second = std::move(first);
        QVERIFY(second.start({}));
        QVERIFY(takeRun());
        QVERIFY(first.start({})); // a move leaves it as it was
        QVERIFY(takeRun());
    }

    void hostCanTakeTheStart()
    {
        QVERIFY(entryOf("Exec=app"));
        AppsProvider provider({path(QStringLiteral("applications"))}, QString(), {});
        QStringList started;
        provider.setLaunchCallback([&started](const DesktopEntry& entry) {
            started.append(entry.id);
            return true;
        });
        provider.setQuery(QStringLiteral("best"));
        QVERIFY(provider.activate(QStringLiteral("org.example.App"), ILauncherProvider::Activation::Primary));
        QCOMPARE(started, QStringList{QStringLiteral("org.example.App")});
        QVERIFY(hasNoRun());
        provider.setLaunchCallback({});
        QVERIFY(provider.activate(QStringLiteral("org.example.App"), ILauncherProvider::Activation::Primary));
        QVERIFY(takeRun());
    }

    /// A host can change the list and the callback in the call.
    void callbackThatChangesTheProvider()
    {
        QVERIFY(entryOf("Exec=app"));
        AppsProvider provider({path(QStringLiteral("applications"))}, QString(), {});
        QString started;
        const QString marker = QStringLiteral("a text that is long enough for the heap");
        provider.setLaunchCallback([&, marker](const DesktopEntry& entry) {
            provider.setLaunchCallback({});
            QFile::remove(entry.filePath);
            provider.rescan();
            started = entry.id + marker;
            return true;
        });
        provider.setQuery(QStringLiteral("best"));
        QVERIFY(provider.activate(QStringLiteral("org.example.App"), ILauncherProvider::Activation::Primary));
        QCOMPARE(started, QString(QLatin1String("org.example.App") + marker));
        QVERIFY(provider.entries().isEmpty());
    }

    void appWithOnlyADBusName()
    {
        if (!m_hasBus) {
            QSKIP("needs the private bus of dbus-run-session");
        }
        QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("app"));
        BusApp app;
        QVERIFY(bus.registerObject(QStringLiteral("/org/example/Bus_App"), &app, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService(QStringLiteral("org.example.Bus-App")));

        const auto entry = entryOf("DBusActivatable=true", QStringLiteral("org.example.Bus-App.desktop"));
        QVERIFY(entry);
        LaunchOptions options;
        options.activationToken = QStringLiteral("a token");
        QVERIFY(AppsProvider::start(*entry, options));
        QTRY_COMPARE(app.calls.size(), 1);
        QCOMPARE(app.calls.constFirst().value(QStringLiteral("activation-token")).toString(),
                 QStringLiteral("a token"));
        QCOMPARE(app.calls.constFirst().value(QStringLiteral("desktop-startup-id")).toString(),
                 QStringLiteral("a token"));

        QVERIFY(AppsProvider::launch(*entry));
        QTRY_COMPARE(app.calls.size(), 2);
        QVERIFY(app.calls.constLast().isEmpty());

        // There is no file to look up.
        const auto future = AppsProvider::prepare(*entry);
        QVERIFY(future.isFinished());
        const auto prepared = future.result();
        QVERIFY(prepared);
        QCOMPARE(app.calls.size(), 2);
        QVERIFY(prepared->start(QStringLiteral("a token")));
        QTRY_COMPARE(app.calls.size(), 3);
        QCOMPARE(app.calls.constLast().value(QStringLiteral("activation-token")).toString(), QStringLiteral("a token"));
        bus.unregisterService(QStringLiteral("org.example.Bus-App"));
        QDBusConnection::disconnectFromBus(QStringLiteral("app"));
    }

    /// An app with both starts with its command, as before.
    void commandIsFirst()
    {
        const auto entry = entryOf("Exec=app a\nDBusActivatable=true");
        QVERIFY(entry);
        QVERIFY(AppsProvider::launch(*entry));
        QVERIFY(takeRun());
    }

    void prepareOfAnAppWithNoCommandAndNoName()
    {
        DesktopEntry entry;
        entry.filePath = path(QStringLiteral("app.desktop"));
        entry.dbusActivatable = true;
        const auto future = AppsProvider::prepare(entry);
        QTRY_VERIFY(future.isFinished());
        QVERIFY(!future.result());
    }

    /// The launcher does not list an app that nothing can start.
    void appWithNoCommandAndNoNameIsNotListed()
    {
        QVERIFY(entryOf("DBusActivatable=true", QStringLiteral("org.example.App.desktop")));
        for (const char* name : {"app", "org..app", ".org.app", "org.app.", "org.7zip", "org.a b", "org.a\u00E9"}) {
            QVERIFY2(!entryOf("DBusActivatable=true", QString::fromUtf8(name) + QLatin1String(".desktop")), name);
        }
    }

    void typedCommandInATerminal()
    {
        const QString terminal = install(QStringLiteral("bin/xterm"));
        QVERIFY(qputenv("TERMINAL", "xterm"));
        QVERIFY(qputenv("XDG_ACTIVATION_TOKEN", "used"));
        CommandProvider provider;
        provider.setQuery(QStringLiteral("app \"a b\" | app"));
        QVERIFY(provider.activate(QStringLiteral("run"), ILauncherProvider::Activation::Alternate));
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments,
                 (QStringList{terminal, QStringLiteral("-e"), QStringLiteral("/bin/sh"), QStringLiteral("-c"),
                              QStringLiteral("app \"a b\" | app")}));
        QCOMPARE(run->folder, path(QStringLiteral("home")));
        QVERIFY(!run->variables.contains(QStringLiteral("XDG_ACTIVATION_TOKEN")));
    }

    void typedCommandInTheTerminalOfTheHost()
    {
        const QString terminal = install(QStringLiteral("bin/hostterm"));
        QVERIFY(qputenv("OF_THE_SHELL", "x"));
        CommandProvider provider;
        provider.setTerminalCommand({QStringLiteral("hostterm"), QStringLiteral("--")});
        provider.setRemovedVariables({QStringLiteral("OF_THE_SHELL")});
        provider.setQuery(QStringLiteral("app"));
        const bool isStarted = provider.activate(QStringLiteral("run"), ILauncherProvider::Activation::Alternate);
        QVERIFY(qunsetenv("OF_THE_SHELL"));
        QVERIFY(isStarted);
        const auto run = takeRun();
        QVERIFY(run);
        QCOMPARE(run->arguments,
                 (QStringList{terminal, QStringLiteral("--"), QStringLiteral("/bin/sh"), QStringLiteral("-c"),
                              QStringLiteral("app")}));
        QVERIFY(!run->variables.contains(QStringLiteral("OF_THE_SHELL")));
    }

private:
    bool m_hasBus = true;
};

QTEST_GUILESS_MAIN(AppLaunchTest)
#include "test_applaunch.moc"
