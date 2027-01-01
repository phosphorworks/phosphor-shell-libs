# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellPower, the Phosphor.Power surface module.
#
# A pure-QML module with PowerMenu, the chip-anchored session panel built on
# Phosphor.Design, and SessionHold, the dialog when an app holds an action of it.
# Availability comes from logind through SessionHost.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSHELLPOWER_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellPower VERSION ${PHOSPHORSHELLPOWER_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick)

if(NOT TARGET PhosphorDesign::PhosphorDesignQml)
    find_package(PhosphorDesign CONFIG QUIET)
endif()

qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(_phosphor_power_qml_files
    qml/Phosphor/Power/PowerMenu.qml
    qml/Phosphor/Power/SessionHold.qml
    qml/Phosphor/Power/SessionHoldSurface.qml
)

foreach(_qml_file IN LISTS _phosphor_power_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

set(_phosphor_power_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_power_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

qt_add_qml_module(PhosphorShellPowerQml
    URI Phosphor.Power
    VERSION 1.0
    STATIC
    ${_phosphor_power_import_paths}
    DEPENDENCIES
        Phosphor.Design
    SOURCES
        src/phosphorshellpower_qml_plugin.cpp
    QML_FILES ${_phosphor_power_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Power
)

add_library(PhosphorShellPower::PhosphorShellPowerQml ALIAS PhosphorShellPowerQml)

target_compile_features(PhosphorShellPowerQml PUBLIC cxx_std_23)

target_link_libraries(PhosphorShellPowerQml
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
)

if(TARGET PhosphorDesign::PhosphorDesignQml)
    target_link_libraries(PhosphorShellPowerQml PUBLIC PhosphorDesign::PhosphorDesignQml)
endif()
if(TARGET PhosphorDesignQmlplugin)
    target_link_libraries(PhosphorShellPowerQml PUBLIC PhosphorDesignQmlplugin)
endif()

# The Phosphor.Service.Session type PowerMenu binds to (SessionHost) is
# registered imperatively at runtime by the shell process, not by a QML
# module, so it is deliberately not declared or linked here.

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════

phosphor_shell_libs_install_qml_package(PhosphorShellPowerQml
    PACKAGE PhosphorShellPower
    VERSION ${PHOSPHORSHELLPOWER_VERSION}
    QT_COMPONENTS Core Gui Qml Quick
    PACKAGES PhosphorDesign
)

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellPower" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
