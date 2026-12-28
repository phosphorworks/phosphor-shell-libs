// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "desktopfile.h"

#include <PhosphorServiceFiles/AppLinks.h>

#include <QByteArray>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include <expected>

namespace PhosphorServiceFiles {

struct AppLinkProblem
{
    AppLinks::Error error = AppLinks::Error::OtherError;
    QString reason;
    FileNameError nameError = FileNameError::Empty;
    FolderState folderState = FolderState::Ready;
};

/// What a start takes from the program that calls the library. That program
/// reads it in its own thread, because it can change its environment.
struct LaunchContext
{
    QProcessEnvironment variables;
    QString home;
    /// `AppLinks::terminalCommand` and `AppLinks::removedVariables`.
    QStringList terminalCommand;
    QStringList removedVariables;
};

/// All that a start needs.
struct LaunchPlan
{
    /// The absolute path of the program first.
    QStringList command;
    QString workingFolder;
};

/// The program for a name of a command. A name is looked up in the absolute
/// folders of `PATH`. Empty when there is no file that the user may execute.
[[nodiscard]] QString findProgram(const QString& name, const QProcessEnvironment& variables);

/// Makes the plan for the app, or for its action when `action` is not empty.
/// `location` is the path or the URL of the file, for `%k`.
[[nodiscard]] std::expected<LaunchPlan, AppLinkProblem> makePlan(const AppFile& file, const QString& action,
                                                                 const QString& location, const LaunchContext& context);

/// Starts the program, with no shell. It does not stay a child of this
/// program, and it gets no open file of it but the standard ones.
[[nodiscard]] std::expected<void, AppLinkProblem> startPlan(const LaunchPlan& plan, const QString& activationToken,
                                                            const LaunchContext& context);

} // namespace PhosphorServiceFiles
