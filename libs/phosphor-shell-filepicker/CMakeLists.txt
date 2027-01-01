# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellFilePicker: filesystem, places, filter and folder-creation model
# for shell file picker dialogs. Links Qt Core, DBus and Qml.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSHELLFILEPICKER_VERSION "0.1.0")

if(DEFINED QT_MIN_VERSION)
    set(PHOSPHORSHELLFILEPICKER_QT_MIN ${QT_MIN_VERSION})
else()
    set(PHOSPHORSHELLFILEPICKER_QT_MIN "6.11.0")
endif()

if(NOT PROJECT_VERSION)
    project(PhosphorShellFilePicker VERSION ${PHOSPHORSHELLFILEPICKER_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

include(GenerateExportHeader)

find_package(Qt6 ${PHOSPHORSHELLFILEPICKER_QT_MIN} REQUIRED COMPONENTS Core DBus Qml)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(phosphorshellfilepicker_public_HDRS
    include/PhosphorShellFilePicker/FilePickerModel.h
    include/PhosphorShellFilePicker/QmlRegistration.h
)

set(phosphorshellfilepicker_SRCS
    src/filepickermodel.cpp
    src/qmlregistration.cpp
)

if(NOT COMMAND phosphor_install_targets)
    find_package(PhosphorPaths REQUIRED)
endif()

# The order of the names. The parent adds it, or this library does when it is
# configured on its own.
if(NOT TARGET PhosphorNameOrder)
    add_subdirectory(../phosphor-name-order phosphor-name-order)
endif()
add_library(PhosphorShellFilePicker SHARED
    ${phosphorshellfilepicker_public_HDRS}
    ${phosphorshellfilepicker_SRCS}
)
add_library(PhosphorShellFilePicker::PhosphorShellFilePicker ALIAS PhosphorShellFilePicker)

generate_export_header(PhosphorShellFilePicker
    BASE_NAME PHOSPHORSHELLFILEPICKER
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/include/PhosphorShellFilePicker/phosphorshellfilepicker_export.h
)

if(NOT DEFINED KDE_INSTALL_INCLUDEDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_INCLUDEDIR ${CMAKE_INSTALL_INCLUDEDIR})
endif()
if(NOT DEFINED KDE_INSTALL_LIBDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_LIBDIR ${CMAKE_INSTALL_LIBDIR})
endif()

target_include_directories(PhosphorShellFilePicker
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
)

target_compile_features(PhosphorShellFilePicker PUBLIC cxx_std_23)

target_link_libraries(PhosphorShellFilePicker
    PUBLIC
        Qt6::Core
        Qt6::Qml
    PRIVATE
        Qt6::DBus
        PhosphorNameOrder
)

set_target_properties(PhosphorShellFilePicker PROPERTIES
    VERSION ${PHOSPHORSHELLFILEPICKER_VERSION}
    SOVERSION 0
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    UNITY_BUILD OFF
)

phosphor_install_targets(TARGETS PhosphorShellFilePicker EXPORT PhosphorShellFilePickerTargets)

phosphor_install_devel(FILES ${phosphorshellfilepicker_public_HDRS}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShellFilePicker
)
phosphor_install_devel(FILES ${CMAKE_CURRENT_BINARY_DIR}/include/PhosphorShellFilePicker/phosphorshellfilepicker_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShellFilePicker
)

phosphor_install_devel(EXPORT PhosphorShellFilePickerTargets
    FILE PhosphorShellFilePickerTargets.cmake
    NAMESPACE PhosphorShellFilePicker::
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorShellFilePicker
)

include(CMakePackageConfigHelpers)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PhosphorShellFilePickerConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellFilePickerConfig.cmake"
    INSTALL_DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorShellFilePicker
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellFilePickerConfigVersion.cmake"
    VERSION ${PHOSPHORSHELLFILEPICKER_VERSION}
    COMPATIBILITY SameMajorVersion
)
phosphor_install_devel(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellFilePickerConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellFilePickerConfigVersion.cmake"
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorShellFilePicker
)

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellFilePicker" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
