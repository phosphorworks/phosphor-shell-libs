# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellNotifications, the Phosphor.Notifications center and arrival surfaces.
#
# A pure-QML module sharing rich cards between grouped history and bounded
# arrival stacks. It accepts an injected backend; service ownership belongs to
# the shell. Geometry, palette and privacy follow the shared appearance store.

cmake_minimum_required(VERSION 3.16)

set(PHOSPHORSHELLNOTIFICATIONS_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellNotifications VERSION ${PHOSPHORSHELLNOTIFICATIONS_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes QuickControls2)

# Toast imports Phosphor.Theme (tokens) and Phosphor.Widgets
# (the atoms). The import scanner needs them visible at build time,
# and consumers need their runtime plugins linked. In-tree builds always
# have the sibling targets; fall back to installed packages.
if(NOT TARGET PhosphorTheme::PhosphorThemeQml)
    find_package(PhosphorTheme CONFIG QUIET)
endif()
if(NOT TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    find_package(PhosphorShellWidgets CONFIG QUIET)
endif()
qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC
# ═══════════════════════════════════════════════════════════════════════════════

set(_phosphor_notifications_qml_files
    qml/Phosphor/Notifications/NotificationLabel.qml
    qml/Phosphor/Notifications/NotificationCard.qml
    qml/Phosphor/Notifications/NotificationCenter.qml
    qml/Phosphor/Notifications/Toast.qml
    qml/Phosphor/Notifications/ToastHost.qml
)

foreach(_qml_file IN LISTS _phosphor_notifications_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs. AUTOMOC does not create
# <target>_autogen/include for a module with no Q_OBJECT source, and cc1plus
# warns on that missing Qt-managed directory.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

qt_add_qml_module(PhosphorShellNotificationsQml
    URI Phosphor.Notifications
    VERSION 1.0
    STATIC
    IMPORTS
        Phosphor.Theme
        Phosphor.Widgets
        QtQuick.Shapes
        QtQuick.Layouts
        QtQuick.Controls
    SOURCES
        src/phosphorshellnotifications_qml_plugin.cpp
    QML_FILES ${_phosphor_notifications_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Notifications
)

add_library(PhosphorShellNotifications::PhosphorShellNotificationsQml ALIAS PhosphorShellNotificationsQml)

target_compile_features(PhosphorShellNotificationsQml PUBLIC cxx_std_20)

target_link_libraries(PhosphorShellNotificationsQml
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickShapes
        Qt6::QuickControls2
)

if(TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    target_link_libraries(PhosphorShellNotificationsQml PUBLIC PhosphorShellWidgets::PhosphorShellWidgetsQml)
endif()
if(TARGET PhosphorShellWidgetsQmlplugin)
    target_link_libraries(PhosphorShellNotificationsQml PUBLIC PhosphorShellWidgetsQmlplugin)
endif()
if(TARGET PhosphorTheme::PhosphorThemeQml)
    target_link_libraries(PhosphorShellNotificationsQml PUBLIC PhosphorTheme::PhosphorThemeQml)
endif()
if(TARGET PhosphorThemeQmlplugin)
    target_link_libraries(PhosphorShellNotificationsQml PUBLIC PhosphorThemeQmlplugin)
endif()
# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════
#
# The STATIC QML module and its plugin, in a package of their own, so a program
# that links an installed phosphor-shell-libs links the same static plugin as
# a program that adds the tree. The package config finds what the module
# links (cmake/PhosphorShellLibsQml.cmake).

phosphor_shell_libs_install_qml_package(PhosphorShellNotificationsQml
    PACKAGE PhosphorShellNotifications
    VERSION ${PHOSPHORSHELLNOTIFICATIONS_VERSION}
    QT_COMPONENTS Core Gui Qml Quick QuickShapes QuickControls2
    PACKAGES PhosphorTheme PhosphorShellWidgets
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellNotifications" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
