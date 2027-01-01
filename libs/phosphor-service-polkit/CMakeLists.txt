# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorServicePolkit: a PolicyKit authentication agent for Phosphor-based
# desktop shells, via the polkit-qt6 binding. polkitd
# calls into the registered agent when an app requests a privileged action, and
# the agent drives the PAM conversation that authenticates the user. polkit-qt6
# is wrapped privately, so it does not appear in the public link interface.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSERVICEPOLKIT_VERSION "0.1.0")

# The Qt floor this library requires AND advertises in its generated
# PhosphorServicePolkitConfig.cmake. Taken from the top-level QT_MIN_VERSION when built in-tree so
# the two cannot drift, with its own value for a STANDALONE build, where that
# variable does not exist. The fallback is not optional: the Config template
# substitutes this, and an undefined variable expands to nothing and ships a config
# whose find_dependency(Qt6 ...) carries no version floor at all.
if(DEFINED QT_MIN_VERSION)
    set(PHOSPHORSERVICEPOLKIT_QT_MIN ${QT_MIN_VERSION})
else()
    set(PHOSPHORSERVICEPOLKIT_QT_MIN "6.11.0")
endif()

if(NOT PROJECT_VERSION)
    project(PhosphorServicePolkit VERSION ${PHOSPHORSERVICEPOLKIT_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

include(GenerateExportHeader)

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════
#
# Core / Qml: the QObject + QML surface. PolkitQt6-1 (Core + Agent) is the
# backend; it is PRIVATE because the polkit-qt types are wrapped inside the .cpp
# (the public PolkitAgent header is a plain QObject with no polkit-qt types), so
# consumers neither include nor link polkit-qt. No Qt Gui type is used, and
# PolkitQt6-1::Agent does not pull Qt6::Gui transitively, so Gui is not a
# dependency. The polkit-qt6 GUI action-button widgets (PolkitQt6-1::Gui) are
# UI, and are NOT linked.
find_package(Qt6 ${PHOSPHORSERVICEPOLKIT_QT_MIN} REQUIRED COMPONENTS Core Qml)
if(CMAKE_PROJECT_NAME STREQUAL "PhosphorServicePolkit")
    qt_standard_project_setup()
endif()
find_package(PolkitQt6-1 REQUIRED)
# For the names of the identities: polkit-qt leaks the text that polkit gives it.
find_package(PkgConfig REQUIRED)
pkg_check_modules(POLKIT_GOBJECT REQUIRED IMPORTED_TARGET polkit-gobject-1)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Library
# ═══════════════════════════════════════════════════════════════════════════════

set(phosphorservicepolkit_public_HDRS
    include/PhosphorServicePolkit/PhosphorServicePolkit.h
    include/PhosphorServicePolkit/QmlRegistration.h
    include/PhosphorServicePolkit/PolkitAgent.h
    include/PhosphorServicePolkit/PolkitStore.h
    include/PhosphorServicePolkit/AuthRequest.h
)

set(phosphorservicepolkit_SRCS
    src/qmlregistration.cpp
    src/polkitagent.cpp
    src/polkitstore.cpp
    src/authrequest.cpp
    src/listenerworker.cpp
    src/listenerworker_p.h
    src/polkitdecode.cpp
    src/polkitdecode.h
    src/authenticationsession_p.h
)

if(NOT COMMAND phosphor_install_targets)
    # Configured on its own: the install functions come with phosphor-libs.
    find_package(PhosphorPaths REQUIRED)
endif()
qt_add_library(PhosphorServicePolkit SHARED
    ${phosphorservicepolkit_public_HDRS}
    ${phosphorservicepolkit_SRCS}
)

add_library(PhosphorServicePolkit::PhosphorServicePolkit ALIAS PhosphorServicePolkit)

generate_export_header(PhosphorServicePolkit
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServicePolkit/phosphorservicepolkit_export.h
    EXPORT_MACRO_NAME PHOSPHORSERVICEPOLKIT_EXPORT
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

target_include_directories(PhosphorServicePolkit
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
)

target_compile_features(PhosphorServicePolkit PUBLIC cxx_std_23)

target_link_libraries(PhosphorServicePolkit
    PUBLIC
        Qt6::Core
        Qt6::Qml
    PRIVATE
        PolkitQt6-1::Core
        PolkitQt6-1::Agent
        PkgConfig::POLKIT_GOBJECT
)

set_target_properties(PhosphorServicePolkit PROPERTIES
    VERSION ${PHOSPHORSERVICEPOLKIT_VERSION}
    SOVERSION 0
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    UNITY_BUILD OFF
)

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════

phosphor_install_targets(TARGETS PhosphorServicePolkit EXPORT PhosphorServicePolkitTargets)

phosphor_install_devel(FILES ${phosphorservicepolkit_public_HDRS}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServicePolkit
)
phosphor_install_devel(FILES ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServicePolkit/phosphorservicepolkit_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServicePolkit
)

phosphor_install_devel(EXPORT PhosphorServicePolkitTargets
    FILE PhosphorServicePolkitTargets.cmake
    NAMESPACE PhosphorServicePolkit::
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServicePolkit
)

include(CMakePackageConfigHelpers)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PhosphorServicePolkitConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServicePolkitConfig.cmake"
    INSTALL_DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServicePolkit
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServicePolkitConfigVersion.cmake"
    VERSION ${PHOSPHORSERVICEPOLKIT_VERSION}
    COMPATIBILITY SameMajorVersion
)
phosphor_install_devel(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServicePolkitConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServicePolkitConfigVersion.cmake"
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServicePolkit
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorServicePolkit" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
