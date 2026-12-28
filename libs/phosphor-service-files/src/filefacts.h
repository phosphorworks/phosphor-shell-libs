// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "entrymove.h"

#include <PhosphorServiceFiles/FileTransfer.h>

#include <QByteArray>

namespace PhosphorServiceFiles {

/// What a question shows about an entry. No file is opened.
[[nodiscard]] FileFacts factsOf(const QByteArray& folder, const QByteArray& name, const Node& node);

} // namespace PhosphorServiceFiles
