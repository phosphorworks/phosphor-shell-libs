# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

# The only app that the tests of the libraries start.
add_executable(phosphordesktoplaunch_launchedapp launchedapp.cpp)
# It has no Qt, so the shared precompiled header of the tests does not fit.
set_target_properties(phosphordesktoplaunch_launchedapp PROPERTIES AUTOMOC OFF DISABLE_PRECOMPILE_HEADERS ON)
