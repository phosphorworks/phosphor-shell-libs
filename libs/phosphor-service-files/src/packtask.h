// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"
#include "newfiletask.h"
#include "sourcewalk.h"
#include "zipwriter.h"

#include <QByteArray>

#include <expected>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// Does one call that packs entries of the folder into a new zip archive there. It only reads
/// the entries.
class PackTask : public NewFileTask
{
    Q_OBJECT

public:
    /// `request` has the action `Pack`.
    PackTask(TransferRequest request, TransferStop stop);

protected:
    [[nodiscard]] std::expected<void, ActionProblem> checkName() const override;
    /// Goes through all entries before the work. So what can never be packed fails before the
    /// first file.
    [[nodiscard]] Result<void> readSources() override;
    /// Nobody can read in the archive what he cannot read in its place.
    [[nodiscard]] Result<void> fill(const Descriptor& archive) override;
    [[nodiscard]] decltype(UndoStep::change) tellMade(CopiedEntry made, FileActionResult& result) const override;
    void tellFailure(Failure failed, FileActionResult& result) const override;

private:
    [[nodiscard]] Result<void> addEntry(ZipWriter& zip, const QByteArray& name, const Descriptor& archive);
    [[nodiscard]] std::expected<void, CopyFault> addItem(ZipWriter& zip, const SourceWalk::Item& item,
                                                         const QByteArray& path, const Descriptor& archive,
                                                         const CopyMeter& meter);
    [[nodiscard]] std::optional<Failure> idFailure(const QByteArray& entry, const Node& now) const;

    std::vector<Load> m_loads;
};

} // namespace PhosphorServiceFiles
