// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "transfertask.h"

#include "nametext.h"

#include <cerrno>
#include <utility>

#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

/// The least time between two signals of the progress.
constexpr int kProgressMs = 100;

} // namespace

TransferTask::TransferTask(quint64 id, TransferStop stop)
    : m_stop(std::move(stop))
{
    m_progress.id = id;
}

void TransferTask::prepare()
{
}

void TransferTask::answer(quint64 question, FileConflictAnswer answer, bool forAll)
{
    Q_UNUSED(question)
    Q_UNUSED(answer)
    Q_UNUSED(forAll)
}

void TransferTask::wake()
{
}

bool TransferTask::isEnding() const
{
    return *m_stop.isEnding;
}

bool TransferTask::shouldStop() const
{
    return *m_stop.isEnding || *m_stop.isCanceled;
}

void TransferTask::beginProgress()
{
    Q_EMIT progress(m_progress);
    m_sinceSignal.start();
}

void TransferTask::tellProgress(bool isLast)
{
    if (isLast || m_sinceSignal.hasExpired(kProgressMs)) {
        m_progress.label = displayText(decodeUtf8(m_progress.fileName));
        Q_EMIT progress(m_progress);
        m_sinceSignal.start();
    }
}

TransferTask::Load TransferTask::count(const Descriptor& folder, const QByteArray& name, const NodeId& forbidden,
                                       const Check& check)
{
    Load load;
    SourceWalk walk(folder, name, forbidden);
    while (!shouldStop()) {
        auto item = walk.next();
        if (!item) {
            CopyFault& fault = item.error();
            if (fault.kind == CopyFault::Kind::Source && fault.error != EACCES && fault.error != EPERM) {
                load.isKnown = false; // a file can have gone just now, and the copy finds out
            } else {
                load.fault = std::move(fault);
            }
            return load;
        }
        if (check && item->step != SourceWalk::Step::End) {
            load.fault = check(*item, walk.pathOf(*item));
            if (load.fault) {
                return load;
            }
        }
        switch (item->step) {
        case SourceWalk::Step::Entry:
            if (S_ISREG(item->node.mode)) {
                load.bytes += item->node.size;
                m_progress.bytesTotal += item->node.size;
            }
            [[fallthrough]];
        case SourceWalk::Step::Enter:
            ++load.entries;
            ++m_progress.entriesTotal;
            tellProgress();
            break;
        case SourceWalk::Step::Leave:
            break;
        case SourceWalk::Step::End:
            return load;
        }
    }
    load.isKnown = false;
    return load;
}

TransferTask::Load TransferTask::countRename()
{
    ++m_progress.entriesTotal;
    return {.entries = 1};
}

TransferTask::Load TransferTask::countAgain(const Load& before, const Descriptor& folder, const QByteArray& name,
                                            const NodeId& forbidden)
{
    m_progress.entriesTotal -= before.entries;
    m_progress.bytesTotal -= before.bytes;
    return count(folder, name, forbidden);
}

CopyProgress TransferTask::copyProgress()
{
    return {
        .meter = {
            .shouldStop =
                [this] {
                    return shouldStop();
                },
            .onBytes =
                [this](quint64 bytes) {
                    m_progress.bytesDone += bytes;
                    m_progress.bytesCopied += bytes;
                    tellProgress();
                },
            .onHole =
                [this](quint64 bytes) {
                    m_progress.bytesDone += bytes;
                    tellProgress();
                },
        },
        .onEntry =
            [this, isFirst = true](const QByteArray& name) mutable {
                m_progress.entriesDone += isFirst ? 0 : 1;
                isFirst = false;
                m_progress.fileName = name;
                tellProgress();
            },
    };
}

void TransferTask::setDone(const FileTransferProgress& before, const Load& load)
{
    m_progress.bytesDone = before.bytesDone + load.bytes;
    m_progress.entriesDone = before.entriesDone + load.entries;
}

} // namespace PhosphorServiceFiles
