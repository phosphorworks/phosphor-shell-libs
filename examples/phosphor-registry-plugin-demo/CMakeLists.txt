# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# phosphor-registry-plugin-demo — driver for PhosphorRegistry's
# plugin loader path. Built-in widgets plus a third widget loaded
# from a separate .so. Demonstrates the Qt plugin shape
# (IBarWidgetPlugin) and the live reload of plugins added or removed
# while it runs.

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2)

qt_policy(SET QTP0001 NEW)

# The per-build plugin root. The CPU-meter plugin builds into its
# bar-widget directory, and the demo searches that directory first.
set(PHOSPHOR_REGISTRY_PLUGIN_DEMO_ROOT ${CMAKE_BINARY_DIR}/registry-plugin-demo-plugins)
add_subdirectory(plugins/cpu-meter)

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here: Qt adds <target>_autogen/include to each
# sub-target's -I list, but when a module carries no Q_OBJECT sources AUTOMOC
# never creates that directory (and --clean-first deletes it), so cc1plus
# warns on a Qt-managed scratch path.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

qt_add_qml_module(phosphor_registry_plugin_demo_qml
    URI Phosphor.RegistryPluginDemo
    VERSION 1.0
    STATIC
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Phosphor/RegistryPluginDemo
    QML_FILES
        Main.qml
        ClockWidget.qml
        ColorSquareWidget.qml
    SOURCES
        DemoController.h
        democontroller.cpp
        QmlComponentBarWidgetFactory.h
        qmlcomponentbarwidgetfactory.cpp
)

target_link_libraries(phosphor_registry_plugin_demo_qml
    PRIVATE
        PhosphorRegistry::PhosphorRegistry
        Qt6::Quick
)

target_compile_features(phosphor_registry_plugin_demo_qml PRIVATE cxx_std_20)

add_executable(phosphor-registry-plugin-demo
    main.cpp
)

target_compile_features(phosphor-registry-plugin-demo PRIVATE cxx_std_20)

target_link_libraries(phosphor-registry-plugin-demo
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        phosphor_registry_plugin_demo_qmlplugin
        PhosphorRegistry::PhosphorRegistry
        PhosphorTheme::PhosphorTheme
        PhosphorThemeQml
        PhosphorThemeQmlplugin
)

# The root main.cpp uses when --plugin-root is not given, so the
# CPU-meter plugin loads out of the box. The demo is never installed.
target_compile_definitions(phosphor-registry-plugin-demo
    PRIVATE
        PHOSPHOR_REGISTRY_PLUGIN_DEMO_DEFAULT_ROOT="${PHOSPHOR_REGISTRY_PLUGIN_DEMO_ROOT}"
)

# Building the demo builds the CPU-meter plugin, so cpu-meter.so is in the
# default root's bar-widget directory before the demo runs.
add_dependencies(phosphor-registry-plugin-demo phosphor_registry_demo_cpu_meter_plugin)
