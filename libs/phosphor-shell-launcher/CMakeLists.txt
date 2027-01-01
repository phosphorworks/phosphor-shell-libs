# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellLauncher, the launcher's C++ core.
#
# What the spotlight surface needs that is not UI: the fzf-compatible
# fuzzy matcher, the .desktop entry parser and scanner, and the built-in
# ILauncherProvider implementations (apps, calculator, command, windows,
# clipboard, emoji). The QML surface (Phosphor.Launcher) is a separate
# module in this same directory so a plugin author can link the core
# without the UI.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSHELLLAUNCHER_VERSION "0.1.0")

# The Qt floor this library requires AND advertises in its generated
# PhosphorShellLauncherConfig.cmake. Taken from the top-level QT_MIN_VERSION when built in-tree so
# the two cannot drift, with its own value for a STANDALONE build, where that
# variable does not exist. The fallback is not optional: the Config template
# substitutes this, and an undefined variable expands to nothing and ships a config
# whose find_dependency(Qt6 ...) carries no version floor at all.
if(DEFINED QT_MIN_VERSION)
    set(PHOSPHORSHELLLAUNCHER_QT_MIN ${QT_MIN_VERSION})
else()
    set(PHOSPHORSHELLLAUNCHER_QT_MIN "6.11.0")
endif()

