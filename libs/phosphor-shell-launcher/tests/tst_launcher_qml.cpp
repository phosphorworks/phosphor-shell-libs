// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// QtQuickTest runner for the Phosphor.Launcher surface. Cases live in
// tst_launcher.qml alongside; the source dir is passed via -input from
// add_test, and the offscreen QPA platform keeps the run headless.

#include "../../../tests/QuickTestSetup.h"

#include <QtQuickTest/quicktest.h>

QUICK_TEST_MAIN_WITH_SETUP(phosphor_shell_launcher_qml, QuickTestSetup)
