// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "desktopfile.h"

#include <PhosphorDesktopLaunch/LaunchPlan.h>
#include <PhosphorServiceFiles/AppLinks.h>

#include <QString>

#include <expected>

namespace PhosphorServiceFiles {

struct AppLinkProblem
{
    AppLinks::Error error = AppLinks::Error::OtherError;
    QString reason;
    FileNameError nameError = FileNameError::Empty;
    FolderState folderState = FolderState::Ready;
    /// `AppLinkResult::storeError`
    AppLinks::Error storeError = AppLinks::Error::NoError;
};

using PhosphorDesktopLaunch::LaunchContext;
using PhosphorDesktopLaunch::LaunchPlan;

struct AppPlan
{
    LaunchPlan start;
    /// `AppLinkInfo::hasFaultyLine`
    bool hasFaultyLine = false;
};

/// Makes the plan for the app, or for its action when `action` is not empty.
/// `location` is the path or the URL of the file, for `%k`.
[[nodiscard]] std::expected<AppPlan, AppLinkProblem> makePlan(const AppFile& file, const QString& action,
                                                              const QString& location, const LaunchContext& context);

/// True when the app names no program of `TryExec`, or when it is there.
[[nodiscard]] bool hasTryExec(const AppFile& file, const QProcessEnvironment& variables);

/// The plans that open the documents with the app. There is more than one only
/// when the command takes one document. `documents` has absolute paths, or
/// addresses when the command takes them.
[[nodiscard]] std::expected<QList<LaunchPlan>, AppLinkProblem>
makeOpenPlans(const AppFile& file, const QString& location, const QStringList& documents, const LaunchContext& context);

/// Starts the plan. See `PhosphorDesktopLaunch::startPlan()`.
[[nodiscard]] std::expected<void, AppLinkProblem> startApp(const LaunchPlan& plan, const QString& activationToken,
                                                           const LaunchContext& context);

} // namespace PhosphorServiceFiles
