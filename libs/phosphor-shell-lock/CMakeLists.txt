# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Phosphor.Lock provides the ext-session-lock window, responsive lock-screen
# composition, and a shared authentication controller. Services are injected
# by the shell so previews and tests never require PAM or system actions.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSHELLLOCK_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellLock VERSION ${PHOSPHORSHELLLOCK_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

# QuickShapes is not imported by this module's own QML; it is found here
# so the static plugin's dependency walk resolves the Qt6::QuickShapes
# target that Phosphor.Widgets links (its PhosphorRipple Shape) without a
# configure warning. Same reason the launcher module finds it.
find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes WaylandClient)

# LockKeyboard reads the layout and Caps Lock from the seat's keymap and
# modifiers. GLOBAL: this module is static, so the shell that links it
# resolves the target too.
find_package(PkgConfig REQUIRED)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET GLOBAL xkbcommon)

# The lock surface role comes from phosphor-wayland (LockSurface +
# SessionLock). An in-tree sibling under BUILD_PHOSPHOR_SHELL; only
# find_package it when building this lib stand-alone.
if(NOT TARGET PhosphorWayland::PhosphorWayland)
    find_package(PhosphorWayland REQUIRED)
endif()

if(NOT TARGET PhosphorTheme::PhosphorThemeQml)
    find_package(PhosphorTheme CONFIG QUIET)
endif()
if(NOT TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    find_package(PhosphorShellWidgets CONFIG QUIET)
endif()
if(NOT TARGET PhosphorDesign::PhosphorDesignQml)
    find_package(PhosphorDesign CONFIG QUIET)
endif()

qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC
# ═══════════════════════════════════════════════════════════════════════════════

set(_phosphor_lock_qml_files
    qml/Phosphor/Lock/LockScreen.qml
    qml/Phosphor/Lock/LockBackdrop.qml
    qml/Phosphor/Lock/LockClock.qml
    qml/Phosphor/Lock/LockCard.qml
    qml/Phosphor/Lock/LockMedia.qml
    qml/Phosphor/Lock/LockPowerMenu.qml
    qml/Phosphor/Lock/LockAuthField.qml
    qml/Phosphor/Lock/LockController.qml
)

# Pin each QML file's resource alias to its basename so import resolution
# doesn't see a doubled path segment. Same pattern as the sibling libs.
foreach(_qml_file IN LISTS _phosphor_lock_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

set(_phosphor_lock_qml_sources
    src/phosphorshelllock_qml_plugin.cpp
    src/locksurfacewindow.cpp
    src/lockkeyboard.cpp
    src/keyboardstate.h
    src/keyboardstate.cpp
    include/PhosphorShellLock/LockKeyboard.h
    # Listed so AUTOMOC on the module target emits the metatype JSON that
    # qmltyperegistrar turns into the `LockSurface` registration.
    include/PhosphorShellLock/LockSurfaceWindow.h
)

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

set(_phosphor_lock_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_lock_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

qt_add_qml_module(PhosphorShellLockQml
    URI Phosphor.Lock
    VERSION 1.0
    STATIC
    ${_phosphor_lock_import_paths}
    # DEPENDENCIES, never IMPORTS: IMPORTS injects a module's unqualified
    # type names into every file here, which can shadow the Phosphor.Theme
    # singleton. QtQuick.Effects ships with Qt6::Quick and resolves at runtime.
    DEPENDENCIES
        Phosphor.Design
        Phosphor.Theme
        Phosphor.Widgets
        QtQuick.Effects
    SOURCES ${_phosphor_lock_qml_sources}
    QML_FILES ${_phosphor_lock_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Lock
)

add_library(PhosphorShellLock::PhosphorShellLockQml ALIAS PhosphorShellLockQml)

target_include_directories(PhosphorShellLockQml
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
    PRIVATE
        # Qt 6.10+ qmltyperegistrar emits basename #includes in the generated
        # *_qmltyperegistrations.cpp; the header subdirectory must be on the path.
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/PhosphorShellLock>
)

target_compile_features(PhosphorShellLockQml PUBLIC cxx_std_23)

target_link_libraries(PhosphorShellLockQml
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        PhosphorWayland::PhosphorWayland
    PRIVATE
        # libwayland-client, for the seat's wl_keyboard.
        Qt6::WaylandClient
        PkgConfig::XKBCOMMON
)

# Link the sibling QML modules + their plugin registrars so the
# Phosphor.Theme / Phosphor.Widgets imports resolve at runtime. In-tree
# builds always have these targets.
if(TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    target_link_libraries(PhosphorShellLockQml PUBLIC PhosphorShellWidgets::PhosphorShellWidgetsQml)
endif()
if(TARGET PhosphorShellWidgetsQmlplugin)
    target_link_libraries(PhosphorShellLockQml PUBLIC PhosphorShellWidgetsQmlplugin)
endif()
if(TARGET PhosphorTheme::PhosphorThemeQml)
    target_link_libraries(PhosphorShellLockQml PUBLIC PhosphorTheme::PhosphorThemeQml)
endif()
if(TARGET PhosphorThemeQmlplugin)
    target_link_libraries(PhosphorShellLockQml PUBLIC PhosphorThemeQmlplugin)
endif()
if(TARGET PhosphorDesign::PhosphorDesignQml)
    target_link_libraries(PhosphorShellLockQml PUBLIC PhosphorDesign::PhosphorDesignQml)
endif()
if(TARGET PhosphorDesignQmlplugin)
    target_link_libraries(PhosphorShellLockQml PUBLIC PhosphorDesignQmlplugin)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════
#
# The STATIC QML module and its plugin, in a package of their own, so a program
# that links an installed phosphor-shell-libs links the same static plugin as
# a program that adds the tree. The package config finds what the module
# links (cmake/PhosphorShellLibsQml.cmake).

phosphor_install_devel(FILES
    include/PhosphorShellLock/LockKeyboard.h
    include/PhosphorShellLock/LockSurfaceWindow.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShellLock
)

phosphor_shell_libs_install_qml_package(PhosphorShellLockQml
    PACKAGE PhosphorShellLock
    VERSION ${PHOSPHORSHELLLOCK_VERSION}
    QT_COMPONENTS Core Gui Qml Quick WaylandClient
    PACKAGES PhosphorWayland PhosphorDesign PhosphorTheme PhosphorShellWidgets
    PKG_CONFIG XKBCOMMON=xkbcommon
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellLock" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
