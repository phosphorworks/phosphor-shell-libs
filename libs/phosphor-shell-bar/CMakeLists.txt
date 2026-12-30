# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellBar, the Phosphor.Bar surface module.
#
# A pure-QML module: BarHost (the spectrum-rail bar surface, one
# PanelWindow per output) plus the Slot left/center/right abstraction and the
# built-in bar-widget delegates. Widgets are instantiated through the
# IBarWidgetFactory registry the shell owns (BarController), so the
# module itself stays registry-agnostic and the delegates are pluggable.
# Themed through phosphor-theme and built on the phosphor-shell-widgets
# atoms (SpectrumRail, SpectrumStroke, PhosphorRipple, ThemeIcon).

cmake_minimum_required(VERSION 3.20)

set(PHOSPHORSHELLBAR_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellBar VERSION ${PHOSPHORSHELLBAR_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

# QuickShapes has to be found in THIS directory scope, not merely inherited
# from a parent: the bar draws through PhosphorRipple, a QtQuick.Shapes
# type, so the static qml
# plugin's dependency walk resolves Qt6::QuickShapes here and warns at
# configure time without it.
find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes)

# The bar imports Phosphor.Theme (the Tokens / Theme / Motion / StateLayer
# singletons) and Phosphor.Widgets (SpectrumRail, SpectrumStroke,
# PhosphorRipple, ThemeIcon). The QML import scanner needs those modules
# visible at build time, and consumers need their runtime plugins linked.
# In-tree builds always have the sibling targets; fall back to installed
# packages. The bar QML also imports Phosphor.Shell (PanelWindow in BarHost;
# SystemClock, SystemUsage, Toplevels, Workspaces in the widgets) and the
# runtime-registered Phosphor.Service.* modules; those resolve in the shell
# process at load, so they are not declared to the module at all.
if(NOT TARGET PhosphorTheme::PhosphorThemeQml)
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

qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC
# ═══════════════════════════════════════════════════════════════════════════════

set(_phosphor_bar_qml_files
    qml/Phosphor/Bar/BarHost.qml
    qml/Phosphor/Bar/OverflowRow.qml
    qml/Phosphor/Bar/DockHost.qml
    qml/Phosphor/Bar/OsdDrawerPanel.qml
    qml/Phosphor/Bar/ToastDrawerCard.qml
    qml/Phosphor/Bar/TransientSurface.qml
    qml/Phosphor/Bar/Slot.qml
    qml/Phosphor/Bar/Widgets/AppStripIcon.qml
    qml/Phosphor/Bar/Widgets/AppStripWidget.qml
    qml/Phosphor/Bar/Widgets/BarWidget.qml
    qml/Phosphor/Bar/Widgets/CompositorStatus.qml
    qml/Phosphor/Bar/Widgets/LauncherButton.qml
    qml/Phosphor/Bar/Widgets/AppearanceButton.qml
    qml/Phosphor/Bar/Widgets/WorkspaceButtons.qml
    qml/Phosphor/Bar/Widgets/Clock.qml
    qml/Phosphor/Bar/Widgets/FocusedApp.qml
    qml/Phosphor/Bar/Widgets/PlacementMap.qml
    qml/Phosphor/Bar/Widgets/DropProxyGeometry.js
    qml/Phosphor/Bar/MapPane.qml
    qml/Phosphor/Bar/Widgets/SystemMetrics.qml
    qml/Phosphor/Bar/Widgets/BarTip.qml
    qml/Phosphor/Bar/Widgets/WorkspaceFacts.qml
    qml/Phosphor/Bar/Widgets/StatusGlyphs.js
    qml/Phosphor/Bar/Stats/StatsModel.qml
    qml/Phosphor/Bar/Stats/StatsChart.qml
    qml/Phosphor/Bar/Stats/StatsReadout.qml
    qml/Phosphor/Bar/Stats/StatsRow.qml
    qml/Phosphor/Bar/Stats/StatsDetails.qml
    qml/Phosphor/Bar/Stats/StatsWidgetSettings.qml
    qml/Phosphor/Bar/Stats/StatsPanel.qml
    qml/Phosphor/Bar/Widgets/Network.qml
    qml/Phosphor/Bar/Widgets/Bluetooth.qml
    qml/Phosphor/Bar/Widgets/Audio.qml
    qml/Phosphor/Bar/Widgets/Battery.qml
    qml/Phosphor/Bar/Widgets/Tray.qml
    qml/Phosphor/Bar/Tray/TrayModel.qml
    qml/Phosphor/Bar/Tray/TrayIcon.qml
    qml/Phosphor/Bar/Tray/TrayTile.qml
    qml/Phosphor/Bar/Tray/TrayMenuRow.qml
    qml/Phosphor/Bar/Tray/TrayMenu.qml
    qml/Phosphor/Bar/Tray/TraySettings.qml
    qml/Phosphor/Bar/Tray/TrayPanel.qml
    qml/Phosphor/Bar/Widgets/Media.qml
    qml/Phosphor/Bar/Widgets/ControlCenterButton.qml
    qml/Phosphor/Bar/Status/StatusIconMenu.qml
    qml/Phosphor/Bar/Status/StatusIconsSettings.qml
    qml/Phosphor/Bar/Status/StatusIconsPanel.qml
    qml/Phosphor/Bar/Widgets/NotificationButton.qml
    qml/Phosphor/Bar/Widgets/PowerButton.qml
    qml/Phosphor/Bar/Widgets/Spacer.qml
    # The click affordance a status chip overlays on itself to become a
    # panel trigger.
    qml/Phosphor/Bar/Widgets/ChipTrigger.qml
    # The panels the status chips open. Shared chrome plus one
    # per domain; each binds its own service host, the same way the chips
    # do. Registered as flat types in Phosphor.Bar by the alias loop below,
    # so shell.qml instantiates them by bare name.
    qml/Phosphor/Bar/Panels/PanelFrame.qml
    qml/Phosphor/Bar/Panels/QuickDetailFrame.qml
    qml/Phosphor/Bar/Panels/DesignIcons.js
    qml/Phosphor/Bar/Panels/ListRows.js
    qml/Phosphor/Bar/Panels/KeyedRepeater.qml
    qml/Phosphor/Bar/Panels/ArrangeRow.qml
    qml/Phosphor/Bar/Panels/PointerWatch.qml
    qml/Phosphor/Bar/Panels/PanelScroll.qml
    qml/Phosphor/Bar/Panels/PanelRow.qml
    qml/Phosphor/Bar/Panels/PanelExtra.qml
    qml/Phosphor/Bar/Panels/PanelProblem.qml
    qml/Phosphor/Bar/Panels/PanelFact.qml
    qml/Phosphor/Bar/Panels/PanelCard.qml
    qml/Phosphor/Bar/Panels/PanelDim.qml
    qml/Phosphor/Bar/Panels/PanelVolume.qml
    qml/Phosphor/Bar/Panels/PanelForm.qml
    qml/Phosphor/Bar/Panels/DetailText.qml
    qml/Phosphor/Bar/Panels/DetailSwitch.qml
    qml/Phosphor/Bar/Panels/NetworkPanel.qml
    qml/Phosphor/Bar/Panels/BluetoothPanel.qml
    qml/Phosphor/Bar/Panels/AudioPanel.qml
    qml/Phosphor/Bar/Panels/BatteryPanel.qml
    qml/Phosphor/Bar/Panels/BatteryReading.qml
    qml/Phosphor/Bar/Panels/NightLightPanel.qml
    qml/Phosphor/Bar/Panels/PowerProfilesPanel.qml
    qml/Phosphor/Bar/Panels/TimedPanel.qml
    qml/Phosphor/Bar/Panels/AirplanePanel.qml
    qml/Phosphor/Bar/Panels/DarkModePanel.qml
    qml/Phosphor/Bar/Panels/WallpaperPanel.qml
    qml/Phosphor/Bar/Panels/MediaPanel.qml
    qml/Phosphor/Bar/Panels/NotificationPanel.qml
    qml/Phosphor/Bar/Panels/CalendarPanel.qml
    qml/Phosphor/Bar/Panels/AppWindowsPanel.qml
    qml/Phosphor/Bar/Panels/AppOverflowPanel.qml
    qml/Phosphor/Bar/BarParts.qml
    qml/Phosphor/Bar/BarRegion.qml
)

# Pin each QML file's resource alias to its basename so import resolution
# doesn't see a doubled path segment, and so the Widgets/ and Panels/
# source-tree subdirs do not leak into the registered type name (the delegates must
# register as flat types Clock/Battery/... in Phosphor.Bar so the
# IBarWidgetFactory URI-by-name lookup resolves them). Same pattern as the
# sibling libs.
foreach(_qml_file IN LISTS _phosphor_bar_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

set_source_files_properties(qml/Phosphor/Bar/Stats/StatsModel.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(qml/Phosphor/Bar/Tray/TrayModel.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

set(_phosphor_bar_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_bar_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

qt_add_qml_module(PhosphorShellBarQml
    URI Phosphor.Bar
    VERSION 1.0
    STATIC
    ${_phosphor_bar_import_paths}
    # DEPENDENCIES, never IMPORTS. IMPORTS emits a qmldir `import` line,
    # which injects the named module's UNQUALIFIED type names into every
    # file of this module, last entry winning, which can shadow the
    # Phosphor.Theme `Theme` singleton. DEPENDENCIES satisfies the import
    # scanner without injecting anything, and every file already imports
    # what it uses by name. QtQuick / QtQml resolve implicitly and are
    # deliberately not listed.
    DEPENDENCIES
        Phosphor.Design
        Phosphor.Style
        Phosphor.Theme
        Phosphor.Widgets
        Phosphor.Notifications
        QtQuick.Layouts
    SOURCES
        src/phosphorshellbar_qml_plugin.cpp
    QML_FILES ${_phosphor_bar_qml_files}
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Bar
)

add_library(PhosphorShellBar::PhosphorShellBarQml ALIAS PhosphorShellBarQml)

target_compile_features(PhosphorShellBarQml PUBLIC cxx_std_23)

# Stats charts use vector paths from QtQuick.Shapes.
target_link_libraries(PhosphorShellBarQml
    PUBLIC
        Qt6::Core
        Qt6::QuickShapes
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
)

# Link the sibling QML modules + their plugin registrars so the
# Phosphor.Theme / Phosphor.Widgets imports resolve at runtime. In-tree
# builds always have these targets.
if(TARGET PhosphorShellWidgets::PhosphorShellWidgetsQml)
    target_link_libraries(PhosphorShellBarQml PUBLIC PhosphorShellWidgets::PhosphorShellWidgetsQml)
endif()
if(TARGET PhosphorShellWidgetsQmlplugin)
    target_link_libraries(PhosphorShellBarQml PUBLIC PhosphorShellWidgetsQmlplugin)
endif()
if(TARGET PhosphorTheme::PhosphorThemeQml)
    target_link_libraries(PhosphorShellBarQml PUBLIC PhosphorTheme::PhosphorThemeQml)
endif()
if(TARGET PhosphorThemeQmlplugin)
    target_link_libraries(PhosphorShellBarQml PUBLIC PhosphorThemeQmlplugin)
endif()
if(TARGET PhosphorDesign::PhosphorDesignQml)
    target_link_libraries(PhosphorShellBarQml PUBLIC PhosphorDesign::PhosphorDesignQml)
endif()
if(TARGET PhosphorDesignQmlplugin)
    target_link_libraries(PhosphorShellBarQml PUBLIC PhosphorDesignQmlplugin)
endif()
if(TARGET PhosphorStyle::PhosphorStyleQml)
    target_link_libraries(PhosphorShellBarQml PUBLIC PhosphorStyle::PhosphorStyleQml)
endif()
if(TARGET PhosphorStyleQmlplugin)
    target_link_libraries(PhosphorShellBarQml PUBLIC PhosphorStyleQmlplugin)
endif()

# The Phosphor.Shell types the bar uses (PanelWindow, SystemClock,
# SystemUsage, Toplevels, Workspaces) are all registered imperatively at runtime by ShellEngine in
# the shell process, not by the phosphor-shell QML module. The only type
# that module's registrar provides is PerScreen.qml, which the bar does not
# use, so it is deliberately NOT linked here.

# The notification panel is the center of this module.
if(TARGET PhosphorShellNotificationsQml)
    target_link_libraries(PhosphorShellBarQml PUBLIC PhosphorShellNotificationsQml PhosphorShellNotificationsQmlplugin)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════
#
# The STATIC QML module and its plugin, in a package of their own, so a program
# that links an installed phosphor-shell-libs links the same static plugin as
# a program that adds the tree. The package config finds what the module
# links (cmake/PhosphorShellLibsQml.cmake).

phosphor_shell_libs_install_qml_package(PhosphorShellBarQml
    PACKAGE PhosphorShellBar
    VERSION ${PHOSPHORSHELLBAR_VERSION}
    QT_COMPONENTS Core Gui Qml Quick QuickShapes
    PACKAGES PhosphorDesign PhosphorStyle PhosphorTheme PhosphorShellWidgets PhosphorShellNotifications
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellBar" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
