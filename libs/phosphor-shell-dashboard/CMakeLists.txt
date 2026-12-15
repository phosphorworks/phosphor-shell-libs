# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellDashboard, the Phosphor.Dashboard module: the two full-screen
# placement-map surfaces: the dashboard and the keybind cheatsheet.
#
#   Dashboard   every desktop's placement map at once (PlacementMap
#               .forScreenDesktop per cell), plus the calendar and media
#               cells in the same grammar; the shell's one scale transition.
#   Cheatsheet  searchable shortcut reference with mode guides, grouped
#               keycaps, alternatives, and shared shell appearance.
#   ShortcutCatalog  the C++ reader behind the sheet: org.phosphor_works.Placement
#               .Control.getShortcutsJson plus its shortcutsChanged relay.
#
# Themed through phosphor-theme, drawn with the phosphor-shell-widgets
# atoms (PlacementMiniature, TabularText, SpectrumUnderline).

cmake_minimum_required(VERSION 3.16)

set(PHOSPHORSHELLDASHBOARD_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellDashboard VERSION ${PHOSPHORSHELLDASHBOARD_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

# QuickShapes is not imported by this module's own QML; it is found here in
# THIS directory scope so the static plugin's dependency walk resolves the
# Qt6::QuickShapes target that Phosphor.Widgets links (its PhosphorRipple
# Shape) without a configure warning. Same reason the lock, power, launcher
# and control-center modules find it.
find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes QuickControls2 DBus)

# The surfaces import Phosphor.Theme (tokens) and Phosphor.Widgets (the
# miniature and the text atoms). In-tree builds always have the sibling
# targets; fall back to installed packages.
if(NOT TARGET PhosphorTheme::PhosphorThemeQml)
    find_package(PhosphorTheme CONFIG QUIET)
endif()
if(NOT TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    find_package(PhosphorShellWidgets CONFIG QUIET)
endif()
# ShortcutCatalog speaks to the daemon by the protocol library's service
# constants; nothing here links the daemon itself.
if(NOT TARGET PhosphorProtocol::PhosphorProtocol)
    find_package(PhosphorProtocol CONFIG REQUIRED)
endif()

qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC
# ═══════════════════════════════════════════════════════════════════════════════

set(_phosphor_dashboard_qml_files
    qml/Phosphor/Dashboard/StageOverview.qml
    qml/Phosphor/Dashboard/StageBackdrop.qml
    qml/Phosphor/Dashboard/StageWindowFrame.qml
    qml/Phosphor/Dashboard/Dashboard.qml
    qml/Phosphor/Dashboard/DesktopCell.qml
    qml/Phosphor/Dashboard/CalendarCell.qml
    qml/Phosphor/Dashboard/MediaCell.qml
    qml/Phosphor/Dashboard/Cheatsheet.qml
    qml/Phosphor/Dashboard/ShortcutText.qml
    qml/Phosphor/Dashboard/ShortcutKeys.qml
    qml/Phosphor/Dashboard/ShortcutEntry.qml
    qml/Phosphor/Dashboard/ShortcutGroup.qml
    qml/Phosphor/Dashboard/ShortcutGuide.qml
    qml/Phosphor/Dashboard/ShortcutSidebar.qml
    qml/Phosphor/Dashboard/FullMap.qml
    qml/Phosphor/Dashboard/ChordPill.qml
)
set(_phosphor_dashboard_js_files
    qml/Phosphor/Dashboard/ChordLayout.js
)

# Pin each file's resource alias to its basename so import resolution does
# not see a doubled path segment. Same pattern as the sibling libs.
foreach(_qml_file IN LISTS _phosphor_dashboard_qml_files _phosphor_dashboard_js_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

qt_add_qml_module(PhosphorShellDashboardQml
    URI Phosphor.Dashboard
    VERSION 1.0
    STATIC
    # DEPENDENCIES, never IMPORTS: IMPORTS injects a module's unqualified
    # type names into every file here, and Kirigami (which
    # Phosphor.Widgets pulls for PlacementMiniature's icon) exports a
    # `Theme` that would shadow the Phosphor.Theme singleton.
    DEPENDENCIES
        Phosphor.Theme
        Phosphor.Widgets
        QtQuick.Layouts
        QtQuick.Controls.Basic
    SOURCES
        src/phosphorshelldashboard_qml_plugin.cpp
        src/shortcutcatalog.h
        src/shortcutcatalog.cpp
        src/shortcutreferencestore.h
        src/shortcutreferencestore.cpp
        src/shortcutreferencemodel.h
        src/shortcutreferencemodel.cpp
    QML_FILES ${_phosphor_dashboard_qml_files} ${_phosphor_dashboard_js_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Dashboard
)

add_library(PhosphorShellDashboard::PhosphorShellDashboardQml ALIAS PhosphorShellDashboardQml)

target_compile_features(PhosphorShellDashboardQml PUBLIC cxx_std_20)
target_include_directories(PhosphorShellDashboardQml PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_include_directories(PhosphorShellDashboardQml
    PRIVATE
        # Qt 6.10+ qmltyperegistrar emits basename #includes in the generated
        # *_qmltyperegistrations.cpp; the header directory must be on the
        # path. Unity builds masked this by batching the generated TU with
        # sources that already include the header.
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(PhosphorShellDashboardQml
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
    PRIVATE
        Qt6::DBus
        PhosphorProtocol::PhosphorProtocol
)

# Link the sibling QML modules + their plugin registrars so the
# Phosphor.Theme / Phosphor.Widgets imports resolve at runtime.
if(TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    target_link_libraries(PhosphorShellDashboardQml PUBLIC PhosphorShellWidgets::PhosphorShellWidgetsQml)
endif()
if(TARGET PhosphorShellWidgetsQmlplugin)
    target_link_libraries(PhosphorShellDashboardQml PUBLIC PhosphorShellWidgetsQmlplugin)
endif()
if(TARGET PhosphorTheme::PhosphorThemeQml)
    target_link_libraries(PhosphorShellDashboardQml PUBLIC PhosphorTheme::PhosphorThemeQml)
endif()
if(TARGET PhosphorThemeQmlplugin)
    target_link_libraries(PhosphorShellDashboardQml PUBLIC PhosphorThemeQmlplugin)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════
#
# The STATIC QML module and its plugin, in a package of their own, so a program
# that links an installed phosphor-shell-libs links the same static plugin as
# a program that adds the tree. The package config finds what the module
# links (cmake/PhosphorShellLibsQml.cmake).

phosphor_shell_libs_install_qml_package(PhosphorShellDashboardQml
    PACKAGE PhosphorShellDashboard
    VERSION ${PHOSPHORSHELLDASHBOARD_VERSION}
    QT_COMPONENTS Core Gui Qml Quick QuickControls2 DBus
    PACKAGES PhosphorProtocol PhosphorTheme PhosphorShellWidgets
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellDashboard" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
