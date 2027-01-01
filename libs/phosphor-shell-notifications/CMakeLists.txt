# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellNotifications, the rules of the notifications of each app, and the
# Phosphor.Notifications center and its cards.
#
# The shared library has NotificationRulesModel, so that a program can use the
# rules without the surfaces. The STATIC QML module has the grouped history, its
# cards and the editor of the rules. It accepts
# an injected backend; service ownership belongs to the shell. Geometry,
# palette and privacy follow the shared appearance store.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSHELLNOTIFICATIONS_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellNotifications VERSION ${PHOSPHORSHELLNOTIFICATIONS_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

include(GenerateExportHeader)

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes QuickControls2)

# The cards import Phosphor.Theme (tokens) and Phosphor.Widgets
# (the atoms). The import scanner needs them visible at build time,
# and consumers need their runtime plugins linked. In-tree builds always
# have the sibling targets; fall back to installed packages.
if(NOT TARGET PhosphorFsLoader::PhosphorFsLoader)
    find_package(PhosphorFsLoader CONFIG REQUIRED)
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
if(NOT TARGET PhosphorStyle::PhosphorStyleQml)
    find_package(PhosphorStyle CONFIG QUIET)
endif()
qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Core library
# ═══════════════════════════════════════════════════════════════════════════════

add_library(PhosphorShellNotifications SHARED
    include/PhosphorShellNotifications/NotificationRulesModel.h
    src/notificationrulesmodel.cpp
)
add_library(PhosphorShellNotifications::PhosphorShellNotifications ALIAS PhosphorShellNotifications)

generate_export_header(PhosphorShellNotifications
    BASE_NAME PHOSPHORSHELLNOTIFICATIONS
    EXPORT_FILE_NAME
        ${CMAKE_CURRENT_BINARY_DIR}/include/PhosphorShellNotifications/phosphorshellnotifications_export.h
)

target_include_directories(PhosphorShellNotifications
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
)

target_compile_features(PhosphorShellNotifications PUBLIC cxx_std_23)

target_link_libraries(PhosphorShellNotifications
    PUBLIC
        # The reason and the watch of a settings file, also in the header.
        PhosphorFsLoader::PhosphorFsLoader
        Qt6::Core
)

set_target_properties(PhosphorShellNotifications PROPERTIES
    VERSION ${PHOSPHORSHELLNOTIFICATIONS_VERSION}
    SOVERSION 0
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC
# ═══════════════════════════════════════════════════════════════════════════════

set(_phosphor_notifications_sources
    src/phosphorshellnotifications_qml_plugin.cpp
    # Registers the type of the library with QML_FOREIGN. Never list a
    # header of the library here: AUTOMOC then compiles its generated code
    # a second time, in this module, and asan reports an ODR violation.
    src/phosphorshellnotifications_qml_types.h
)

# The metatype JSON of the library. The module links the library, so
# qmltyperegistrar finds the properties and methods of the foreign type there.
qt_extract_metatypes(PhosphorShellNotifications)

set(_phosphor_notifications_qml_files
    qml/Phosphor/Notifications/NotificationLabel.qml
    qml/Phosphor/Notifications/NotificationCard.qml
    qml/Phosphor/Notifications/NotificationCenter.qml
    qml/Phosphor/Notifications/NotificationRulesPanel.qml
)

foreach(_qml_file IN LISTS _phosphor_notifications_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

set(_phosphor_notifications_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_notifications_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

qt_add_qml_module(PhosphorShellNotificationsQml
    URI Phosphor.Notifications
    VERSION 1.0
    STATIC
    ${_phosphor_notifications_import_paths}
    DEPENDENCIES
        Phosphor.Design
        Phosphor.Style
        Phosphor.Theme
        Phosphor.Widgets
        QtQuick.Shapes
        QtQuick.Layouts
        QtQuick.Controls
    SOURCES ${_phosphor_notifications_sources}
    QML_FILES ${_phosphor_notifications_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Notifications
)

add_library(PhosphorShellNotifications::PhosphorShellNotificationsQml ALIAS PhosphorShellNotificationsQml)

target_include_directories(PhosphorShellNotificationsQml
    PRIVATE
        # Qt 6.10+ qmltyperegistrar emits basename #includes in the generated
        # *_qmltyperegistrations.cpp; the header subdirectory must be on the path.
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_features(PhosphorShellNotificationsQml PUBLIC cxx_std_23)

target_link_libraries(PhosphorShellNotificationsQml
    PUBLIC
        PhosphorShellNotifications::PhosphorShellNotifications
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
if(TARGET PhosphorDesign::PhosphorDesignQml)
    target_link_libraries(PhosphorShellNotificationsQml PUBLIC PhosphorDesign::PhosphorDesignQml)
endif()
if(TARGET PhosphorDesignQmlplugin)
    target_link_libraries(PhosphorShellNotificationsQml PUBLIC PhosphorDesignQmlplugin)
endif()
if(TARGET PhosphorStyle::PhosphorStyleQml)
    target_link_libraries(PhosphorShellNotificationsQml PUBLIC PhosphorStyle::PhosphorStyleQml)
endif()
if(TARGET PhosphorStyleQmlplugin)
    target_link_libraries(PhosphorShellNotificationsQml PUBLIC PhosphorStyleQmlplugin)
endif()
# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════
#
# The shared library, the STATIC QML module and its plugin, in one package, so a
# program that links an installed phosphor-shell-libs links the same static
# plugin as a program that adds the tree. The package config finds what the
# two link (cmake/PhosphorShellLibsQml.cmake).

phosphor_install_targets(TARGETS PhosphorShellNotifications EXPORT PhosphorShellNotificationsTargets)

phosphor_install_devel(FILES
    include/PhosphorShellNotifications/NotificationRulesModel.h
    ${CMAKE_CURRENT_BINARY_DIR}/include/PhosphorShellNotifications/phosphorshellnotifications_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShellNotifications
)

phosphor_shell_libs_install_qml_package(PhosphorShellNotificationsQml
    PACKAGE PhosphorShellNotifications
    VERSION ${PHOSPHORSHELLNOTIFICATIONS_VERSION}
    QT_COMPONENTS Core Gui Qml Quick QuickShapes QuickControls2
    PACKAGES PhosphorFsLoader PhosphorDesign PhosphorStyle PhosphorTheme PhosphorShellWidgets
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
