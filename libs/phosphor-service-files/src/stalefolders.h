// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QObject>

namespace PhosphorServiceFiles {

/// Tells each model of the process that an action found another file than the view
/// showed. A model on a network disk gets no other word of the change, and the next try
/// of the user needs the new id.
class StaleFolders : public QObject
{
    Q_OBJECT

public:
    /// The one of this process. It is never destroyed, because actions and models can live
    /// until the exit.
    [[nodiscard]] static StaleFolders& shared();

Q_SIGNALS:
    void found();
};

} // namespace PhosphorServiceFiles
