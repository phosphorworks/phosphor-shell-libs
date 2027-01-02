// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"
#include "hiddenentry.h"
#include "transfertask.h"
#include "transferworker.h"

#include <QByteArray>

#include <expected>

#include <sys/types.h>

namespace PhosphorServiceFiles {

/// Does one call that makes a new file in the folder from other files.
///
/// All of it or nothing: the file has a hidden name until it is complete and on the
/// disk, and each fault takes it away. When its name is taken, it gets the next free number.
class NewFileTask : public TransferTask
{
    Q_OBJECT

public:
    void run() override;

protected:
    /// Why there is no file.
    struct Failure
    {
        /// The entry of the call, or the name of the new file when the fault is about that.
        QByteArray fileName;
        ActionProblem problem;
        /// Another program put its own entry in the place of the new file.
        bool isReplaced = false;
    };
    template<typename Value>
    using Result = std::expected<Value, Failure>;

    /// `name` has the exact bytes of the name to give.
    NewFileTask(TransferRequest request, QByteArray name, TransferStop stop);

    [[nodiscard]] virtual std::expected<void, ActionProblem> checkName() const = 0;
    /// Looks at the files to read, and sets the total of the progress. After a failure here, nothing was made.
    [[nodiscard]] virtual Result<void> readSources() = 0;
    /// Writes the content into the new and empty file, which only the user can read now. It takes the rights from
    /// `m_rights` that the files do not give.
    [[nodiscard]] virtual Result<void> fill(const Descriptor& file) = 0;

    /// Puts the new file into the result, and gives what the undo needs.
    [[nodiscard]] virtual decltype(UndoStep::change) tellMade(CopiedEntry made, FileActionResult& result) const = 0;
    /// Puts what the result does not have yet into it.
    virtual void tellFailure(Failure failed, FileActionResult& result) const = 0;

    /// `entry` is an entry of the call in the folder. Without one, the fault is about the new file, or about a file
    /// that is not in the folder.
    [[nodiscard]] std::unexpected<Failure> failure(const CopyFault& fault, const QByteArray& entry = {}) const;

    const TransferRequest m_request;
    const QByteArray m_name;
    /// The path of the folder.
    const QByteArray m_path;
    Descriptor m_folder;
    Node m_folderNode;
    /// The rights of the new file.
    mode_t m_rights = 0;

private:
    [[nodiscard]] std::expected<void, ActionProblem> open();
    [[nodiscard]] Result<CopiedEntry> make();
    [[nodiscard]] Result<void> write(HiddenEntry& hidden);
    [[nodiscard]] std::expected<void, CopyFault> finish(Descriptor file) const;
    void end(Result<CopiedEntry> made);

    FileActionResult m_result;
};

} // namespace PhosphorServiceFiles
