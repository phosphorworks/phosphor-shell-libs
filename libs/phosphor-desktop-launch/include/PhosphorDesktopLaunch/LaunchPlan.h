// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include <expected>

namespace PhosphorDesktopLaunch {

enum class LaunchError : quint8 {
    /// The program of the app is not installed.
    ProgramMissing,
    /// The app runs in a terminal, and none is set up that can start it. Another
    /// terminal can be installed.
    NoTerminal,
    WorkingFolderMissing,
    /// The system did not start the program.
    StartFailed,
};

struct LaunchProblem
{
    LaunchError error = LaunchError::StartFailed;
    /// English, for a log.
    QString reason;
};

/// What a start takes from the program that calls the library. That program
/// reads it in its own thread, because it can change its environment.
struct LaunchContext
{
    QProcessEnvironment variables;
    /// The folder for an app link that names none, and the base of the relative
    /// paths of an installed app.
    QString home;
    /// The terminal of the caller. The command of the app follows it.
    QStringList terminalCommand;
    /// Variables that the app does not get.
    QStringList removedVariables;
};

/// Who answers for the command.
enum class Origin : quint8 {
    /// A file that can come from anywhere. The plan has exactly the command
    /// that the user allows, or there is no plan.
    AnyFile,
    /// An installed app, or a line that the user typed. An app that names no
    /// folder starts in the one of this program. A relative path of the program
    /// counts from the working folder, and a relative working folder or a
    /// relative folder in `PATH` counts from `LaunchContext::home`. With no
    /// `PATH`, the default folders of the system count. Each terminal of
    /// `$TERMINAL` is good. One that can divide the words gets the program as the
    /// line names it. A terminal also gets the name of a program that this
    /// program does not find, because it can have another `PATH` or a shell.
    Installed,
};

/// One app before its programs and folders are looked up.
struct AppStart
{
    /// The program first.
    QStringList command;
    /// Empty when the app names none.
    QString workingFolder;
    bool isInTerminal = false;
    Origin origin = Origin::AnyFile;
};

/// All that a start needs.
struct LaunchPlan
{
    /// The absolute path of the program first.
    QStringList command;
    /// Empty: the folder of this program.
    QString workingFolder;
};

/// The program for a name of a command. A name is looked up in the absolute
/// folders of `PATH`. A relative folder there counts only when `base` is an
/// absolute folder. Empty when there is no file that the user may execute.
[[nodiscard]] QString findProgram(const QString& name, const QProcessEnvironment& variables, const QString& base = {});

/// True when the terminal of an installed app starts each word of the command
/// as it is. Another one can divide the words or give them to a shell.
[[nodiscard]] bool startsEachWord(const LaunchContext& context);

/// Looks up the programs and the working folder.
[[nodiscard]] std::expected<LaunchPlan, LaunchProblem> makePlan(const AppStart& app, const LaunchContext& context);

/// Starts the program, with no shell. It does not stay a child of this
/// program, and it gets no open file of it but the standard ones.
[[nodiscard]] std::expected<void, LaunchProblem> startPlan(const LaunchPlan& plan, const QString& activationToken,
                                                           const LaunchContext& context);

} // namespace PhosphorDesktopLaunch
