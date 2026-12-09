# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShell — QML shell infrastructure for Phosphor-based desktop shells.
#
# Provides the shell lifecycle (XDG config discovery, QML engine management)
# and user-facing QML types (PanelWindow) that create layer-shell surfaces.

cmake_minimum_required(VERSION 3.16)

set(PHOSPHORSHELL_VERSION "0.1.0")

# The Qt floor this library requires AND advertises in its generated
# PhosphorShellConfig.cmake. Taken from the top-level QT_MIN_VERSION when built in-tree so
# the two cannot drift, with its own value for a STANDALONE build, where that
# variable does not exist. The fallback is not optional: the Config template
# substitutes this, and an undefined variable expands to nothing and ships a config
# whose find_dependency(Qt6 ...) carries no version floor at all.
if(DEFINED QT_MIN_VERSION)
    set(PHOSPHORSHELL_QT_MIN ${QT_MIN_VERSION})
else()
    set(PHOSPHORSHELL_QT_MIN "6.11.0")
endif()

if(NOT PROJECT_VERSION)
    project(PhosphorShell VERSION ${PHOSPHORSHELL_VERSION} LANGUAGES C CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

include(GenerateExportHeader)

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

find_package(Qt6 ${PHOSPHORSHELL_QT_MIN} REQUIRED COMPONENTS Core Gui Quick Qml WaylandClient)

# Qt 6.5+ resource-prefix policy. NEW = use `:/qt/qml/` as the QML
# module resource prefix. Mirrors the same opt-in phosphor-theme's
# CMakeLists.txt does; required so qt_add_qml_module below produces
# resource URLs that match the module URI cleanly.
if(COMMAND qt_policy)
    qt_policy(SET QTP0001 NEW)
endif()
if(NOT TARGET Qt6::WaylandClientPrivate)
    find_package(Qt6WaylandClientPrivate REQUIRED)
endif()

if(NOT TARGET PhosphorPaths::PhosphorPaths)
    find_package(PhosphorPaths CONFIG REQUIRED)
endif()
if(NOT TARGET PhosphorLayer::PhosphorLayer)
    find_package(PhosphorLayer CONFIG REQUIRED)
endif()
if(NOT TARGET PhosphorRendering::PhosphorRendering)
    find_package(PhosphorRendering CONFIG REQUIRED)
endif()
if(NOT TARGET PhosphorShaders::PhosphorShaders)
    find_package(PhosphorShaders CONFIG REQUIRED)
endif()
if(NOT TARGET PhosphorWayland::PhosphorWayland)
    find_package(PhosphorWayland CONFIG REQUIRED)
endif()
# ext-workspace-v1 (wayland-protocols staging), vendored under protocols/ like
# phosphor-wayland's: the Workspaces backend binds it from its own registry.
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
set(_phosphorshell_proto_dir ${CMAKE_CURRENT_SOURCE_DIR}/protocols)
set(_phosphorshell_gen_dir ${CMAKE_CURRENT_BINARY_DIR}/generated-protocols)
file(MAKE_DIRECTORY ${_phosphorshell_gen_dir})
add_custom_command(
    OUTPUT ${_phosphorshell_gen_dir}/ext-workspace-v1-client-protocol.h
           ${_phosphorshell_gen_dir}/ext-workspace-v1-protocol.c
    COMMAND ${WAYLAND_SCANNER} client-header
            ${_phosphorshell_proto_dir}/ext-workspace-v1.xml
            ${_phosphorshell_gen_dir}/ext-workspace-v1-client-protocol.h
    COMMAND ${WAYLAND_SCANNER} private-code
            ${_phosphorshell_proto_dir}/ext-workspace-v1.xml
            ${_phosphorshell_gen_dir}/ext-workspace-v1-protocol.c
    DEPENDS ${_phosphorshell_proto_dir}/ext-workspace-v1.xml
    COMMENT "PhosphorShell: generating ext-workspace-v1 protocol code"
)

# Sibling Phosphor libraries this one links. Each lookup is GUARDED rather than
# unconditional: in-tree the parent add_subdirectory()s the sibling before this
# directory, so its ALIAS target already exists and the find_package is skipped.
# A STANDALONE configure (the project() guard above says this directory supports
# one) has no such target, and without these it failed at target_link_libraries
# with "links to X::X but the target was not found".

# the D-Bus contract types
if(NOT TARGET PhosphorProtocol::PhosphorProtocol)
    find_package(PhosphorProtocol CONFIG REQUIRED)
endif()

# the layout-file contract (zone JSON keys, fixed-geometry units)
if(NOT TARGET PhosphorLayoutApi::PhosphorLayoutApi)
    find_package(PhosphorLayoutApi CONFIG REQUIRED)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Public Headers
# ═══════════════════════════════════════════════════════════════════════════════

set(phosphorshell_public_HDRS
    include/PhosphorShell/PhosphorShell.h
    include/PhosphorShell/ShellLoader.h
    include/PhosphorShell/ShellEngine.h
    include/PhosphorShell/PanelWindow.h
    include/PhosphorShell/PerScreenPanels.h
    include/PhosphorShell/PopupWindow.h
    include/PhosphorShell/ScreenModel.h
    include/PhosphorShell/ShellGlobal.h
    include/PhosphorShell/Variants.h
    include/PhosphorShell/Process.h
    include/PhosphorShell/PersistentProperties.h
    include/PhosphorShell/QmlRegistration.h
    include/PhosphorShell/Environment.h
    include/PhosphorShell/FileView.h
    include/PhosphorShell/FloatingWindow.h
    include/PhosphorShell/LazyLoader.h
    include/PhosphorShell/Toplevels.h
    include/PhosphorShell/Workspaces.h
    include/PhosphorShell/PlacementMap.h
    include/PhosphorShell/PlacementMapParser.h
    include/PhosphorShell/WallpaperService.h
    include/PhosphorShell/SystemClock.h
    include/PhosphorShell/SystemUsage.h
    include/PhosphorShell/SystemStats.h
    include/PhosphorShell/SystemStatsReader.h
)

# ═══════════════════════════════════════════════════════════════════════════════
# Library Sources
# ═══════════════════════════════════════════════════════════════════════════════

set(phosphorshell_SRCS
    src/shellloader.cpp
    src/shellengine.cpp
    src/qmlregistration.cpp
    src/shellengine_watcher.cpp
    src/panelwindow.cpp
    src/perscreenpanels.cpp
    src/popupwindow.cpp
    src/screenmodel.cpp
    src/shellglobal.cpp
    src/variants.cpp
    src/process.cpp
    src/persistentproperties.cpp
    src/environment.cpp
    src/fileview.cpp
    src/floatingwindow.cpp
    src/lazyloader.cpp
    src/toplevels.cpp
    src/workspaces.cpp
    src/workspacebackend_p.h
    src/workspacestate_p.h
    src/workspacestate.cpp
    src/extworkspaceclient_p.h
    src/extworkspaceclient.cpp
    ${_phosphorshell_gen_dir}/ext-workspace-v1-client-protocol.h
    ${_phosphorshell_gen_dir}/ext-workspace-v1-protocol.c
    src/placementmap.cpp
    src/placementmap_actions.cpp
    src/placementmap_desktop.cpp
    src/placementmap_fetch.cpp
    src/placementmapparser.cpp
    src/wallpaperservice.cpp
    src/systemclock.cpp
    src/systemusage.cpp
    src/systemstats.cpp
    src/systemstatsreader.cpp
    src/systemstatsgpu.cpp
    src/systemstatsgpu_p.h
)

# ═══════════════════════════════════════════════════════════════════════════════
# Main Shared Library
# ═══════════════════════════════════════════════════════════════════════════════

if(NOT COMMAND phosphor_install_targets)
    # Configured on its own: the install functions come with phosphor-libs.
    find_package(PhosphorPaths REQUIRED)
endif()
add_library(PhosphorShell SHARED
    ${phosphorshell_public_HDRS}
    ${phosphorshell_SRCS}
)

add_library(PhosphorShell::PhosphorShell ALIAS PhosphorShell)

generate_export_header(PhosphorShell
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/PhosphorShell/phosphorshell_export.h
    EXPORT_MACRO_NAME PHOSPHORSHELL_EXPORT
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

target_include_directories(PhosphorShell
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
    PRIVATE
        # The generated ext-workspace-v1 client header.
        ${_phosphorshell_gen_dir}
)

target_compile_features(PhosphorShell PUBLIC cxx_std_20)

target_link_libraries(PhosphorShell
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::Qml
        PhosphorLayer::PhosphorLayer
        # PUBLIC, not PRIVATE: PlacementMap.h is an installed header and takes
        # PhosphorProtocol::WindowStateList by reference in applyDesktopWindows,
        # so every consumer of that header needs the include dirs. Private here
        # builds the library itself (its own sources see the dirs) but breaks
        # any target that only links PhosphorShell — which is how the
        # placementmapparser test failed in CI while a warm local tree passed.
        PhosphorProtocol::PhosphorProtocol
        PhosphorRendering::PhosphorRendering
        PhosphorShaders::PhosphorShaders
        PhosphorWayland::PhosphorWayland
    PRIVATE
        # PlacementMap: JSON zone keys and D-Bus for the placement engine's
        # geometry feed.
        PhosphorLayoutApi::PhosphorLayoutApi
        Qt6::DBus
        # WaylandClient + private headers needed by popupwindow.cpp to call
        # xdg_popup.reposition directly. Qt's xdg-shell client plugin owns
        # the xdg_popup proxy lifecycle, but reposition is just a stateless
        # request on the same proxy — same approach quickshell uses
        # (src/wayland/popupanchor.cpp). floatingwindow.cpp sets the app_id
        # of one window, which no public API does. WaylandClient also brings
        # libwayland-client, which the ext-workspace-v1 client binds with.
        Qt6::WaylandClient
        Qt6::WaylandClientPrivate
        # Where the app's shell tree and wallpaper store live (ShellLoader,
        # ShellEngine); no public header names it.
        PhosphorPaths::PhosphorPaths
)

set_target_properties(PhosphorShell PROPERTIES
    VERSION ${PHOSPHORSHELL_VERSION}
    SOVERSION 0
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC
# ═══════════════════════════════════════════════════════════════════════════════
#
# First QML-side surface from phosphor-shell. URI Phosphor.Shell. Hosts
# `PerScreen.qml` — a reset-aware Instantiator wrapper around
# ScreenModel that keys delegates on QScreen* identity so hot-plug
# doesn't tear down delegates for surviving screens. Mirrors the
# Phosphor.Theme / Phosphor.Popout split: separate static QML module
# target, alias under `PhosphorShell::PhosphorShellQml`.

set(_phosphor_shell_qml_files
    qml/Phosphor/Shell/PerScreen.qml
)

# Pin each QML file's resource alias to its basename so the resource URL
# matches the module URI cleanly. Without this, qt_add_qml_module nests
# the file's source-relative path under the URI path, producing URLs
# like `qrc:/qt/qml/Phosphor/Shell/qml/Phosphor/Shell/PerScreen.qml` —
# the doubled path breaks intra-module type resolution.
foreach(_qml_file IN LISTS _phosphor_shell_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here: Qt adds <target>_autogen/include to each
# sub-target's -I list, but when a module carries no Q_OBJECT sources AUTOMOC
# never creates that directory (and --clean-first deletes it), so cc1plus
# warns on a Qt-managed scratch path.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

qt_add_qml_module(PhosphorShellQml
    URI Phosphor.Shell
    VERSION 1.0
    STATIC
    QML_FILES ${_phosphor_shell_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Shell
)

add_library(PhosphorShell::PhosphorShellQml ALIAS PhosphorShellQml)

target_compile_features(PhosphorShellQml PUBLIC cxx_std_20)

target_link_libraries(PhosphorShellQml
    PUBLIC
        PhosphorShell::PhosphorShell
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
)

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════

phosphor_install_targets(TARGETS PhosphorShell EXPORT PhosphorShellTargets)

phosphor_install_devel(FILES ${phosphorshell_public_HDRS}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShell
)
phosphor_install_devel(FILES ${CMAKE_CURRENT_BINARY_DIR}/PhosphorShell/phosphorshell_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShell
)

phosphor_install_devel(EXPORT PhosphorShellTargets
    FILE PhosphorShellTargets.cmake
    NAMESPACE PhosphorShell::
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorShell
)

# The STATIC QML module PhosphorShellQml and its plugin, in the export set of
# the C++ core, so a program that links the installed package links the same
# static plugin as a program that adds the tree.
phosphor_install_static_qml_module(PhosphorShellQml EXPORT PhosphorShellTargets)

include(CMakePackageConfigHelpers)
phosphor_static_qml_import_dir(PHOSPHOR_STATIC_QML_IMPORT_DIR)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PhosphorShellConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellConfig.cmake"
    INSTALL_DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorShell
    PATH_VARS PHOSPHOR_STATIC_QML_IMPORT_DIR
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellConfigVersion.cmake"
    VERSION ${PHOSPHORSHELL_VERSION}
    COMPATIBILITY SameMajorVersion
)
phosphor_install_devel(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellConfigVersion.cmake"
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorShell
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShell" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
