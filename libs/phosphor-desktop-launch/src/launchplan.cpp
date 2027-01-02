// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorDesktopLaunch/LaunchPlan.h>

#include <PhosphorDesktopLaunch/ExecLine.h>
#include <PhosphorDesktopLaunch/ValueText.h>

#include <QFile>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorDesktopLaunch {

namespace {

using Error = LaunchError;

std::unexpected<LaunchProblem> problem(Error error, const QString& reason)
{
    return std::unexpected(LaunchProblem{.error = error, .reason = reason});
}

bool mayExecute(const QString& path, mode_t type)
{
    const QByteArray name = QFile::encodeName(path);
    struct stat info{};
    return ::stat(name.constData(), &info) == 0 && (info.st_mode & S_IFMT) == type
        && ::faccessat(AT_FDCWD, name.constData(), X_OK, AT_EACCESS) == 0;
}

/// True for the terminals that start the words behind `-e` as they are.
bool isExact(const QString& terminal)
{
    constexpr std::array<QLatin1StringView, 6> exact{QLatin1StringView("alacritty"), QLatin1StringView("foot"),
                                                     QLatin1StringView("kitty"),     QLatin1StringView("st"),
                                                     QLatin1StringView("urxvt"),     QLatin1StringView("xterm")};
    return std::ranges::contains(exact, terminal.sliced(terminal.lastIndexOf(u'/') + 1));
}

/// True when the terminal of `$TERMINAL` starts exactly this command after `-e`.
///
/// The terminals of `isExact()` start the words that follow, when there is more
/// than one. Another one can divide them again, replace a "$NAME" in them, or
/// give them to a shell. xterm also gives one word to a shell when its start
/// fails. So one word must have only characters with no meaning for any of them,
/// and it then works in each terminal.
bool startsTheCommand(const QString& terminal, const QStringList& command)
{
    if (command.size() > 1) {
        return isExact(terminal);
    }
    return isPlainWord(command.constFirst());
}

/// The absolute path for `path`, or an empty one when there is no base for it.
QString absolutePath(const QString& path, const QString& base)
{
    if (path.startsWith(u'/')) {
        return path;
    }
    return base.startsWith(u'/') ? QString(base + u'/' + path) : QString();
}

/// The folders of the system for a program with no `PATH`. With no list, Qt
/// would read the environment, which another thread can change.
QStringList defaultFolders()
{
    QByteArray text(qsizetype(::confstr(_CS_PATH, nullptr, 0)), '\0');
    ::confstr(_CS_PATH, text.data(), std::size_t(text.size()));
    return QFile::decodeName(text.constData()).split(u':', Qt::SkipEmptyParts);
}

/// True when a terminal can start a program that this program does not find.
/// It can have another `PATH`, and some give the word to a shell, which can
/// read a whole command in it. It reads a name with a "-" at the start as an
/// option of its own.
bool canTerminalFind(const QString& name)
{
    return !name.isEmpty() && !name.startsWith(u'-') && (!name.contains(u'/') || !isPlainWord(name));
}

/// Finds the programs of one app.
class Lookup
{
public:
    /// `base` is the folder for a relative path of a program.
    Lookup(const LaunchContext& context, const QString& base, Origin origin)
        : m_context(context)
        , m_base(base)
        , m_isInstalled(origin == Origin::Installed)
    {
    }

    [[nodiscard]] QString find(const QString& name) const
    {
        if (!m_isInstalled) {
            return findProgram(name, m_context.variables);
        }
        if (!name.contains(u'/') && !m_context.variables.contains(QStringLiteral("PATH"))) {
            return QStandardPaths::findExecutable(name, defaultFolders());
        }
        return findProgram(name.contains(u'/') ? absolutePath(name, m_base) : name, m_context.variables,
                           m_context.home);
    }

    /// Puts the program of the terminal in front of the command. `name` is the
    /// program as the app names it.
    [[nodiscard]] std::expected<void, LaunchProblem> wrapInTerminal(QStringList& command, const QString& name) const
    {
        if (!m_context.terminalCommand.isEmpty()) {
            QStringList start = m_context.terminalCommand;
            const QString program = find(start.constFirst());
            if (program.isEmpty()) {
                return problem(
                    Error::NoTerminal,
                    QStringLiteral("The program of terminalCommand is missing: %1").arg(shortText(start.constFirst())));
            }
            start.first() = program;
            command = start + command;
            return {};
        }
        if (const QString program = find(QStringLiteral("xdg-terminal-exec")); !program.isEmpty()) {
            // The command starts with no "-", so no part of it is an option of
            // this program.
            command.prepend(program);
            return {};
        }
        const QString terminal = m_context.variables.value(QStringLiteral("TERMINAL"));
        if (terminal.isEmpty()) {
            return problem(
                Error::NoTerminal,
                QStringLiteral("The app wants a terminal, and there is no xdg-terminal-exec and no $TERMINAL"));
        }
        const QString program = find(terminal);
        if (program.isEmpty()) {
            return problem(Error::NoTerminal,
                           QStringLiteral("The terminal of $TERMINAL is missing: %1").arg(shortText(terminal)));
        }
        if (!m_isInstalled && !startsTheCommand(program, command)) {
            return problem(Error::NoTerminal,
                           QStringLiteral("The terminal of $TERMINAL can divide the command again: %1. Install "
                                          "xdg-terminal-exec to start this app")
                               .arg(shortText(terminal)));
        }
        if (m_isInstalled && !isExact(program)) {
            // The terminal can divide the path at a space of its folders, or
            // give the words to a shell that has the name as a command.
            command.first() = name;
        }
        command = QStringList{program, QStringLiteral("-e")} + command;
        return {};
    }

private:
    const LaunchContext& m_context;
    QString m_base;
    bool m_isInstalled;
};

} // namespace

