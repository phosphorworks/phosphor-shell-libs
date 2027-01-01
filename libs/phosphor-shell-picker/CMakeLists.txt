# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellPicker, the Phosphor.Picker appearance workspace and wallpaper
# surface. C++ services handle candidate scanning, debounced wallpaper
# retinting with restore snapshots, preset palettes, and the appearance library,
# while the QML types provide AppearanceWorkspace and WallpaperSurface. Built as one
# STATIC QML module, the way phosphor-theme compiles its C++ into
# Phosphor.Theme, so the types register through QML_ELEMENT and the tests link
# the same target.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSHELLPICKER_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellPicker VERSION ${PHOSPHORSHELLPICKER_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes)

# The library drives PaletteGenerator and PaletteStore from Phosphor.Theme.
if(NOT TARGET PhosphorTheme::PhosphorTheme)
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
# The palette store sits in the app's data folder (RetintController,
# ThemePresets).
if(NOT TARGET PhosphorPaths::PhosphorPaths)
    find_package(PhosphorPaths CONFIG REQUIRED)
endif()

qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC, C++ types included
# ═══════════════════════════════════════════════════════════════════════════════

set(_phosphor_picker_sources
    src/pickercore.h
    src/pickercore.cpp
    include/PhosphorShellPicker/AppearanceLibrary.h
    src/appearancelibrary.cpp
    src/appearancepresets.cpp
    include/PhosphorShellPicker/WallpaperCandidates.h
    include/PhosphorShellPicker/RetintController.h
    include/PhosphorShellPicker/ThemePresets.h
    src/wallpapercandidates.cpp
    src/retintcontroller.cpp
    src/themepresets.cpp
    src/phosphorshellpicker_qml_plugin.cpp
)

set(_phosphor_picker_qml_files
    qml/Phosphor/Picker/AppearanceWorkspace.qml
    qml/Phosphor/Picker/AppearanceWallpaper.qml
    qml/Phosphor/Picker/AppearanceStyle.qml
    qml/Phosphor/Picker/AppearancePalettes.qml
    qml/Phosphor/Picker/AppearanceBar.qml
    qml/Phosphor/Picker/AppearanceDock.qml
    qml/Phosphor/Picker/AppearancePresets.qml
    qml/Phosphor/Picker/AppearanceDialogs.qml
    qml/Phosphor/Picker/LookText.qml
    qml/Phosphor/Picker/LookChoice.qml
    qml/Phosphor/Picker/LookSegmented.qml
    qml/Phosphor/Picker/LookField.qml
    qml/Phosphor/Picker/LookRange.qml
    qml/Phosphor/Picker/LookTip.qml
    qml/Phosphor/Picker/LookToggle.qml
    qml/Phosphor/Picker/LookCard.qml
    qml/Phosphor/Picker/LookNav.qml
    qml/Phosphor/Picker/LookMaterials.qml
    qml/Phosphor/Picker/LookSwatches.qml
    qml/Phosphor/Picker/LookPicture.qml
    qml/Phosphor/Picker/LookScreens.qml
    qml/Phosphor/Picker/LookImage.qml
    qml/Phosphor/Picker/WallpaperSurface.qml
)

