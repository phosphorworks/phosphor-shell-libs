# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# A test: PhosphorShellLibsTestEnvironment.cmake reaches the tests of ctest.

if(NOT "$ENV{PHOSPHOR_SERVICE_FILES_TEST_ROOT}" STREQUAL "none")
    message(FATAL_ERROR "ctest does not forbid the trash of the user")
endif()
