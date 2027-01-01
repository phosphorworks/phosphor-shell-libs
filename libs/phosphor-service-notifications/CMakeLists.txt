# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorServiceNotifications: the server side of org.freedesktop.Notifications
# (Desktop Notifications Spec 1.3) for Phosphor-based desktop shells. Unlike the sibling
# service libs, this one OWNS a well-known bus name and answers it: it is the
# notification daemon, not a client of one. The interface is generated from a
# checked-in XML via qt6_add_dbus_adaptor (all methods reply synchronously, so
# no direct ExportAllSlots / delayed-reply machinery is needed, unlike
# phosphor-service-bluetooth's Agent1). Mirrors the Phase-2.2/2.3/2.4 sibling
# pattern otherwise.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSERVICENOTIFICATIONS_VERSION "0.1.0")

# The Qt floor this library requires AND advertises in its generated
# PhosphorServiceNotificationsConfig.cmake. Taken from the top-level QT_MIN_VERSION when built in-tree so
# the two cannot drift, with its own value for a STANDALONE build, where that
# variable does not exist. The fallback is not optional: the Config template
# substitutes this, and an undefined variable expands to nothing and ships a config
# whose find_dependency(Qt6 ...) carries no version floor at all.
if(DEFINED QT_MIN_VERSION)
    set(PHOSPHORSERVICENOTIFICATIONS_QT_MIN ${QT_MIN_VERSION})
else()
    set(PHOSPHORSERVICENOTIFICATIONS_QT_MIN "6.11.0")
endif()

if(NOT PROJECT_VERSION)
    project(PhosphorServiceNotifications VERSION ${PHOSPHORSERVICENOTIFICATIONS_VERSION} LANGUAGES CXX)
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
# Core / Qml: the QObject + QML surface. DBus: NotificationServer's injectable
# (connection, service) ctor exposes QDBusConnection in the public header, and
# the generated adaptor is QtDBus, so DBus is PUBLIC. Gui: the image-data hint
# decodes to a QImage that surfaces in Notification.h, so Gui is PUBLIC (a first
# for a service lib, scoped strictly to QImage, no widgets). PhosphorServiceIconTheme
# is PRIVATE: only the .cpp uses it (image-path-as-icon-name resolution). The
# (iiibiiay) image struct is demarshalled inline via QDBusArgument, so PhosphorDBus
# is not needed here.
find_package(Qt6 ${PHOSPHORSERVICENOTIFICATIONS_QT_MIN} REQUIRED COMPONENTS Core Qml DBus Gui)

# PhosphorServiceIconTheme provides the XDG icon resolver used for the
# image-path-as-icon-name fallback. The root CMakeLists.txt configures it before
# this lib; guard so a standalone configure fails with a clear message.
if(NOT TARGET PhosphorServiceIconTheme::PhosphorServiceIconTheme)
    find_package(PhosphorServiceIconTheme QUIET)
endif()
if(NOT TARGET PhosphorServiceIconTheme::PhosphorServiceIconTheme)
    message(FATAL_ERROR
        "PhosphorServiceNotifications requires PhosphorServiceIconTheme. "
        "Configure phosphor-shell-libs/libs/phosphor-service-icontheme first (the root "
        "CMakeLists.txt does this automatically) or supply it via find_package.")
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Library. The adaptor records the transport sender for targeted inline replies.
# The XML under src/dbus documents the public interface.
# ═══════════════════════════════════════════════════════════════════════════════

set(phosphorservicenotifications_public_HDRS
    include/PhosphorServiceNotifications/PhosphorServiceNotifications.h
    include/PhosphorServiceNotifications/QmlRegistration.h
    include/PhosphorServiceNotifications/NotificationServer.h
    include/PhosphorServiceNotifications/Notification.h
    include/PhosphorServiceNotifications/NotificationModel.h
    include/PhosphorServiceNotifications/NotificationStore.h
)

set(phosphorservicenotifications_SRCS
    src/qmlregistration.cpp
    src/notificationserver.cpp
    src/NotificationsAdaptor.h
    src/notification.cpp
    src/notificationmodel.cpp
    src/notificationstore.cpp
)

if(NOT COMMAND phosphor_install_targets)
    # Configured on its own: the install functions come with phosphor-libs.
    find_package(PhosphorPaths REQUIRED)
endif()
add_library(PhosphorServiceNotifications SHARED
    ${phosphorservicenotifications_public_HDRS}
    ${phosphorservicenotifications_SRCS}
)

add_library(PhosphorServiceNotifications::PhosphorServiceNotifications ALIAS PhosphorServiceNotifications)

generate_export_header(PhosphorServiceNotifications
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceNotifications/phosphorservicenotifications_export.h
    EXPORT_MACRO_NAME PHOSPHORSERVICENOTIFICATIONS_EXPORT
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

target_include_directories(PhosphorServiceNotifications
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
)

target_compile_features(PhosphorServiceNotifications PUBLIC cxx_std_23)

target_link_libraries(PhosphorServiceNotifications
    PUBLIC
        Qt6::Core
        Qt6::Qml
        Qt6::DBus
        Qt6::Gui
    PRIVATE
        PhosphorServiceIconTheme::PhosphorServiceIconTheme
)

set_target_properties(PhosphorServiceNotifications PROPERTIES
    VERSION ${PHOSPHORSERVICENOTIFICATIONS_VERSION}
    SOVERSION 0
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    UNITY_BUILD OFF
)

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════

phosphor_install_targets(TARGETS PhosphorServiceNotifications EXPORT PhosphorServiceNotificationsTargets)

phosphor_install_devel(FILES ${phosphorservicenotifications_public_HDRS}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceNotifications
)
phosphor_install_devel(FILES ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceNotifications/phosphorservicenotifications_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceNotifications
)

phosphor_install_devel(EXPORT PhosphorServiceNotificationsTargets
    FILE PhosphorServiceNotificationsTargets.cmake
    NAMESPACE PhosphorServiceNotifications::
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceNotifications
)

include(CMakePackageConfigHelpers)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PhosphorServiceNotificationsConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceNotificationsConfig.cmake"
    INSTALL_DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceNotifications
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceNotificationsConfigVersion.cmake"
    VERSION ${PHOSPHORSERVICENOTIFICATIONS_VERSION}
    COMPATIBILITY SameMajorVersion
)
phosphor_install_devel(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceNotificationsConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceNotificationsConfigVersion.cmake"
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceNotifications
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorServiceNotifications" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
