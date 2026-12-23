# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# What a demo needs to load Phosphor.Bar: the module, the modules that it
# imports with their plugin registrars, and the registration of the types that
# come from C++ libraries.

add_library(phosphor_demo_bar_types STATIC
    registerbartypes.cpp
    registerbartypes.h
)

target_compile_features(phosphor_demo_bar_types PRIVATE cxx_std_20)
target_include_directories(phosphor_demo_bar_types PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(phosphor_demo_bar_types
    PUBLIC
        PhosphorShellBar::PhosphorShellBarQml
        PhosphorShellBarQmlplugin
        PhosphorShellNotifications::PhosphorShellNotificationsQml
        PhosphorShellNotificationsQmlplugin
        PhosphorShellQml
        PhosphorShellQmlplugin
        PhosphorShellWidgets::PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin
    PRIVATE
        PhosphorServiceBluetooth::PhosphorServiceBluetooth
        PhosphorServiceIconTheme::PhosphorServiceIconTheme
        PhosphorServiceMpris::PhosphorServiceMpris
        PhosphorServiceNetwork::PhosphorServiceNetwork
        PhosphorServicePipeWire::PhosphorServicePipeWire
        PhosphorServiceSni::PhosphorServiceSni
        PhosphorServiceUPower::PhosphorServiceUPower
        PhosphorShell::PhosphorShell
)
