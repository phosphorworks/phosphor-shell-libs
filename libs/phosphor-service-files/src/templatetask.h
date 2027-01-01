// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionfolder.h"
#include "newfiletask.h"

namespace PhosphorServiceFiles {

/// Does one call that makes a new file in the folder with the content of a template. It only reads
/// the template.
class TemplateTask : public NewFileTask
{
    Q_OBJECT

public:
    /// `request` has the action `NewTextFile`, and one entry: the path of the template.
    TemplateTask(TransferRequest request, TransferStop stop);

protected:
    [[nodiscard]] std::expected<void, ActionProblem> checkName() const override;
    [[nodiscard]] Result<void> readSources() override;
    /// The rights of the template are the most that the others get.
    [[nodiscard]] Result<void> fill(const Descriptor& file) override;
    /// The result and the undo are those of `makeTextFile()`.
    [[nodiscard]] decltype(UndoStep::change) tellMade(CopiedEntry made, FileActionResult& result) const override;
    void tellFailure(Failure failed, FileActionResult& result) const override;

private:
    HeldIcon m_template;
};

} // namespace PhosphorServiceFiles
