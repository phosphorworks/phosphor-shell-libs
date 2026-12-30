// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// QtQuickTest runner for the Phosphor.Notifications module.
// Cases live in tst_*.qml; the source dir is passed via -input from
// add_test, and the offscreen QPA platform keeps the run headless.

#include "../../../tests/ShellTestSetup.h"

#include <QtQuickTest/quicktest.h>

QUICK_TEST_MAIN_WITH_SETUP(phosphor_shell_notifications, ShellTestSetup)
