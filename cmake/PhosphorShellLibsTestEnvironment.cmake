# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# ctest reads this file before it starts the tests. phosphor-service-files then
# ends each program that opens a trash. Its own tests set a folder of their own.

set(ENV{PHOSPHOR_SERVICE_FILES_TEST_ROOT} "none")
