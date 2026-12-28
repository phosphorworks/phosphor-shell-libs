// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "actionworker.h"

#include <utility>

namespace PhosphorServiceFiles {

ActionWorker::ActionWorker(std::shared_ptr<const std::atomic<bool>> canceled)
    : m_canceled(std::move(canceled))
{
}

void ActionWorker::run(const ActionRequest& request)
{
    if (*m_canceled) {
        return;
    }
    const FileActionResult result = m_runner.run(request);
    Q_EMIT finished(result, m_runner.nextUndo());
}

void ActionWorker::passOn(const CleanRequest& request)
{
    if (!*m_canceled) {
        Q_EMIT cleanReady(request);
    }
}

} // namespace PhosphorServiceFiles
