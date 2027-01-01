# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorServiceSession: logind session manager for Phosphor-based desktop
# shells. Surfaces the
# session/power actions (lock, logout, suspend, hibernate, reboot, power-off,
# ...) over org.freedesktop.login1.Manager, manages logind inhibitor locks
# (delay-on-sleep for lock-before-suspend, block-on-keys for shell key
# ownership), and surfaces logind's session + sleep signals. Pure D-Bus on the
# system bus, no ObjectManager (single fixed Manager object). Mirrors the
# Phase-2.4 brightness sibling pattern.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSERVICESESSION_VERSION "0.1.0")

# The Qt floor this library requires AND advertises in its generated
# PhosphorServiceSessionConfig.cmake. Taken from the top-level QT_MIN_VERSION when built in-tree so
# the two cannot drift, with its own value for a STANDALONE build, where that
# variable does not exist. The fallback is not optional: the Config template
# substitutes this, and an undefined variable expands to nothing and ships a config
# whose find_dependency(Qt6 ...) carries no version floor at all.
if(DEFINED QT_MIN_VERSION)
    set(PHOSPHORSERVICESESSION_QT_MIN ${QT_MIN_VERSION})
else()
    set(PHOSPHORSERVICESESSION_QT_MIN "6.11.0")
endif()

if(NOT PROJECT_VERSION)
    project(PhosphorServiceSession VERSION ${PHOSPHORSERVICESESSION_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    set(CMAKE_AUTOMOC ON)
endif()

include(GenerateExportHeader)

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════
#
# Core / Qml: the QObject + QML surface. DBus: SessionHost's injectable
# (connection, service) ctor exposes QDBusConnection in the public header, so
# DBus is PUBLIC. Qt::Gui is deliberately NOT linked (session actions are
# non-visual). PhosphorDBus is PRIVATE: only the .cpp uses PhosphorDBus::Client
# for the logind calls.
find_package(Qt6 ${PHOSPHORSERVICESESSION_QT_MIN} REQUIRED COMPONENTS Core Qml DBus)

# Sibling Phosphor libraries this one links. Each lookup is GUARDED rather than
# unconditional: in-tree the parent add_subdirectory()s the sibling before this
# directory, so its ALIAS target already exists and the find_package is skipped.
# A STANDALONE configure (the project() guard above says this directory supports
# one) has no such target, and without these it failed at target_link_libraries
# with "links to X::X but the target was not found".

# the shared D-Bus service scaffolding
if(NOT TARGET PhosphorDBus::PhosphorDBus)
    find_package(PhosphorDBus CONFIG REQUIRED)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Library
# ═══════════════════════════════════════════════════════════════════════════════

set(phosphorservicesession_public_HDRS
    include/PhosphorServiceSession/PhosphorServiceSession.h
    include/PhosphorServiceSession/QmlRegistration.h
    include/PhosphorServiceSession/SessionHost.h
    include/PhosphorServiceSession/SessionStore.h
)

set(phosphorservicesession_SRCS
    src/qmlregistration.cpp
    src/sessionhost.cpp
    src/sessionstore.cpp
)

if(NOT COMMAND phosphor_install_targets)
    # Configured on its own: the install functions come with phosphor-libs.
    find_package(PhosphorPaths REQUIRED)
endif()
add_library(PhosphorServiceSession SHARED
    ${phosphorservicesession_public_HDRS}
    ${phosphorservicesession_SRCS}
)

add_library(PhosphorServiceSession::PhosphorServiceSession ALIAS PhosphorServiceSession)

generate_export_header(PhosphorServiceSession
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceSession/phosphorservicesession_export.h
    EXPORT_MACRO_NAME PHOSPHORSERVICESESSION_EXPORT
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

target_include_directories(PhosphorServiceSession
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
)

target_compile_features(PhosphorServiceSession PUBLIC cxx_std_23)

target_link_libraries(PhosphorServiceSession
    PUBLIC
        Qt6::Core
        Qt6::Qml
        Qt6::DBus
    PRIVATE
        PhosphorDBus::PhosphorDBus
)

set_target_properties(PhosphorServiceSession PROPERTIES
    VERSION ${PHOSPHORSERVICESESSION_VERSION}
    SOVERSION 0
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    UNITY_BUILD OFF
)

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════

phosphor_install_targets(TARGETS PhosphorServiceSession EXPORT PhosphorServiceSessionTargets)

phosphor_install_devel(FILES ${phosphorservicesession_public_HDRS}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceSession
)
phosphor_install_devel(FILES ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceSession/phosphorservicesession_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceSession
)

phosphor_install_devel(EXPORT PhosphorServiceSessionTargets
    FILE PhosphorServiceSessionTargets.cmake
    NAMESPACE PhosphorServiceSession::
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceSession
)

include(CMakePackageConfigHelpers)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PhosphorServiceSessionConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceSessionConfig.cmake"
    INSTALL_DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceSession
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceSessionConfigVersion.cmake"
    VERSION ${PHOSPHORSERVICESESSION_VERSION}
    COMPATIBILITY SameMajorVersion
)
phosphor_install_devel(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceSessionConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceSessionConfigVersion.cmake"
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceSession
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorServiceSession" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
