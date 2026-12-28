// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "launchplan.h"

#include "execline.h"
#include "nametext.h"

#include <QDir>
#include <QFile>
#include <QProcess>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

using Error = AppLinks::Error;

std::unexpected<AppLinkProblem> problem(Error error, const QString& reason)
{
    return std::unexpected(AppLinkProblem{.error = error, .reason = reason});
}

bool mayExecute(const QString& path, mode_t type)
{
    const QByteArray name = QFile::encodeName(path);
    struct stat info{};
    return ::stat(name.constData(), &info) == 0 && (info.st_mode & S_IFMT) == type
        && ::faccessat(AT_FDCWD, name.constData(), X_OK, AT_EACCESS) == 0;
}

/// A value that is one text. A text cannot hold bytes that are not UTF-8, and
/// the system cuts a path at a NUL character.
std::optional<QString> plainValue(const QByteArray& value)
{
    const QByteArray bytes = unescapedValue(value);
    if (!bytes.isValidUtf8() || bytes.contains('\0')) {
        return std::nullopt;
    }
    return decodeUtf8(bytes);
}

/// True when the terminal of `$TERMINAL` starts exactly this command after `-e`.
///
/// The terminals of the list start the words that follow, when there is more
/// than one. Another one can divide them again, replace a "$NAME" in them, or
/// give them to a shell. xterm also gives one word to a shell when its start
/// fails. So one word must have only characters with no meaning for any of them,
/// and it then works in each terminal.
bool startsTheCommand(const QString& terminal, const QStringList& command)
{
    if (command.size() > 1) {
        constexpr std::array<QLatin1StringView, 6> exact{QLatin1StringView("alacritty"), QLatin1StringView("foot"),
                                                         QLatin1StringView("kitty"),     QLatin1StringView("st"),
                                                         QLatin1StringView("urxvt"),     QLatin1StringView("xterm")};
        return std::ranges::contains(exact, terminal.sliced(terminal.lastIndexOf(u'/') + 1));
    }
    return std::ranges::all_of(command.constFirst(), [](QChar c) {
        return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9')
            || QStringView(u"_+:,./-").contains(c);
    });
}

/// Puts the program of the terminal in front of the command.
std::expected<void, AppLinkProblem> wrapInTerminal(QStringList& command, const LaunchContext& context)
{
    const QProcessEnvironment& variables = context.variables;
    if (!context.terminalCommand.isEmpty()) {
        QStringList start = context.terminalCommand;
        const QString program = findProgram(start.constFirst(), variables);
        if (program.isEmpty()) {
            return problem(
                Error::NoTerminal,
                QStringLiteral("The program of terminalCommand is missing: %1").arg(shortText(start.constFirst())));
        }
        start.first() = program;
        command = start + command;
        return {};
    }
    if (const QString program = findProgram(QStringLiteral("xdg-terminal-exec"), variables); !program.isEmpty()) {
        // The command starts with an absolute path, so no part of it is an
        // option of this program.
        command.prepend(program);
        return {};
    }
    const QString name = variables.value(QStringLiteral("TERMINAL"));
    if (name.isEmpty()) {
        return problem(Error::NoTerminal,
                       QStringLiteral("The app wants a terminal, and there is no xdg-terminal-exec and no $TERMINAL"));
    }
    const QString program = findProgram(name, variables);
    if (program.isEmpty()) {
        return problem(Error::NoTerminal,
                       QStringLiteral("The terminal of $TERMINAL is missing: %1").arg(shortText(name)));
    }
    if (!startsTheCommand(program, command)) {
        return problem(Error::NoTerminal,
                       QStringLiteral("The terminal of $TERMINAL can divide the command again: %1. Install "
                                      "xdg-terminal-exec to start this app")
                           .arg(shortText(name)));
    }
    command = QStringList{program, QStringLiteral("-e")} + command;
    return {};
}

} // namespace

QString findProgram(const QString& name, const QProcessEnvironment& variables)
{
    if (name.startsWith(u'/')) {
        return mayExecute(name, S_IFREG) ? name : QString();
    }
    if (name.isEmpty() || name.contains(u'/')) {
        return {};
    }
    const QStringList folders = variables.value(QStringLiteral("PATH")).split(u':', Qt::SkipEmptyParts);
    for (const QString& folder : folders) {
        // A relative folder depends on where this program runs.
        const QString path = folder + u'/' + name;
        if (folder.startsWith(u'/') && mayExecute(path, S_IFREG)) {
            return path;
        }
    }
    return {};
}

std::expected<LaunchPlan, AppLinkProblem> makePlan(const AppFile& file, const QString& action, const QString& location,
                                                   const LaunchContext& context)
{
    QByteArray exec = file.exec;
    // An action has a name and an icon of its own, but `%c` and `%i` stand for
    // those of the app.
    if (!action.isEmpty()) {
        const auto found = std::ranges::find(file.actions, action, &AppAction::id);
        if (found == file.actions.cend()) {
            return problem(Error::UnknownAction, QStringLiteral("The app has no action \"%1\"").arg(shortText(action)));
        }
        exec = found->exec;
    }
    if (exec.isEmpty()) {
        return problem(Error::InvalidCommand,
                       file.isDBusActivatable
                           ? QStringLiteral("The app has no command, and this library does not start it over D-Bus")
                           : QStringLiteral("The app has no command"));
    }
    if (!file.tryExec.isEmpty()) {
        const auto name = plainValue(file.tryExec);
        if (!name || findProgram(*name, context.variables).isEmpty()) {
            return problem(Error::ProgramMissing,
                           QStringLiteral("The program of TryExec is missing: %1")
                               .arg(shortText(name.value_or(QString::fromUtf8(file.tryExec)))));
        }
    }

    const auto commands =
        parseExec(exec, {.name = file.name, .icon = file.icon, .location = location, .documents = {}});
    if (!commands) {
        return problem(Error::InvalidCommand, commands.error());
    }
    LaunchPlan plan{.command = commands->constFirst(), .workingFolder = context.home};
    const QString program = findProgram(plan.command.constFirst(), context.variables);
    if (program.isEmpty()) {
        return problem(Error::ProgramMissing,
                       QStringLiteral("The program is missing: %1").arg(shortText(plan.command.constFirst())));
    }
    plan.command.first() = program;
    if (file.isInTerminal) {
        if (auto wrapped = wrapInTerminal(plan.command, context); !wrapped) {
            return std::unexpected(std::move(wrapped.error()));
        }
    }
    if (!file.path.isEmpty()) {
        const auto folder = plainValue(file.path);
        if (!folder || !folder->startsWith(u'/') || !mayExecute(*folder, S_IFDIR)) {
            return problem(Error::WorkingFolderMissing,
                           QStringLiteral("The working folder is not absolute, is missing or cannot be used: %1")
                               .arg(shortText(folder.value_or(QString::fromUtf8(file.path)))));
        }
        plan.workingFolder = *folder;
    }
    return plan;
}

std::expected<void, AppLinkProblem> startPlan(const LaunchPlan& plan, const QString& activationToken,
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

} // namespace PhosphorServiceFiles