# Pin each QML file's resource alias to its basename so import resolution
# doesn't see a doubled path segment. Same pattern as the sibling libs.
foreach(_qml_file IN LISTS _phosphor_picker_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

# The pages use the surfaces and the controls of the design language.
set(_phosphor_picker_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_picker_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

# The order of the names. The parent adds it, or this library does when it is
# configured on its own.
if(NOT TARGET PhosphorNameOrder)
    add_subdirectory(../phosphor-name-order phosphor-name-order)
endif()
qt_add_qml_module(PhosphorShellPickerQml
    URI Phosphor.Picker
    VERSION 1.0
    STATIC
    ${_phosphor_picker_import_paths}
    # DEPENDENCIES, never IMPORTS: IMPORTS injects unqualified type names
    # into every file here. Same rule as the launcher and the bar.
    DEPENDENCIES
        Phosphor.Design
        Phosphor.Shell
        Phosphor.Style
        Phosphor.Theme
        Phosphor.Widgets
        QtQuick.Layouts
    SOURCES ${_phosphor_picker_sources}
    QML_FILES ${_phosphor_picker_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Picker
)

# The collection is materialized once into the user's durable image library.
qt_add_resources(PhosphorShellPickerQml appearance_wallpapers
    PREFIX "/phosphor/appearance/wallpapers"
    BASE "wallpapers"
    FILES wallpapers/spectrum.svg wallpapers/iris.svg wallpapers/dunes.svg wallpapers/tide.svg wallpapers/moss.svg wallpapers/graphite.svg wallpapers/linen.svg wallpapers/alpine.png
)

add_library(PhosphorShellPicker::PhosphorShellPickerQml ALIAS PhosphorShellPickerQml)

target_compile_features(PhosphorShellPickerQml PUBLIC cxx_std_23)

target_include_directories(PhosphorShellPickerQml
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
    PRIVATE
        # Qt 6.10+ qmltyperegistrar emits basename #includes in the generated
        # *_qmltyperegistrations.cpp; the header subdirectory must be on the
        # path. Unity builds masked this by batching the generated TU with
        # sources that already include the headers.
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/PhosphorShellPicker>
)

target_link_libraries(PhosphorShellPickerQml
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        PhosphorTheme::PhosphorTheme
    PRIVATE
        PhosphorPaths::PhosphorPaths
        # Not installed, so the export must not name it.
        $<BUILD_INTERFACE:PhosphorNameOrder>
)

if(TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    target_link_libraries(PhosphorShellPickerQml PUBLIC PhosphorShellWidgets::PhosphorShellWidgetsQml)
endif()
if(TARGET PhosphorShellWidgetsQmlplugin)
    target_link_libraries(PhosphorShellPickerQml PUBLIC PhosphorShellWidgetsQmlplugin)
endif()
foreach(_target PhosphorDesign::PhosphorDesignQml PhosphorDesignQmlplugin PhosphorStyle::PhosphorStyleQml
                PhosphorStyleQmlplugin)
    if(TARGET ${_target})
        target_link_libraries(PhosphorShellPickerQml PUBLIC ${_target})
    endif()
endforeach()
if(TARGET PhosphorTheme::PhosphorThemeQml)
    target_link_libraries(PhosphorShellPickerQml PUBLIC PhosphorTheme::PhosphorThemeQml)
endif()
if(TARGET PhosphorThemeQmlplugin)
    target_link_libraries(PhosphorShellPickerQml PUBLIC PhosphorThemeQmlplugin)
endif()
# The Phosphor.Shell module + registrar: WallpaperSurface is a PanelWindow,
# so `import Phosphor.Shell` must resolve wherever the picker is linked.
if(TARGET PhosphorShell::PhosphorShellQml)
    target_link_libraries(PhosphorShellPickerQml PUBLIC PhosphorShell::PhosphorShellQml)
endif()
if(TARGET PhosphorShellQmlplugin)
    target_link_libraries(PhosphorShellPickerQml PUBLIC PhosphorShellQmlplugin)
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
    include/PhosphorShellPicker/AppearanceLibrary.h
    include/PhosphorShellPicker/RetintController.h
    include/PhosphorShellPicker/ThemePresets.h
    include/PhosphorShellPicker/WallpaperCandidates.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShellPicker
)

phosphor_shell_libs_install_qml_package(PhosphorShellPickerQml
    PACKAGE PhosphorShellPicker
    VERSION ${PHOSPHORSHELLPICKER_VERSION}
    QT_COMPONENTS Core Gui Qml Quick
    PACKAGES PhosphorPaths PhosphorTheme PhosphorDesign PhosphorStyle PhosphorShellWidgets PhosphorShell
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellPicker" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
