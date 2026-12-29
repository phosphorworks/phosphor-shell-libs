// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "actionworker.h"

#include <utility>

namespace PhosphorServiceFiles {

ActionWorker::ActionWorker(std::shared_ptr<const std::atomic<bool>> canceled)
    : m_canceled(std::move(canceled))
    , m_runner(m_canceled)
{
}

void ActionWorker::run(const ActionRequest& request)
{
    if (*m_canceled) {
        return;
    }
    if (request.isUndo) {
        m_undos.push_back({request, m_runner.takeStep()});
        runUndos();
        return;
    }
    const FileActionResult result = m_runner.run(request);
    Q_EMIT finished(result, m_runner.nextUndo());
}

void ActionWorker::runUndos()
{
    while (!m_isUndoing && !m_undos.empty()) {
        const Undo undo = std::move(m_undos.front());
        m_undos.pop_front();
        const auto* const transfers = undo.step ? std::get_if<Transfers>(&undo.step->change) : nullptr;
        if (transfers) {
            m_isUndoing = true;
            Q_EMIT undoReady(undo.request.id, undo.step->action, *transfers, undo.request.trash);
        } else {
            const FileActionResult result = m_runner.undo(undo.request, undo.step);
            Q_EMIT finished(result, m_runner.nextUndo());
        }
    }
}

void ActionWorker::passOn(const CleanRequest& request)
{
    if (!*m_canceled) {
        Q_EMIT cleanReady(request);
    }
}

void ActionWorker::passTransfer(quint64 id)
{
    if (!*m_canceled) {
        Q_EMIT transferReady(id);
    }
}

void ActionWorker::endTransfer(const FileActionResult& result, const UndoStep& step)
{
    if (*m_canceled) {
        return;
    }
    if (step.action != FileAction::NoAction) {
        m_runner.remember(step);
    }
    Q_EMIT finished(result, m_runner.nextUndo());
    if (result.isUndo) {
        m_isUndoing = false;
        runUndos();
    }
}

} // namespace PhosphorServiceFiles
