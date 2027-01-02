// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "launchhelpers_p.h"

#include <PhosphorDesktopLaunch/ExecLine.h>

#include <QDir>
#include <QLoggingCategory>

namespace {
Q_LOGGING_CATEGORY(lcLaunch, "phosphor.launcher.launch")
} // namespace

namespace PhosphorShellLauncher::Private {

using namespace PhosphorDesktopLaunch;

LaunchContext launchContext(const LaunchOptions& options)
{
    return {.variables = QProcessEnvironment::systemEnvironment(),
            .home = QDir::currentPath(),
            .terminalCommand = options.terminalCommand,
            .removedVariables = options.removedVariables};
}

static StartError errorOf(LaunchError error)
{
    switch (error) {
    case LaunchError::ProgramMissing:
        return StartError::ProgramMissing;
    case LaunchError::NoTerminal:
        return StartError::NoTerminal;
    case LaunchError::WorkingFolderMissing:
        return StartError::WorkingFolderMissing;
    case LaunchError::StartFailed:
        break;
    }
    return StartError::OtherError;
}

std::expected<LaunchPlan, StartFailure> planFor(const DesktopEntry& entry, const LaunchContext& context)
{
    const auto command = readExec(entry.exec,
                                  {.name = entry.name,
                                   .icon = entry.icon,
                                   .location = entry.filePath,
                                   .documents = {},
                                   .hasOnlyPlainValues = entry.terminal && !startsEachWord(context)});
    if (!command) {
        return std::unexpected(StartFailure{.reason = command.error()});
    }
    if (!command->fault.isEmpty()) {
        qCWarning(lcLaunch) << entry.filePath << "breaks the Desktop Entry Specification:" << command->fault;
    }
    auto plan = makePlan({.command = command->arguments,
                          .workingFolder = entry.path,
                          .isInTerminal = entry.terminal,
                          .origin = Origin::Installed},
                         context);
    if (!plan) {
        return std::unexpected(StartFailure{.error = errorOf(plan.error().error), .reason = plan.error().reason});
    }
    return *plan;
}

} // namespace PhosphorShellLauncher::Private
