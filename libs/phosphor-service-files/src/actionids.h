// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QtTypes>

namespace PhosphorServiceFiles {

/// The next id of a call or of a question. There is one count for all objects of
/// the process. So the id of a list of another object cannot be that of an own
/// list.
[[nodiscard]] quint64 nextActionId();

} // namespace PhosphorServiceFiles
