# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# phosphor-widgets-kitchen-sink, the showcase for the redesigned
# Phosphor.Widgets library. One scrollable window exercising every active
# widget with live polarity, palette, and focus controls. This is the visual
# acceptance harness for libs/phosphor-shell-widgets.

# QuickShapes has to be found in THIS directory scope, not merely inherited
# from a parent: the atoms on display include PhosphorRipple and the
# connected-corner shapes, which are QtQuick.Shapes types, so the static qml
# plugin's dependency walk resolves Qt6::QuickShapes here and warns at
# configure time without it.
find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 QuickShapes)

qt_policy(SET QTP0001 NEW)

# Directory-scope suppression of -Wmissing-include-dirs for the targets
# qt_add_qml_module generates here: Qt adds <target>_autogen/include to each
# sub-target's -I list, but when a module carries no Q_OBJECT sources AUTOMOC
# never creates that directory (and --clean-first deletes it), so cc1plus
# warns on a Qt-managed scratch path.
set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")

# Bundle the demo QML into its own static module so qmlcachegen compiles
# it and the resources are reachable via qrc:/qt/qml/Phosphor/WidgetsKitchenSink/.
qt_add_qml_module(phosphor_widgets_kitchen_sink_qml
    URI Phosphor.WidgetsKitchenSink
    VERSION 1.0
    STATIC
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Phosphor/WidgetsKitchenSink
    DEPENDENCIES
        Phosphor.Design
        Phosphor.Theme
        Phosphor.Widgets
        QtQuick.Controls
        QtQuick.Layouts
    QML_FILES
        Main.qml
)

target_link_libraries(phosphor_widgets_kitchen_sink_qml
    PRIVATE
        PhosphorShellWidgets::PhosphorShellWidgetsQml
        Qt6::Quick
)

target_compile_features(phosphor_widgets_kitchen_sink_qml PRIVATE cxx_std_23)

add_executable(phosphor-widgets-kitchen-sink
    main.cpp
)

target_compile_features(phosphor-widgets-kitchen-sink PRIVATE cxx_std_23)

target_link_libraries(phosphor-widgets-kitchen-sink
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        # Static QML modules ship both a library and a plugin registrar.
        # The registrar publishes the module to QQmlEngine at runtime;
        # without it the `import` fails. Link the demo module, the widgets
        # module + plugin, and the theme module + plugin (the demo imports
        # both Phosphor.Widgets and Phosphor.Theme).
        phosphor_widgets_kitchen_sink_qmlplugin
        PhosphorShellWidgets::PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin
)
