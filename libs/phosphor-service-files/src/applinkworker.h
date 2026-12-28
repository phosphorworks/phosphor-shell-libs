// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "launchplan.h"
#include "systemapps.h"

#include <PhosphorServiceFiles/AppLinks.h>

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>

#include <atomic>
#include <expected>
#include <memory>

namespace PhosphorServiceFiles {

/// One call of the program. It holds all that the worker needs.
struct AppLinkRequest
{
    quint64 id = 0;
    AppLinks::Operation operation = AppLinks::Operation::NoOperation;
    QString folder;
    QString approvalStore;
    LaunchContext context;
    QList<QByteArray> languages;
    AppFolders appFolders;
    /// The app link that the call works on.
    QByteArray fileName;
    /// For `Allow`.
    QByteArray token;
    /// For `Launch`.
    QString action;
    QString activationToken;
    /// For a new link: the source or the address, and the base of the name.
    QString target;
    QString baseName;
};

/// Sets what comes from the environment. Call it in the thread of the program,
/// because the program can change its environment.
void readEnvironment(AppLinkRequest& request);

/// Does one call. It has no thread and no signals.
[[nodiscard]] AppLinkResult runAppLinkRequest(const AppLinkRequest& request);

/// Tells why the app link may not start: the user has not allowed its content,
/// or it is no app link. It does not look whether the app can start, because an
/// editor can repair a link whose program is missing.
[[nodiscard]] std::expected<void, AppLinkProblem> checkAppLinkIsAllowed(const AppLinkRequest& request);

/// Runs the calls in a thread of its own, in their order.
class AppLinkWorker : public QObject
{
    Q_OBJECT

public:
    explicit AppLinkWorker(std::shared_ptr<const std::atomic<bool>> canceled);

    /// Does nothing when the worker is canceled. A call that runs does not look
    /// at the flag.
    void run(const AppLinkRequest& request);

Q_SIGNALS:
    void finished(const PhosphorServiceFiles::AppLinkResult& result);

private:
    const std::shared_ptr<const std::atomic<bool>> m_canceled;
};

} // namespace PhosphorServiceFiles