if(NOT PROJECT_VERSION)
    project(PhosphorShellLauncher VERSION ${PHOSPHORSHELLLAUNCHER_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

include(GenerateExportHeader)

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

# Gui is needed for QGuiApplication::clipboard() in the calculator and
# emoji providers and QIcon::hasThemeIcon() in AppStripModel. DBus is for the
# apps that start over D-Bus. Everything
# else (matcher, parser, model, the other providers) is Core, and all Gui
# call sites degrade cleanly under a plain QCoreApplication so tests run
# headless. No Quick / Qml: the surface is a separate module.
find_package(Qt6 ${PHOSPHORSHELLLAUNCHER_QT_MIN} REQUIRED COMPONENTS Core DBus Gui)

# The provider contract (ILauncherProvider / ILauncherProviderFactory) lives
# in phosphor-registry.
if(NOT TARGET PhosphorRegistry::PhosphorRegistry)
    find_package(PhosphorRegistry CONFIG REQUIRED)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Core library
# ═══════════════════════════════════════════════════════════════════════════════

set(phosphorshelllauncher_public_HDRS
    include/PhosphorShellLauncher/AppCatalog.h
    include/PhosphorShellLauncher/AppStripModel.h
    include/PhosphorShellLauncher/FuzzyMatcher.h
    include/PhosphorShellLauncher/DesktopEntry.h
    include/PhosphorShellLauncher/LauncherModel.h
    include/PhosphorShellLauncher/PreparedStart.h
    # The built-in ILauncherProvider implementations.
    include/PhosphorShellLauncher/ActionsProvider.h
    include/PhosphorShellLauncher/AppsProvider.h
    include/PhosphorShellLauncher/CalculatorProvider.h
    include/PhosphorShellLauncher/CommandProvider.h
    include/PhosphorShellLauncher/ClipboardProvider.h
    include/PhosphorShellLauncher/EmojiProvider.h
    include/PhosphorShellLauncher/WindowsProvider.h
)

set(phosphorshelllauncher_SRCS
    src/appcatalog.cpp
    src/appstripmodel.cpp
    src/fuzzymatcher.cpp
    src/fuzzyinternal_p.h
    src/desktopentry.cpp
    src/launchermodel.cpp
    src/actionsprovider.cpp
    src/appsprovider.cpp
    src/calculatorprovider.cpp
    src/commandprovider.cpp
    src/clipboardprovider.cpp
    src/emojidata_p.h
    src/emojidata_p.cpp
    src/emojiprovider.cpp
    src/windowsprovider.cpp
    src/launchhelpers.cpp
    src/launchhelpers_p.h
    src/lookupthread.cpp
    src/lookupthread_p.h
    src/preparedstart.cpp
    src/preparedstart_p.h
)

if(NOT COMMAND phosphor_install_targets)
    # Configured on its own: the install functions come with phosphor-libs.
    find_package(PhosphorPaths REQUIRED)
endif()
# The reader of the Exec line and the start of an app. The parent adds it, or
# this library does when it is configured on its own.
if(NOT TARGET PhosphorDesktopLaunch)
    add_subdirectory(../phosphor-desktop-launch phosphor-desktop-launch)
endif()
# The order of the names. The parent adds it, or this library does when it is
# configured on its own.
if(NOT TARGET PhosphorNameOrder)
    add_subdirectory(../phosphor-name-order phosphor-name-order)
endif()
add_library(PhosphorShellLauncher SHARED
    ${phosphorshelllauncher_public_HDRS}
    ${phosphorshelllauncher_SRCS}
)
add_library(PhosphorShellLauncher::PhosphorShellLauncher ALIAS PhosphorShellLauncher)

generate_export_header(PhosphorShellLauncher
    BASE_NAME PHOSPHORSHELLLAUNCHER
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/include/PhosphorShellLauncher/phosphorshelllauncher_export.h
)

if(NOT DEFINED KDE_INSTALL_INCLUDEDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_INCLUDEDIR ${CMAKE_INSTALL_INCLUDEDIR})
endif()

if(NOT DEFINED KDE_INSTALL_LIBDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_LIBDIR ${CMAKE_INSTALL_LIBDIR})
endif()

if(NOT DEFINED KDE_INSTALL_BINDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_BINDIR ${CMAKE_INSTALL_BINDIR})
endif()

target_include_directories(PhosphorShellLauncher
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
)

target_compile_features(PhosphorShellLauncher PUBLIC cxx_std_23)

target_link_libraries(PhosphorShellLauncher
    PUBLIC
        Qt6::Core
        PhosphorRegistry::PhosphorRegistry
    PRIVATE
        # Gui is needed for QGuiApplication::clipboard() in the calculator and
        # emoji providers and QIcon::hasThemeIcon() in AppStripModel. No public
        # header names a QtGui type, so keeping it PRIVATE avoids leaking the
        # dependency to every consumer of this library.
        Qt6::Gui
        # DBus: an app with no Exec starts over D-Bus.
        Qt6::DBus
        PhosphorDesktopLaunch
        PhosphorNameOrder
)

set_target_properties(PhosphorShellLauncher PROPERTIES
    VERSION ${PHOSPHORSHELLLAUNCHER_VERSION}
    SOVERSION 0
    # Match every sibling shared library in the tree: hide by default so the
    # EXPORT macro on the public types is load-bearing rather than decorative,
    # and keep the sources in separate translation units.
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    UNITY_BUILD OFF
)

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════
#
# phosphor-shell links this library and is itself installed, so without these
# rules an installed shell has a DT_NEEDED on a libPhosphorShellLauncher.so.0
# that lands nowhere. The QML module below is STATIC and correctly installs
# nothing, since it rides inside the binary.

phosphor_install_targets(TARGETS PhosphorShellLauncher EXPORT PhosphorShellLauncherTargets)
if(COMMAND phosphor_install_notice AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../LICENSES/Unicode-3.0.txt")
    phosphor_install_notice("${CMAKE_CURRENT_SOURCE_DIR}/../../LICENSES/Unicode-3.0.txt" RENAME LICENSE.Unicode-3.0)
endif()

phosphor_install_devel(FILES ${phosphorshelllauncher_public_HDRS}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShellLauncher
)
phosphor_install_devel(FILES ${CMAKE_CURRENT_BINARY_DIR}/include/PhosphorShellLauncher/phosphorshelllauncher_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShellLauncher
)

phosphor_install_devel(EXPORT PhosphorShellLauncherTargets
    FILE PhosphorShellLauncherTargets.cmake
    NAMESPACE PhosphorShellLauncher::
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorShellLauncher
)

include(CMakePackageConfigHelpers)
phosphor_static_qml_import_dir(PHOSPHOR_STATIC_QML_IMPORT_DIR)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PhosphorShellLauncherConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellLauncherConfig.cmake"
    INSTALL_DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorShellLauncher
    PATH_VARS PHOSPHOR_STATIC_QML_IMPORT_DIR
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellLauncherConfigVersion.cmake"
    VERSION ${PHOSPHORSHELLLAUNCHER_VERSION}
    COMPATIBILITY SameMajorVersion
)
phosphor_install_devel(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellLauncherConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellLauncherConfigVersion.cmake"
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorShellLauncher
)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC: the Phosphor.Launcher surface
# ═══════════════════════════════════════════════════════════════════════════════
#
# Launcher, LauncherEmojiGrid and LauncherResultRow over the core. Kept a
# separate target so a host can link the core (providers, model) without
# the UI, and so the core stays free of Quick.

find_package(Qt6 ${PHOSPHORSHELLLAUNCHER_QT_MIN} REQUIRED COMPONENTS Qml Quick QuickShapes)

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

set(_phosphor_launcher_qml_files
    qml/Phosphor/Launcher/Launcher.qml
    qml/Phosphor/Launcher/LauncherAppIcon.qml
    qml/Phosphor/Launcher/LauncherEmojiGrid.qml
    qml/Phosphor/Launcher/LauncherResultRow.qml
)

# Pin each QML file's resource alias to its basename so import resolution
# doesn't see a doubled path segment. Same pattern as the sibling libs.
foreach(_qml_file IN LISTS _phosphor_launcher_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

set(_phosphor_launcher_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_launcher_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

qt_add_qml_module(PhosphorShellLauncherQml
    URI Phosphor.Launcher
    VERSION 1.0
    STATIC
    ${_phosphor_launcher_import_paths}
    # DEPENDENCIES, never IMPORTS: IMPORTS injects a module's unqualified
    # type names into every file here, which can shadow the Phosphor.Theme
    # singleton. Same rule as the other shell surface modules.
    DEPENDENCIES
        Phosphor.Design
        Phosphor.Theme
        Phosphor.Widgets
        QtQuick.Layouts
    SOURCES
        src/phosphorshelllauncher_qml_plugin.cpp
    QML_FILES ${_phosphor_launcher_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Launcher
)

add_library(PhosphorShellLauncher::PhosphorShellLauncherQml ALIAS PhosphorShellLauncherQml)

target_compile_features(PhosphorShellLauncherQml PUBLIC cxx_std_23)

target_link_libraries(PhosphorShellLauncherQml
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        # No Qt6::QuickShapes here, matching the bar: this module's own QML
        # imports no QtQuick.Shapes. The Shape comes from PhosphorRipple in
        # phosphor-shell-widgets, whose target links QuickShapes and
        # propagates it. The find_package above still runs in this scope so
        # the static plugin's dependency walk resolves the target without a
        # configure warning.
        PhosphorShellLauncher::PhosphorShellLauncher
)

if(TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    target_link_libraries(PhosphorShellLauncherQml PUBLIC PhosphorShellWidgets::PhosphorShellWidgetsQml)
endif()
if(TARGET PhosphorShellWidgetsQmlplugin)
    target_link_libraries(PhosphorShellLauncherQml PUBLIC PhosphorShellWidgetsQmlplugin)
endif()
if(TARGET PhosphorTheme::PhosphorThemeQml)
    target_link_libraries(PhosphorShellLauncherQml PUBLIC PhosphorTheme::PhosphorThemeQml)
endif()
if(TARGET PhosphorThemeQmlplugin)
    target_link_libraries(PhosphorShellLauncherQml PUBLIC PhosphorThemeQmlplugin)
endif()
if(TARGET PhosphorDesign::PhosphorDesignQml)
    target_link_libraries(PhosphorShellLauncherQml PUBLIC PhosphorDesign::PhosphorDesignQml)
endif()
if(TARGET PhosphorDesignQmlplugin)
    target_link_libraries(PhosphorShellLauncherQml PUBLIC PhosphorDesignQmlplugin)
endif()

# The STATIC QML module and its plugin, in the export set of the C++ core
# above, so a program that links the installed package links the same static
# plugin as a program that adds the tree.
phosphor_install_static_qml_module(PhosphorShellLauncherQml EXPORT PhosphorShellLauncherTargets)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellLauncher" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
