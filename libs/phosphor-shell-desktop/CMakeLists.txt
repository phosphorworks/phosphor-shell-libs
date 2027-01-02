# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellDesktop, the Phosphor.Desktop module: the desktop icons and their
# places.
#
#   DesktopPlaces      decides on which monitor and in which cell each icon
#                      stands, and saves the places.
#   MonitorIconsModel  the icons on one monitor, as a list model.
#   IconSelection      the selected icons and the current one, on all monitors.
#   DesktopIcons       the view of the icons on one monitor.
#   DesktopMenu        the menu of the empty desktop.
#   IconMenu           the menu of the selected icons.
#   PopupMenu          a list of entries as a menu in popup windows.
#   NameConflictDialog, NoTrashDialog, EmptyTrashDialog
#                      the questions about files.
#   FileTasks          the copies, moves and archives that run or ended badly, and each other file action or open that
#                      failed.
#   AllowLaunchDialog, OpenWithDialog
#                      the questions about apps.
#   PropertiesDialog   the properties of the selected icons.
#   LinkToAppDialog, LinkToLocationDialog
#                      the dialogs for a new link.
#
# The app gives the model of the files, the monitors and the path of the file,
# and does each action that the view asks for.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSHELLDESKTOP_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellDesktop VERSION ${PHOSPHORSHELLDESKTOP_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# The QML here does not import QuickShapes. Phosphor.Widgets links it, and the dependency walk of the static plugin warns
# at configure time when this directory has not found it.
find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes)

if(NOT TARGET PhosphorDesign::PhosphorDesignQml)
    find_package(PhosphorDesign CONFIG QUIET)
endif()
if(NOT TARGET PhosphorShell::PhosphorShellQml)
    find_package(PhosphorShell CONFIG QUIET)
endif()
if(NOT TARGET PhosphorStyle::PhosphorStyleQml)
    find_package(PhosphorStyle CONFIG QUIET)
