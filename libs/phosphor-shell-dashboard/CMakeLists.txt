# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellDashboard, the Phosphor.Dashboard module: the full-screen
# placement-map surfaces (StageOverview and the Cheatsheet shortcut reference).
#
#   StageOverview  workspace overview over the placement map.
#   Cheatsheet     searchable shortcut reference with grouped keycaps,
#                  alternatives, and shared shell appearance.
#   ShortcutCatalog  the C++ reader behind the sheet: org.phosphor_works.Placement
#               .Control.getShortcutsJson plus its shortcutsChanged relay.
#
# Themed through phosphor-theme and Phosphor.Design, drawn with the
# phosphor-shell-widgets atoms (WindowPlaces, WindowMapCard, TabularText, SpectrumUnderline).

cmake_minimum_required(VERSION 3.20)

set(PHOSPHORSHELLDASHBOARD_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellDashboard VERSION ${PHOSPHORSHELLDASHBOARD_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

# QuickShapes: StageBackdrop is a Shape, and Phosphor.Widgets links the target
# too (its PhosphorRipple Shape). It is found here in THIS directory scope so
# the static plugin's dependency walk resolves Qt6::QuickShapes without a
# configure warning.
find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes QuickControls2 DBus)

# The surfaces import Phosphor.Design, Phosphor.Theme (tokens), and
# Phosphor.Widgets (the miniature and the text atoms). In-tree builds always
# have the sibling targets; fall back to installed packages.
if(NOT TARGET PhosphorTheme::PhosphorThemeQml)
    find_package(PhosphorTheme CONFIG QUIET)
endif()
if(NOT TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    find_package(PhosphorShellWidgets CONFIG QUIET)
endif()
if(NOT TARGET PhosphorDesign::PhosphorDesignQml)
    find_package(PhosphorDesign CONFIG QUIET)
endif()
if(NOT TARGET PhosphorStyle::PhosphorStyleQml)
    find_package(PhosphorStyle CONFIG QUIET)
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
    qml/Phosphor/Dashboard/LongTouch.qml
    qml/Phosphor/Dashboard/StageOverview.qml
    qml/Phosphor/Dashboard/StageBackdrop.qml
    qml/Phosphor/Dashboard/StageMenu.qml
    qml/Phosphor/Dashboard/StageScreen.qml
    qml/Phosphor/Dashboard/StageWindow.qml
    qml/Phosphor/Dashboard/StageWorkspace.qml
    qml/Phosphor/Dashboard/Cheatsheet.qml
    qml/Phosphor/Dashboard/ShortcutText.qml
    qml/Phosphor/Dashboard/ShortcutKeys.qml
    qml/Phosphor/Dashboard/ShortcutEntry.qml
    qml/Phosphor/Dashboard/ShortcutGroup.qml
    qml/Phosphor/Dashboard/ShortcutSidebar.qml
)

# Pin each file's resource alias to its basename so import resolution does
# not see a doubled path segment. Same pattern as the sibling libs.
foreach(_qml_file IN LISTS _phosphor_dashboard_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

set(_phosphor_dashboard_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_dashboard_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

qt_add_qml_module(PhosphorShellDashboardQml
    URI Phosphor.Dashboard
    VERSION 1.0
    STATIC
    ${_phosphor_dashboard_import_paths}
    # DEPENDENCIES, never IMPORTS: IMPORTS injects a module's unqualified
    # type names into every file here, which can shadow the Phosphor.Theme
    # singleton.
    DEPENDENCIES
        Phosphor.Design
        Phosphor.Style
        Phosphor.Theme
        Phosphor.Widgets
        QtQuick.Effects
        QtQuick.Shapes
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
    QML_FILES ${_phosphor_dashboard_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Dashboard
)

add_library(PhosphorShellDashboard::PhosphorShellDashboardQml ALIAS PhosphorShellDashboardQml)

target_compile_features(PhosphorShellDashboardQml PUBLIC cxx_std_23)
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
        Qt6::QuickShapes
        Qt6::QuickControls2
    PRIVATE
        Qt6::DBus
        PhosphorProtocol::PhosphorProtocol
)

# Link the sibling QML modules + their plugin registrars so the
# Phosphor.Design / Phosphor.Theme / Phosphor.Widgets imports resolve at runtime.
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
if(TARGET PhosphorDesign::PhosphorDesignQml)
    target_link_libraries(PhosphorShellDashboardQml PUBLIC PhosphorDesign::PhosphorDesignQml)
endif()
if(TARGET PhosphorDesignQmlplugin)
    target_link_libraries(PhosphorShellDashboardQml PUBLIC PhosphorDesignQmlplugin)
endif()
if(TARGET PhosphorStyle::PhosphorStyleQml)
    target_link_libraries(PhosphorShellDashboardQml PUBLIC PhosphorStyle::PhosphorStyleQml)
endif()
if(TARGET PhosphorStyleQmlplugin)
    target_link_libraries(PhosphorShellDashboardQml PUBLIC PhosphorStyleQmlplugin)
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
    QT_COMPONENTS Core Gui Qml Quick QuickShapes QuickControls2 DBus
    PACKAGES PhosphorProtocol PhosphorDesign PhosphorStyle PhosphorTheme PhosphorShellWidgets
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
