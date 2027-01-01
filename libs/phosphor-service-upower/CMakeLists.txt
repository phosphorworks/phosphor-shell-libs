# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorServiceUPower: UPower (org.freedesktop.UPower) battery /
# power-supply readouts for Phosphor-based desktop shells. Pure D-Bus
# client, no UI.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSERVICEUPOWER_VERSION "0.1.0")

# The Qt floor this library requires AND advertises in its generated
# PhosphorServiceUPowerConfig.cmake. Taken from the top-level QT_MIN_VERSION when built in-tree so
# the two cannot drift, with its own value for a STANDALONE build, where that
# variable does not exist. The fallback is not optional: the Config template
# substitutes this, and an undefined variable expands to nothing and ships a config
# whose find_dependency(Qt6 ...) carries no version floor at all.
if(DEFINED QT_MIN_VERSION)
    set(PHOSPHORSERVICEUPOWER_QT_MIN ${QT_MIN_VERSION})
else()
    set(PHOSPHORSERVICEUPOWER_QT_MIN "6.11.0")
endif()

if(NOT PROJECT_VERSION)
    project(PhosphorServiceUPower VERSION ${PHOSPHORSERVICEUPOWER_VERSION} LANGUAGES CXX)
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
# Core / DBus: the C++ surface is QObject + QDBusConnection. Qml: the
# UPowerHost / UPowerDeviceModel / UPowerDevice types are exposed
# through a hand-rolled `qmlRegisterType` block in src/qmlregistration.cpp
# (no `qt_add_qml_module()`, so no qmltyperegistrar TU is generated).
# Qt::Gui is deliberately NOT linked: nothing in the lib uses QImage /
# QColor / QGuiApplication, and consumers that put these types into a
# QQmlEngine already drag in Qt::Gui themselves through their
# application infrastructure. Keeping the lib Gui-free lets CLI
# consumers (command-line demos) link it without inheriting the
# full GUI stack.
find_package(Qt6 ${PHOSPHORSERVICEUPOWER_QT_MIN} REQUIRED COMPONENTS Core Qml DBus)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Library
# ═══════════════════════════════════════════════════════════════════════════════

set(phosphorserviceupower_public_HDRS
    include/PhosphorServiceUPower/PhosphorServiceUPower.h
    include/PhosphorServiceUPower/QmlRegistration.h
    include/PhosphorServiceUPower/UPowerStore.h
    include/PhosphorServiceUPower/UPowerDevice.h
    include/PhosphorServiceUPower/UPowerHost.h
    include/PhosphorServiceUPower/UPowerDeviceModel.h
)

set(phosphorserviceupower_SRCS
    src/qmlregistration.cpp
    src/upowerstore.cpp
    src/upowerdevice.cpp
    src/upowerhost.cpp
    src/upowerdevicemodel.cpp
)

if(NOT COMMAND phosphor_install_targets)
    # Configured on its own: the install functions come with phosphor-libs.
    find_package(PhosphorPaths REQUIRED)
endif()
add_library(PhosphorServiceUPower SHARED
    ${phosphorserviceupower_public_HDRS}
    ${phosphorserviceupower_SRCS}
)

add_library(PhosphorServiceUPower::PhosphorServiceUPower ALIAS PhosphorServiceUPower)

generate_export_header(PhosphorServiceUPower
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceUPower/phosphorserviceupower_export.h
    EXPORT_MACRO_NAME PHOSPHORSERVICEUPOWER_EXPORT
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

target_include_directories(PhosphorServiceUPower
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
)

target_compile_features(PhosphorServiceUPower PUBLIC cxx_std_23)

target_link_libraries(PhosphorServiceUPower
    PUBLIC
        Qt6::Core
        Qt6::Qml
        Qt6::DBus
)

set_target_properties(PhosphorServiceUPower PROPERTIES
    VERSION ${PHOSPHORSERVICEUPOWER_VERSION}
    SOVERSION 0
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    UNITY_BUILD OFF
)

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════

phosphor_install_targets(TARGETS PhosphorServiceUPower EXPORT PhosphorServiceUPowerTargets)

phosphor_install_devel(FILES ${phosphorserviceupower_public_HDRS}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceUPower
)
phosphor_install_devel(FILES ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceUPower/phosphorserviceupower_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceUPower
)

phosphor_install_devel(EXPORT PhosphorServiceUPowerTargets
    FILE PhosphorServiceUPowerTargets.cmake
    NAMESPACE PhosphorServiceUPower::
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceUPower
)

include(CMakePackageConfigHelpers)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PhosphorServiceUPowerConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceUPowerConfig.cmake"
    INSTALL_DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceUPower
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceUPowerConfigVersion.cmake"
    VERSION ${PHOSPHORSERVICEUPOWER_VERSION}
    COMPATIBILITY SameMajorVersion
)
phosphor_install_devel(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceUPowerConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceUPowerConfigVersion.cmake"
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceUPower
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorServiceUPower" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
