// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "launchplan.h"

#include "nametext.h"

#include <PhosphorDesktopLaunch/ExecLine.h>

#include <algorithm>
#include <optional>
#include <utility>

namespace PhosphorServiceFiles {

namespace {

using Error = AppLinks::Error;
using PhosphorDesktopLaunch::findProgram;
using PhosphorDesktopLaunch::readExecValue;

std::unexpected<AppLinkProblem> problem(Error error, const QString& reason)
{
    return std::unexpected(AppLinkProblem{.error = error, .reason = reason});
}

AppLinkProblem linkProblem(PhosphorDesktopLaunch::LaunchProblem problem)
{
    using PhosphorDesktopLaunch::LaunchError;
    const auto errorOf = [&problem] {
        switch (problem.error) {
        case LaunchError::ProgramMissing:
            return Error::ProgramMissing;
        case LaunchError::NoTerminal:
            return Error::NoTerminal;
        case LaunchError::WorkingFolderMissing:
            return Error::WorkingFolderMissing;
        case LaunchError::StartFailed:
            return Error::StartFailed;
        }
        return Error::OtherError;
    };
    return {.error = errorOf(), .reason = std::move(problem.reason)};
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

} // namespace

std::expected<AppPlan, AppLinkProblem> makePlan(const AppFile& file, const QString& action, const QString& location,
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

    const auto command =
        readExecValue(exec, {.name = file.name, .icon = file.icon, .location = location, .documents = {}});
    if (!command) {
        return problem(Error::InvalidCommand, command.error());
    }
    std::optional<QString> folder = QString();
    if (!file.path.isEmpty()) {
        folder = plainValue(file.path);
        if (!folder || folder->isEmpty()) {
            return problem(
                Error::WorkingFolderMissing,
                QStringLiteral("The working folder is no text: %1").arg(shortText(QString::fromUtf8(file.path))));
        }
    }
    auto plan = PhosphorDesktopLaunch::makePlan({.command = command->arguments,
                                                 .workingFolder = *folder,
                                                 .isInTerminal = file.isInTerminal,
                                                 .origin = PhosphorDesktopLaunch::Origin::AnyFile},
                                                context);
    if (!plan) {
        return std::unexpected(linkProblem(std::move(plan.error())));
    }
    return AppPlan{.start = std::move(*plan), .hasFaultyLine = !command->fault.isEmpty()};
}

std::expected<void, AppLinkProblem> startApp(const LaunchPlan& plan, const QString& activationToken,
                                             const LaunchContext& context)
{
    auto started = PhosphorDesktopLaunch::startPlan(plan, activationToken, context);
    if (!started) {
        return std::unexpected(linkProblem(std::move(started.error())));
    }
    return {};
}

} // namespace PhosphorServiceFiles