QString findProgram(const QString& name, const QProcessEnvironment& variables, const QString& base)
{
    if (name.startsWith(u'/')) {
        return mayExecute(name, S_IFREG) ? name : QString();
    }
    if (name.isEmpty() || name.contains(u'/')) {
        return {};
    }
    const QStringList folders = variables.value(QStringLiteral("PATH")).split(u':', Qt::SkipEmptyParts);
    for (const QString& entry : folders) {
        // A relative folder depends on where this program runs.
        const QString folder = absolutePath(entry, base);
        const QString path = folder + u'/' + name;
        if (!folder.isEmpty() && mayExecute(path, S_IFREG)) {
            return path;
        }
    }
    return {};
}

bool startsEachWord(const LaunchContext& context)
{
    return !context.terminalCommand.isEmpty()
        || !Lookup(context, context.home, Origin::Installed).find(QStringLiteral("xdg-terminal-exec")).isEmpty()
        || isExact(context.variables.value(QStringLiteral("TERMINAL")));
}

std::expected<LaunchPlan, LaunchProblem> makePlan(const AppStart& app, const LaunchContext& context)
{
    const bool isInstalled = app.origin == Origin::Installed;
    LaunchPlan plan{.command = app.command, .workingFolder = {}};
    if (!app.workingFolder.isEmpty()) {
        plan.workingFolder = absolutePath(app.workingFolder, isInstalled ? context.home : QString());
    } else if (!isInstalled) {
        plan.workingFolder = context.home;
    }
    const Lookup lookup(context, app.workingFolder.isEmpty() ? context.home : plan.workingFolder, app.origin);
    const QString name = plan.command.isEmpty() ? QString() : plan.command.constFirst();
    const bool hasNoFolder =
        !app.workingFolder.isEmpty() && (plan.workingFolder.isEmpty() || !mayExecute(plan.workingFolder, S_IFDIR));
    const auto noFolder = [&app] {
        return problem(Error::WorkingFolderMissing,
                       QStringLiteral("The working folder is not absolute, is missing or cannot be used: %1")
                           .arg(shortText(app.workingFolder)));
    };
    // The path of this program counts from the folder, so the folder is what is missing.
    if (isInstalled && hasNoFolder && name.contains(u'/') && !name.startsWith(u'/')) {
        return noFolder();
    }
    if (const QString program = lookup.find(name); !program.isEmpty()) {
        plan.command.first() = program;
    } else if (!isInstalled || !app.isInTerminal || !canTerminalFind(name)) {
        return problem(Error::ProgramMissing, QStringLiteral("The program is missing: %1").arg(shortText(name)));
    }
    if (app.isInTerminal) {
        if (auto wrapped = lookup.wrapInTerminal(plan.command, name); !wrapped) {
            return std::unexpected(std::move(wrapped.error()));
        }
    }
    if (hasNoFolder) {
        return noFolder();
    }
    return plan;
}

std::expected<void, LaunchProblem> startPlan(const LaunchPlan& plan, const QString& activationToken,
                                             const LaunchContext& context)
{
    QProcessEnvironment environment = context.variables;
    for (const QString& name : {QStringLiteral("XDG_ACTIVATION_TOKEN"), QStringLiteral("DESKTOP_STARTUP_ID")}) {
        // One that this program got for its own start is used up.
        if (activationToken.isEmpty()) {
            environment.remove(name);
        } else {
            environment.insert(name, activationToken);
        }
    }
    // They are for this program alone. With them, an app could talk to the
    // service manager in its name.
    for (const char* name : {"WAYLAND_SOCKET", "NOTIFY_SOCKET", "LISTEN_FDS", "LISTEN_PID", "LISTEN_FDNAMES",
                             "WATCHDOG_USEC", "WATCHDOG_PID"}) {
        environment.remove(QString::fromLatin1(name));
    }
    for (const QString& name : context.removedVariables) {
        environment.remove(name);
    }
    QProcess process;
    process.setProgram(plan.command.constFirst());
    process.setArguments(plan.command.sliced(1));
    process.setWorkingDirectory(plan.workingFolder);
    process.setProcessEnvironment(environment);
    process.setStandardInputFile(QProcess::nullDevice());
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors
                                     | QProcess::UnixProcessFlag::ResetSignalHandlers);
    if (!process.startDetached()) {
        return problem(Error::StartFailed,
                       QStringLiteral("Cannot start %1: %2").arg(plan.command.constFirst(), process.errorString()));
    }
    return {};
}

} // namespace PhosphorDesktopLaunch
