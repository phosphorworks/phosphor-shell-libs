# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorShellWidgets, the Phosphor.Widgets M3 atom library.
#
# Themeable QML building blocks with a shared audio spectrum provider (surface,
# button, icon, ripple, spectrum primitives, placement miniature) that every
# Phosphor shell surface composes. The atoms bind through PhosphorTheme's
# Theme / Motion / StateLayer singletons, so a palette or motion retune
# propagates here with no per-widget edits.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSHELLWIDGETS_VERSION "0.1.0")

if(NOT PROJECT_VERSION)
    project(PhosphorShellWidgets VERSION ${PHOSPHORSHELLWIDGETS_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes Svg WaylandClient)

# The atoms import Phosphor.Theme for Theme / Motion / StateLayer. The
# QML import scanner (qmllint, qmlcachegen) needs the registered theme
# module visible at build time, and consumers need the runtime plugin
# linked so the import resolves. Find PhosphorTheme from a sibling
# subproject build first, then fall back to an installed package.
if(NOT TARGET PhosphorTheme::PhosphorThemeQml)
    find_package(PhosphorTheme CONFIG QUIET)
endif()
if(NOT TARGET PhosphorAudio::PhosphorAudio)
    find_package(PhosphorAudio CONFIG REQUIRED)
endif()

# Sibling Phosphor libraries this one links. Each lookup is GUARDED rather than
# unconditional: in-tree the parent add_subdirectory()s the sibling before this
# directory, so its ALIAS target already exists and the find_package is skipped.
# A STANDALONE configure (the project() guard above says this directory supports
# one) has no such target, and without these it failed at target_link_libraries
# with "links to X::X but the target was not found".

# the animation and transition types
if(NOT TARGET PhosphorAnimation::PhosphorAnimation)
    find_package(PhosphorAnimation CONFIG REQUIRED)
endif()
if(NOT TARGET PhosphorIdentity::PhosphorIdentity)
    find_package(PhosphorIdentity CONFIG REQUIRED)
endif()
if(NOT TARGET PhosphorWayland::PhosphorWayland)
    find_package(PhosphorWayland CONFIG REQUIRED)
endif()

# FocusRing, ThemeSync and WorkspaceNavigator import Phosphor.Design. ThemeSync binds it to the appearance of the shell.
if(NOT TARGET PhosphorDesign::PhosphorDesignQml)
    find_package(PhosphorDesign CONFIG QUIET)
endif()

# Qt 6.5+ resource-prefix policy. NEW = use `:/qt/qml/` as the QML module
# resource prefix.
qt_policy(SET QTP0001 NEW)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# QML module, STATIC
# ═══════════════════════════════════════════════════════════════════════════════
#
# The visual atoms are QML. AudioSpectrum owns their shared PipeWire spectrum subscription.
# The glue translation unit gives qt_add_qml_module a compilation unit
# for the generated plugin + type registrar.

set(_phosphor_widgets_qml_files
    qml/Phosphor/Widgets/ShellSurface.qml
    qml/Phosphor/Widgets/FocusRing.qml
    qml/Phosphor/Widgets/HoverCover.qml
    qml/Phosphor/Widgets/ThemeSync.qml
    qml/Phosphor/Widgets/ShellIcon.qml
    qml/Phosphor/Widgets/NotificationIcon.qml
    qml/Phosphor/Widgets/IconNames.qml
    qml/Phosphor/Widgets/PhosphorMark.qml
    qml/Phosphor/Widgets/Keycap.qml
    qml/Phosphor/Widgets/AppIcon.qml
    qml/Phosphor/Widgets/WindowMapCard.qml
    qml/Phosphor/Widgets/WindowDragCard.qml
    qml/Phosphor/Widgets/WindowMapTile.qml
    qml/Phosphor/Widgets/WindowPlaces.qml
    qml/Phosphor/Widgets/PlacementChoice.qml
    qml/Phosphor/Widgets/RoundClip.qml
    qml/Phosphor/Widgets/SpectrumVisualizer.qml
    qml/Phosphor/Widgets/PhosphorRipple.qml
    qml/Phosphor/Widgets/SpectrumRail.qml
    qml/Phosphor/Widgets/SpectrumStroke.qml
    qml/Phosphor/Widgets/SpectrumUnderline.qml
    qml/Phosphor/Widgets/SliderLink.qml
    qml/Phosphor/Widgets/TabularText.qml
    qml/Phosphor/Widgets/SettleAnimation.qml
    qml/Phosphor/Widgets/DecorationSlot.qml
    qml/Phosphor/Widgets/WorkspaceNavigator.qml
    qml/Phosphor/Widgets/PlacementMiniature.qml
    qml/Phosphor/Widgets/PanelMessage.qml
    qml/Phosphor/Widgets/PlainToolTip.qml
    qml/Phosphor/Widgets/KeyedRepeater.qml
    qml/Phosphor/Widgets/ListRows.js
    qml/Phosphor/Widgets/MiniatureEdges.js
)

# qt_add_qml_module nests QML_FILES under their source-relative path
# beneath the module URI prefix. Pin the resource alias to the basename
# so import resolution doesn't see a doubled `qml/Phosphor/Widgets/`
# segment. Same pattern as PhosphorTheme / PhosphorPopout.
foreach(_qml_file IN LISTS _phosphor_widgets_qml_files)
    get_filename_component(_qml_basename ${_qml_file} NAME)
    set_source_files_properties(${_qml_file}
        PROPERTIES
            QT_RESOURCE_ALIAS ${_qml_basename}
    )
endforeach()
set_source_files_properties(qml/Phosphor/Widgets/IconNames.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here: Qt adds <target>_autogen/include to each
# sub-target's -I list, but when a module carries no Q_OBJECT sources AUTOMOC
# never creates that directory (and --clean-first deletes it), so cc1plus
# warns on a Qt-managed scratch path.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

set(_phosphor_widgets_import_paths)
if(PhosphorDesign_STATIC_QML_IMPORT_PATH)
    list(APPEND _phosphor_widgets_import_paths IMPORT_PATH "${PhosphorDesign_STATIC_QML_IMPORT_PATH}")
endif()

# The order of the names. The parent adds it, or this library does when it is
# configured on its own.
if(NOT TARGET PhosphorNameOrder)
    add_subdirectory(../phosphor-name-order phosphor-name-order)
endif()
qt_add_qml_module(PhosphorShellWidgetsQml
    URI Phosphor.Widgets
    VERSION 1.0
    STATIC
    ${_phosphor_widgets_import_paths}
    # The atoms import Phosphor.Theme (Theme / Motion / StateLayer) and
    # QtQuick.Shapes (PhosphorRipple). Declaring the imports here lets
    # qmllint and qmlcachegen resolve symbols at build time; the
    # Phosphor.Theme runtime registration is handled by the
    # PhosphorThemeQmlplugin link below.
    IMPORTS
        Phosphor.Theme
        QtQuick.Shapes
    DEPENDENCIES
        # SettleAnimation is a PhosphorMotionAnimation; the module is
        # linked below so the import resolves in a static build.
        org.phosphor.animation
        QtQuick.Effects
        # FocusRing, ThemeSync and WorkspaceNavigator import Phosphor.Design.
        Phosphor.Design
    SOURCES
        src/phosphorshellwidgets_qml_plugin.cpp
        src/AudioSpectrumStore.h
        src/audiospectrumstore.cpp
        src/AudioSpectrum.h
        src/audiospectrum.cpp
        src/LiveCaptureCoordinator.h
        src/livecapturecoordinator.cpp
        src/WindowThumbnail.h
        src/windowthumbnail.cpp
        src/NameOrder.h
        src/nameorder.cpp
        src/XdgIconLookup.h
        src/xdgiconlookup.cpp
        src/ThemeIcon.h
        src/themeicon.cpp
        src/ShadowMaterialOwner.h
        src/shadowmaterialowner.cpp
        src/SvgImages.h
        src/svgimages.cpp
    QML_FILES ${_phosphor_widgets_qml_files}
    RESOURCES
        assets/phosphor-mark.svg
        assets/phosphor-mark-symbolic.svg
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Phosphor/Widgets
)

add_library(PhosphorShellWidgets::PhosphorShellWidgetsQml ALIAS PhosphorShellWidgetsQml)

target_compile_features(PhosphorShellWidgetsQml PUBLIC cxx_std_23)
target_include_directories(PhosphorShellWidgetsQml PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(PhosphorShellWidgetsQml
    PUBLIC
        PhosphorAudio::PhosphorAudio
        PhosphorIdentity::PhosphorIdentity
        PhosphorWayland::PhosphorWayland
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        # PhosphorRipple uses QtQuick.Shapes (Shape/ShapePath/PathSvg);
        # linking the module pulls its plugin so the import resolves in a
        # static build.
        Qt6::QuickShapes
        # ThemeIcon renders SVG and SVGZ icons directly via QSvgRenderer.
        Qt6::Svg
    PRIVATE
        # libwayland-client for LiveCaptureCoordinator's wl_output registry on explicit displays.
        Qt6::WaylandClient
        # Not installed, so the export must not name it.
        $<BUILD_INTERFACE:PhosphorNameOrder>
)

# Link the PhosphorTheme QML plugin and module when available so
# consumers don't have to wire it themselves. The atoms' `import
# Phosphor.Theme` resolves through the linked plugin's runtime
# registration. In-tree builds always have these targets; out-of-tree
# consumers get a clear missing-target failure instead of a runtime
# "module not found" from QML.
if(TARGET PhosphorTheme::PhosphorThemeQml)
    target_link_libraries(PhosphorShellWidgetsQml PUBLIC PhosphorTheme::PhosphorThemeQml)
endif()
if(TARGET PhosphorThemeQmlplugin)
    target_link_libraries(PhosphorShellWidgetsQml PUBLIC PhosphorThemeQmlplugin)
endif()
if(TARGET PhosphorDesign::PhosphorDesignQml)
    target_link_libraries(PhosphorShellWidgetsQml PUBLIC PhosphorDesign::PhosphorDesignQml)
endif()
if(TARGET PhosphorDesignQmlplugin)
    target_link_libraries(PhosphorShellWidgetsQml PUBLIC PhosphorDesignQmlplugin)
endif()
# The motion runtime behind SettleAnimation, module and registrar both, so
# every consumer of the widgets (and their tests) resolves the import.
target_link_libraries(PhosphorShellWidgetsQml
    PUBLIC
        PhosphorAnimation::PhosphorAnimation
        PhosphorAnimation::PhosphorAnimationQml
        PhosphorAnimationQmlplugin
)

# Static archive: VERSION/SOVERSION apply to SHARED libraries only and are
# silently ignored on STATIC. Don't set them so the property surface
# matches what the target actually carries.

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════
#
# The STATIC QML module and its plugin, in a package of their own, so a program
# that links an installed phosphor-shell-libs links the same static plugin as
# a program that adds the tree. The package config finds what the module
# links (cmake/PhosphorShellLibsQml.cmake).

phosphor_shell_libs_install_qml_package(PhosphorShellWidgetsQml
    PACKAGE PhosphorShellWidgets
    VERSION ${PHOSPHORSHELLWIDGETS_VERSION}
    QT_COMPONENTS Core Gui Qml Quick QuickShapes Svg WaylandClient
    PACKAGES PhosphorAudio PhosphorAnimation PhosphorIdentity PhosphorTheme PhosphorWayland PhosphorDesign
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorShellWidgets" OR PHOSPHOR_SHELL_LIBS_TESTS)
    # enable_testing() is a no-op when KDECMakeSettings already included
    # CTest at the top level. The redundant call lets a standalone build
    # of this subproject still discover ctest.
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
