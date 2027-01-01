# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorServiceClipboard: a clipboard-history service for Phosphor-based
# desktop shells. It watches the
# session's clipboard through phosphor-wayland's data-control client, keeps a
# de-duplicated, capped, on-disk history, and can re-apply any entry. It is the
# policy / history / persistence layer over the raw ClipboardDevice primitive;
# phosphor-wayland is wrapped privately and does not appear in the public link
# interface.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSERVICECLIPBOARD_VERSION "0.1.0")

# The Qt floor this library requires AND advertises in its generated
# PhosphorServiceClipboardConfig.cmake. Taken from the top-level QT_MIN_VERSION when built in-tree so
# the two cannot drift, with its own value for a STANDALONE build, where that
# variable does not exist. The fallback is not optional: the Config template
# substitutes this, and an undefined variable expands to nothing and ships a config
# whose find_dependency(Qt6 ...) carries no version floor at all.
if(DEFINED QT_MIN_VERSION)
    set(PHOSPHORSERVICECLIPBOARD_QT_MIN ${QT_MIN_VERSION})
else()
    set(PHOSPHORSERVICECLIPBOARD_QT_MIN "6.11.0")
endif()

if(NOT PROJECT_VERSION)
    project(PhosphorServiceClipboard VERSION ${PHOSPHORSERVICECLIPBOARD_VERSION} LANGUAGES CXX)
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
# Core / Qml: the QObject + QML surface. PhosphorWayland is the backend; it is
# PRIVATE because the data-control client (ClipboardDevice) is used inside the
# .cpp and never appears in the public headers, so consumers neither include nor
# link phosphor-wayland.
find_package(Qt6 ${PHOSPHORSERVICECLIPBOARD_QT_MIN} REQUIRED COMPONENTS Core Qml)

# phosphor-wayland is an in-tree sibling under BUILD_PHOSPHOR_SHELL; only
# find_package it when building this lib stand-alone.
if(NOT TARGET PhosphorPaths::PhosphorPaths)
    find_package(PhosphorPaths CONFIG REQUIRED)
endif()
if(NOT TARGET PhosphorWayland::PhosphorWayland)
    find_package(PhosphorWayland REQUIRED)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Library
# ═══════════════════════════════════════════════════════════════════════════════

set(phosphorserviceclipboard_public_HDRS
    include/PhosphorServiceClipboard/PhosphorServiceClipboard.h
    include/PhosphorServiceClipboard/QmlRegistration.h
    include/PhosphorServiceClipboard/ClipboardFormats.h
    include/PhosphorServiceClipboard/ClipboardHistoryStore.h
    include/PhosphorServiceClipboard/ClipboardService.h
)

set(phosphorserviceclipboard_SRCS
    src/qmlregistration.cpp
    src/clipboardformats.cpp
    src/clipboardservice.cpp
    src/iclipboardsource.cpp
    src/clipboardhistorystore.cpp
    src/clipboardhistorymodel.cpp
    src/clipboardstore.cpp
    src/waylandclipboardsource.cpp
)

if(NOT COMMAND phosphor_install_targets)
    # Configured on its own: the install functions come with phosphor-libs.
    find_package(PhosphorPaths REQUIRED)
endif()
add_library(PhosphorServiceClipboard SHARED
    ${phosphorserviceclipboard_public_HDRS}
    ${phosphorserviceclipboard_SRCS}
)

add_library(PhosphorServiceClipboard::PhosphorServiceClipboard ALIAS PhosphorServiceClipboard)

generate_export_header(PhosphorServiceClipboard
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceClipboard/phosphorserviceclipboard_export.h
    EXPORT_MACRO_NAME PHOSPHORSERVICECLIPBOARD_EXPORT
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

target_include_directories(PhosphorServiceClipboard
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
)

target_compile_features(PhosphorServiceClipboard PUBLIC cxx_std_23)

target_link_libraries(PhosphorServiceClipboard
    PUBLIC
        Qt6::Core
        Qt6::Qml
    PRIVATE
        # The history's directory, a shared tree of the suite (ClipboardStore).
        PhosphorPaths::PhosphorPaths
        PhosphorWayland::PhosphorWayland
)

set_target_properties(PhosphorServiceClipboard PROPERTIES
    VERSION ${PHOSPHORSERVICECLIPBOARD_VERSION}
    SOVERSION 0
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    UNITY_BUILD OFF
)

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════

phosphor_install_targets(TARGETS PhosphorServiceClipboard EXPORT PhosphorServiceClipboardTargets)

phosphor_install_devel(FILES ${phosphorserviceclipboard_public_HDRS}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceClipboard
)
phosphor_install_devel(FILES ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceClipboard/phosphorserviceclipboard_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceClipboard
)

phosphor_install_devel(EXPORT PhosphorServiceClipboardTargets
    FILE PhosphorServiceClipboardTargets.cmake
    NAMESPACE PhosphorServiceClipboard::
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceClipboard
)

include(CMakePackageConfigHelpers)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PhosphorServiceClipboardConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceClipboardConfig.cmake"
    INSTALL_DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceClipboard
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceClipboardConfigVersion.cmake"
    VERSION ${PHOSPHORSERVICECLIPBOARD_VERSION}
    COMPATIBILITY SameMajorVersion
)
phosphor_install_devel(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceClipboardConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceClipboardConfigVersion.cmake"
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceClipboard
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorServiceClipboard" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
