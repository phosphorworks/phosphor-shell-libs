// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// Registers the C++ types that Phosphor.Bar imports. Without them, no type
/// of the module loads. Call it before the engine loads the demo.
void registerBarTypes();
