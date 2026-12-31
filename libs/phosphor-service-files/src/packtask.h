// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"
#include "hiddenentry.h"
#include "sourcewalk.h"
#include "transfertask.h"
#include "transferworker.h"
#include "zipwriter.h"

#include <QByteArray>

#include <expected>
#include <optional>
#include <vector>

#include <sys/types.h>

namespace PhosphorServiceFiles {

/// Does one call that packs entries of the folder into a new zip archive there.
///
/// All of it or nothing: the archive has a hidden name until it is complete and on the
/// disk, and each fault takes it away. It only reads the entries.
class PackTask : public TransferTask
{
    Q_OBJECT

public:
    /// `request` has the action `Pack`.
    PackTask(TransferRequest request, TransferStop stop);

    void run() override;

private:
    /// Why there is no archive.
    struct Failure
    {
        /// The entry of the call, or the name of the archive when the fault is about that.
        QByteArray fileName;
        ActionProblem problem;
        /// Another program put its own entry in the place of the archive.
        bool isReplaced = false;
    };
    template<typename Value>
    using Result = std::expected<Value, Failure>;

    [[nodiscard]] std::expected<void, ActionProblem> open();
    [[nodiscard]] Result<CopiedEntry> pack();
    /// Goes through all entries before the work. So what can never be packed fails before the
    /// first file.
    [[nodiscard]] Result<void> countAll();
    [[nodiscard]] Result<void> write(HiddenEntry& hidden);
    [[nodiscard]] Result<void> addEntry(ZipWriter& zip, const QByteArray& name, const Descriptor& archive);
    [[nodiscard]] std::expected<void, CopyFault> addItem(ZipWriter& zip, const SourceWalk::Item& item,
                                                         const QByteArray& path, const Descriptor& archive,
                                                         const CopyMeter& meter);
    [[nodiscard]] std::expected<void, CopyFault> finish(ZipWriter& zip, Descriptor archive) const;
    /// `entry` is that of the call. Without one, the fault is about the archive.
    [[nodiscard]] std::unexpected<Failure> failure(const CopyFault& fault, const QByteArray& entry = {}) const;
    [[nodiscard]] std::optional<Failure> idFailure(const QByteArray& entry, const Node& now) const;
    void end(Result<CopiedEntry> packed);

    const TransferRequest m_request;
    /// The exact bytes of the name to give.
    const QByteArray m_name;
    /// The path of the folder.
    const QByteArray m_path;
    Descriptor m_folder;
    Node m_folderNode;
    std::vector<Load> m_loads;
    /// The rights of the archive. Nobody can read in it what he cannot read in its place.
    mode_t m_rights = 0;
    FileActionResult m_result;
};

} // namespace PhosphorServiceFiles
