// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "entrymove.h"

#include <QByteArray>
#include <QMutex>

#include <vector>

namespace PhosphorServiceFiles {

/// The copies of this process that are not complete. Each copy has a thread of its
/// own, and one can copy a folder that another one fills. The hidden part is no
/// file of the user, so the source walk leaves it out.
class RunningCopies
{
public:
    /// The one of this process. It is never destroyed, because a thread that
    /// hangs in the disk can come back during the exit.
    [[nodiscard]] static RunningCopies& shared();

    /// Call it before the copy makes its hidden entry `name` in `folder`. So a walk
    /// never finds an entry that is not known here.
    void begin(const NodeId& folder, const QByteArray& name);
    /// The entry is there, and it can get another hidden name from now on.
    void setEntry(const QByteArray& name, const NodeId& entry);
    /// `name` is the one that `begin()` got.
    void end(const QByteArray& name);

    [[nodiscard]] bool has(const NodeId& folder, const QByteArray& name, const NodeId& entry);

private:
    struct Copy
    {
        NodeId folder;
        /// The first hidden name, which is the only one in the world.
        QByteArray name;
        NodeId entry;
    };

    QMutex m_mutex;
    std::vector<Copy> m_copies;
};

} // namespace PhosphorServiceFiles
