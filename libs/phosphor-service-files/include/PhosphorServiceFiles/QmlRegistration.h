// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

namespace PhosphorServiceFiles {

/// Registers the QML types of this library as the module
/// `Phosphor.Service.Files` 1.0. The program calls it before a `QQmlEngine`
/// loads a file that imports the module. A second call does nothing, so a
/// shell that makes a new engine at each reload can call it every time.
PHOSPHORSERVICEFILES_EXPORT void registerQmlTypes();

} // namespace PhosphorServiceFiles
