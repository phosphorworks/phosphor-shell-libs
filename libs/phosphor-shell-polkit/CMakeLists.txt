# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellPolkit, the Phosphor.Polkit authentication prompt.
#
# The centered authentication surface and its controls. The controller and
# PolicyKit conversation live in phosphor-service-polkit and the shell.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSHELLPOLKIT_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellPolkit VERSION ${PHOSPHORSHELLPOLKIT_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes QuickControls2)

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

qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC
# ═══════════════════════════════════════════════════════════════════════════════

set(_phosphor_polkit_qml_files
    qml/Phosphor/Polkit/PolkitPrompt.qml
    qml/Phosphor/Polkit/PolkitSurface.qml
    qml/Phosphor/Polkit/PolkitPasswordField.qml
    qml/Phosphor/Polkit/PolkitDim.qml
    qml/Phosphor/Polkit/PolkitAction.qml
)

# Pin each QML file's resource alias to its basename so import resolution
# doesn't see a doubled path segment. Same pattern as the sibling libs.
foreach(_qml_file IN LISTS _phosphor_polkit_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

set(_phosphor_polkit_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_polkit_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

qt_add_qml_module(PhosphorShellPolkitQml
    URI Phosphor.Polkit
    VERSION 1.0
    STATIC
    ${_phosphor_polkit_import_paths}
    DEPENDENCIES
        Phosphor.Design
        Phosphor.Style
        Phosphor.Theme
        Phosphor.Widgets
        QtQuick.Layouts
        QtQuick.Controls.Basic
    SOURCES
        src/phosphorshellpolkit_qml_plugin.cpp
    QML_FILES ${_phosphor_polkit_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Polkit
)

add_library(PhosphorShellPolkit::PhosphorShellPolkitQml ALIAS PhosphorShellPolkitQml)

target_compile_features(PhosphorShellPolkitQml PUBLIC cxx_std_23)

target_link_libraries(PhosphorShellPolkitQml
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
)

if(TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    target_link_libraries(PhosphorShellPolkitQml PUBLIC PhosphorShellWidgets::PhosphorShellWidgetsQml)
endif()
if(TARGET PhosphorShellWidgetsQmlplugin)
    target_link_libraries(PhosphorShellPolkitQml PUBLIC PhosphorShellWidgetsQmlplugin)
endif()
if(TARGET PhosphorTheme::PhosphorThemeQml)
    target_link_libraries(PhosphorShellPolkitQml PUBLIC PhosphorTheme::PhosphorThemeQml)
endif()
if(TARGET PhosphorThemeQmlplugin)
    target_link_libraries(PhosphorShellPolkitQml PUBLIC PhosphorThemeQmlplugin)
endif()
if(TARGET PhosphorDesign::PhosphorDesignQml)
    target_link_libraries(PhosphorShellPolkitQml PUBLIC PhosphorDesign::PhosphorDesignQml)
endif()
if(TARGET PhosphorDesignQmlplugin)
    target_link_libraries(PhosphorShellPolkitQml PUBLIC PhosphorDesignQmlplugin)
endif()
if(TARGET PhosphorStyle::PhosphorStyleQml)
    target_link_libraries(PhosphorShellPolkitQml PUBLIC PhosphorStyle::PhosphorStyleQml)
endif()
if(TARGET PhosphorStyleQmlplugin)
    target_link_libraries(PhosphorShellPolkitQml PUBLIC PhosphorStyleQmlplugin)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════
#
# The STATIC QML module and its plugin, in a package of their own, so a program
# that links an installed phosphor-shell-libs links the same static plugin as
# a program that adds the tree. The package config finds what the module
# links (cmake/PhosphorShellLibsQml.cmake).

phosphor_shell_libs_install_qml_package(PhosphorShellPolkitQml
    PACKAGE PhosphorShellPolkit
    VERSION ${PHOSPHORSHELLPOLKIT_VERSION}
    QT_COMPONENTS Core Gui Qml Quick QuickControls2
    PACKAGES PhosphorDesign PhosphorStyle PhosphorTheme PhosphorShellWidgets
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellPolkit" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