endif()
if(NOT TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    find_package(PhosphorShellWidgets CONFIG QUIET)
endif()
# phosphor-wayland reads the list of a drag from another program (DragOfferReader).
if(NOT TARGET PhosphorWayland::PhosphorWayland)
    find_package(PhosphorWayland REQUIRED)
endif()

qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC
# ═══════════════════════════════════════════════════════════════════════════════

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

set(_phosphor_desktop_public_headers
    include/PhosphorShellDesktop/DesktopMonitor.h
    include/PhosphorShellDesktop/DesktopPlaces.h
    include/PhosphorShellDesktop/IconKind.h
    include/PhosphorShellDesktop/IconSelection.h
    include/PhosphorShellDesktop/MonitorIconsModel.h
    include/PhosphorShellDesktop/PictureSize.h
)

set(_phosphor_desktop_qml_files
    qml/Phosphor/Desktop/AllowLaunchDialog.qml
    qml/Phosphor/Desktop/AppPickerDialog.qml
    qml/Phosphor/Desktop/DesktopAppIcon.qml
    qml/Phosphor/Desktop/DesktopDialog.qml
    qml/Phosphor/Desktop/DesktopIcon.qml
    qml/Phosphor/Desktop/DesktopIcons.qml
    qml/Phosphor/Desktop/DesktopMenu.qml
    qml/Phosphor/Desktop/DesktopPreview.qml
    qml/Phosphor/Desktop/DragStack.qml
    qml/Phosphor/Desktop/DropText.qml
    qml/Phosphor/Desktop/EmptyTrashDialog.qml
    qml/Phosphor/Desktop/EntryMenu.qml
    qml/Phosphor/Desktop/FactList.qml
    qml/Phosphor/Desktop/FactRow.qml
    qml/Phosphor/Desktop/FileTasks.qml
    qml/Phosphor/Desktop/IconMenu.qml
    qml/Phosphor/Desktop/LinkToAppDialog.qml
    qml/Phosphor/Desktop/LinkToLocationDialog.qml
    qml/Phosphor/Desktop/NameConflictDialog.qml
    qml/Phosphor/Desktop/NoTrashDialog.qml
    qml/Phosphor/Desktop/OpenWithDialog.qml
    qml/Phosphor/Desktop/PopupMenu.qml
    qml/Phosphor/Desktop/PropertiesDialog.qml
    qml/Phosphor/Desktop/SwitchRow.qml
    qml/Phosphor/Desktop/TitleName.qml
    qml/Phosphor/Desktop/droptexts.js
    qml/Phosphor/Desktop/focus.js
    qml/Phosphor/Desktop/propertytexts.js
    qml/Phosphor/Desktop/texts.js
    qml/Phosphor/Desktop/transfertexts.js
)

# Pin each QML file's resource alias to its basename so import resolution
# doesn't see a doubled path segment. Same pattern as the sibling libs.
foreach(_qml_file IN LISTS _phosphor_desktop_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

set(_phosphor_desktop_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_desktop_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

qt_add_qml_module(PhosphorShellDesktopQml
    URI Phosphor.Desktop
    VERSION 1.0
    STATIC
    ${_phosphor_desktop_import_paths}
    # DEPENDENCIES, never IMPORTS: IMPORTS injects unqualified type names into
    # every file here. Same rule as the other surfaces.
    DEPENDENCIES
        Phosphor.Design
        Phosphor.Shell
        Phosphor.Style
        Phosphor.Widgets
        QtQuick
    SOURCES
        ${_phosphor_desktop_public_headers}
        src/desktopdroparea.cpp
        src/desktopdroparea.h
        src/desktopplaces.cpp
        src/draglistsource.cpp
        src/draglistsource.h
        src/dragshare.cpp
        src/dragshare.h
        src/dropplan.cpp
        src/dropplan.h
        src/icondrag.cpp
        src/icondrag.h
        src/iconselection.cpp
        src/icontable.cpp
        src/icontable.h
        src/layout.cpp
        src/layout.h
        src/monitoriconsmodel.cpp
        src/phosphorshelldesktop_qml_plugin.cpp
        src/pictureheader.cpp
        src/pictureheader.h
        src/picturesize.cpp
        src/placefile.cpp
        src/placefile.h
        src/placewriter.cpp
        src/placewriter.h
        src/shownicons.h
    QML_FILES ${_phosphor_desktop_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Desktop
)

add_library(PhosphorShellDesktop::PhosphorShellDesktopQml ALIAS PhosphorShellDesktopQml)

# The reader of a picture can ask for more memory than there is, and Qt throws
# then. KDECompilerSettings turns exceptions off for the other files.
set_source_files_properties(src/pictureheader.cpp PROPERTIES
    COMPILE_OPTIONS "-fexceptions"
    SKIP_UNITY_BUILD_INCLUSION ON
    SKIP_PRECOMPILE_HEADERS ON
)

target_compile_features(PhosphorShellDesktopQml PUBLIC cxx_std_23)

target_include_directories(PhosphorShellDesktopQml
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
    PRIVATE
        # The generated type registrations include each header by its basename.
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/PhosphorShellDesktop>
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(PhosphorShellDesktopQml
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
    PRIVATE
        PhosphorWayland::PhosphorWayland
)

# PhosphorShell has PopupWindow, the xdg_popup of a menu.
foreach(_target PhosphorDesign::PhosphorDesignQml PhosphorDesignQmlplugin PhosphorShell::PhosphorShellQml
                PhosphorShellQmlplugin PhosphorShellWidgets::PhosphorShellWidgetsQml PhosphorShellWidgetsQmlplugin
                PhosphorStyle::PhosphorStyleQml PhosphorStyleQmlplugin)
    if(TARGET ${_target})
        target_link_libraries(PhosphorShellDesktopQml PUBLIC ${_target})
    endif()
endforeach()

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════
#
# The STATIC QML module and its plugin, in a package of their own, so a program
# that links an installed phosphor-shell-libs links the same static plugin as
# a program that adds the tree. The package config finds what the module
# links (cmake/PhosphorShellLibsQml.cmake).

phosphor_install_devel(FILES
    ${_phosphor_desktop_public_headers}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorShellDesktop
)

phosphor_shell_libs_install_qml_package(PhosphorShellDesktopQml
    PACKAGE PhosphorShellDesktop
    VERSION ${PHOSPHORSHELLDESKTOP_VERSION}
    QT_COMPONENTS Core Gui Qml Quick
    PACKAGES PhosphorDesign PhosphorShell PhosphorShellWidgets PhosphorStyle PhosphorWayland
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellDesktop" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
