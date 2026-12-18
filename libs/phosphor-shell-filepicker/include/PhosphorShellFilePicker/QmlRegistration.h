// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShellFilePicker/phosphorshellfilepicker_export.h>

namespace PhosphorShellFilePicker {

/// Register PhosphorShellFilePicker QML types under `Phosphor.FilePicker` 1.0.
/// Idempotent across repeat calls through an internal `std::call_once` guard.
PHOSPHORSHELLFILEPICKER_EXPORT void registerQmlTypes();

} // namespace PhosphorShellFilePicker
