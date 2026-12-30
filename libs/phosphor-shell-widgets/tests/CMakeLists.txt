# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# QtQuickTest harness for the Phosphor.Widgets atoms. The cases live in
# tst_*.qml; tst_widgets.cpp is the QUICK_TEST_MAIN_WITH_SETUP entry point. The test
# links the static Phosphor.Widgets and Phosphor.Theme QML modules (both
# the module libraries and their plugin registrars) so the QML engine the
# runner spins up can resolve `import Phosphor.Widgets` / `Phosphor.Theme`.

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickTest Test)

# Shared test isolation: a private D-Bus session (so a test that touches D-Bus
# cannot activate the INSTALLED daemon, which then holds the test's stdout pipe
# open and hangs ctest after the test itself passed) plus a per-target XDG
# sandbox (so nothing writes into the developer's real ~/.config).
# The module lives in phosphor-libs, whose top-level CMakeLists names its cmake/
# directory PHOSPHOR_LIBS_CMAKE_DIR. The guard covers a configure of this
# library on its own, where nothing has set it.
if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
else()
    # Stand-ins so the call sites below need no guard of their own.
    # phosphor_append_test_environment is reproduced EXACTLY, because it is
    # self-contained and because callers use it for things like
    # QT_QPA_PLATFORM=offscreen that the tests need to pass at all — a no-op
    # there would break them rather than merely un-isolate them. The isolation
    # helper degrades to nothing: its private D-Bus session and XDG sandbox need
    # module-level state that does not exist without the module. The tests
    # load Phosphor.Design. Each test still gets an appearance socket where
    # nothing listens, so the theme never follows the desktop shell of the
    # machine.
    function(phosphor_apply_test_isolation _target)
        set_property(TEST ${_target} APPEND PROPERTY ENVIRONMENT
            "PHOSPHOR_APPEARANCE_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/${_target}-appearance.sock")
    endfunction()
    function(phosphor_append_test_environment _test_name)
        set_property(TEST ${_test_name} APPEND PROPERTY ENVIRONMENT ${ARGN})
    endfunction()
endif()
add_executable(test_phosphor_shell_widgets tst_widgets.cpp ../../../tests/QuickTestSetup.h)

target_compile_features(test_phosphor_shell_widgets PRIVATE cxx_std_23)

target_link_libraries(test_phosphor_shell_widgets
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickTest
        # Static QML modules ship both a library and a plugin registrar.
        # The registrar publishes the module to QQmlEngine at runtime;
        # without it the `import` fails. Link the widgets module + its
        # plugin, plus the theme module + its plugin (the atoms import
        # Phosphor.Theme).
        PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin
)
# FocusRing, ThemeSync and WorkspaceNavigator import Phosphor.Design.
if(TARGET PhosphorDesignQmlplugin)
    target_link_libraries(test_phosphor_shell_widgets PRIVATE PhosphorDesignQmlplugin)
endif()

add_test(
    NAME test_phosphor_shell_widgets
    COMMAND test_phosphor_shell_widgets -input ${CMAKE_CURRENT_SOURCE_DIR}
)
phosphor_apply_test_isolation(test_phosphor_shell_widgets)
set_property(TEST test_phosphor_shell_widgets APPEND PROPERTY LABELS "phosphorshellwidgets")
# Headless run: the QtQuickTest runner spins up a QQuickView, so it needs
# a platform plugin. offscreen keeps it display-server-free on CI.
phosphor_append_test_environment(test_phosphor_shell_widgets "QT_QPA_PLATFORM=offscreen")

add_executable(test_audiospectrum test_audiospectrum.cpp)
target_link_libraries(test_audiospectrum PRIVATE PhosphorShellWidgetsQml Qt6::Test)
add_test(NAME test_audiospectrum COMMAND test_audiospectrum)
phosphor_apply_test_isolation(test_audiospectrum)
set_property(TEST test_audiospectrum APPEND PROPERTY LABELS "phosphorshellwidgets")

add_executable(test_audiospectrumstore test_audiospectrumstore.cpp)
target_link_libraries(test_audiospectrumstore PRIVATE PhosphorShellWidgetsQml Qt6::Test)
add_test(NAME test_audiospectrumstore COMMAND test_audiospectrumstore)
phosphor_apply_test_isolation(test_audiospectrumstore)
set_property(TEST test_audiospectrumstore APPEND PROPERTY LABELS "phosphorshellwidgets")

add_executable(test_audiospectrum_benchmark test_audiospectrum_benchmark.cpp)
target_link_libraries(test_audiospectrum_benchmark PRIVATE PhosphorShellWidgetsQml Qt6::Test)
add_test(NAME test_audiospectrum_benchmark COMMAND test_audiospectrum_benchmark)
phosphor_apply_test_isolation(test_audiospectrum_benchmark)
set_property(TEST test_audiospectrum_benchmark APPEND PROPERTY LABELS "phosphorshellwidgets")

add_executable(test_themeicon test_themeicon.cpp)
target_compile_features(test_themeicon PRIVATE cxx_std_23)
target_link_libraries(test_themeicon
    PRIVATE
        PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::Test
)
add_test(NAME test_themeicon COMMAND test_themeicon)
phosphor_apply_test_isolation(test_themeicon)
set_property(TEST test_themeicon APPEND PROPERTY LABELS "phosphorshellwidgets")
phosphor_append_test_environment(test_themeicon "QT_QPA_PLATFORM=offscreen")

add_executable(test_shellsurface test_shellsurface.cpp)
target_compile_features(test_shellsurface PRIVATE cxx_std_23)
target_link_libraries(test_shellsurface
    PRIVATE
        PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin
        $<TARGET_NAME_IF_EXISTS:PhosphorDesignQmlplugin>
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::Test
)
add_test(NAME test_shellsurface COMMAND test_shellsurface)
phosphor_apply_test_isolation(test_shellsurface)
set_property(TEST test_shellsurface APPEND PROPERTY LABELS "phosphorshellwidgets")
phosphor_append_test_environment(test_shellsurface "QT_QPA_PLATFORM=offscreen")

add_executable(test_shellicon test_shellicon.cpp)
target_compile_features(test_shellicon PRIVATE cxx_std_23)
target_link_libraries(test_shellicon
    PRIVATE
        PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin
        $<TARGET_NAME_IF_EXISTS:PhosphorDesignQmlplugin>
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::Test
)
add_test(NAME test_shellicon COMMAND test_shellicon)
phosphor_apply_test_isolation(test_shellicon)
set_property(TEST test_shellicon APPEND PROPERTY LABELS "phosphorshellwidgets")
phosphor_append_test_environment(test_shellicon "QT_QPA_PLATFORM=offscreen")

if(PHOSPHOR_LIBS_SOURCE_DIR AND EXISTS "${PHOSPHOR_LIBS_SOURCE_DIR}/libs/phosphor-wayland/protocols/ext-image-copy-capture-v1.xml")
    find_package(Wayland REQUIRED COMPONENTS Server)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
    set(_psw_proto_dir "${PHOSPHOR_LIBS_SOURCE_DIR}/libs/phosphor-wayland/protocols")
    set(_psw_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/generated-protocols")
    file(MAKE_DIRECTORY "${_psw_gen_dir}")

    set(_psw_server_srcs)
    foreach(_proto ext-foreign-toplevel-list-v1 ext-image-capture-source-v1 ext-image-copy-capture-v1)
        add_custom_command(
            OUTPUT "${_psw_gen_dir}/${_proto}-server-protocol.h"
                   "${_psw_gen_dir}/${_proto}-protocol.c"
            COMMAND ${WAYLAND_SCANNER} server-header
                    "${_psw_proto_dir}/${_proto}.xml"
                    "${_psw_gen_dir}/${_proto}-server-protocol.h"
            COMMAND ${WAYLAND_SCANNER} private-code
                    "${_psw_proto_dir}/${_proto}.xml"
                    "${_psw_gen_dir}/${_proto}-protocol.c"
            DEPENDS "${_psw_proto_dir}/${_proto}.xml"
            COMMENT "PhosphorShellWidgets tests: generating ${_proto} server code"
        )
        list(APPEND _psw_server_srcs
            "${_psw_gen_dir}/${_proto}-server-protocol.h"
            "${_psw_gen_dir}/${_proto}-protocol.c"
        )
    endforeach()

    # Keep generated C protocol tables in a static helper library so they stay
    # out of the C++ test target and its shared precompiled header.
    add_library(phosphorshellwidgets_test_capture_server STATIC ${_psw_server_srcs})
    set_target_properties(phosphorshellwidgets_test_capture_server PROPERTIES
        UNITY_BUILD OFF
        AUTOMOC OFF
    )
    target_include_directories(phosphorshellwidgets_test_capture_server PUBLIC "${_psw_gen_dir}")
    target_link_libraries(phosphorshellwidgets_test_capture_server PUBLIC Wayland::Server)

    add_executable(test_windowthumbnail test_windowthumbnail.cpp)
    target_compile_features(test_windowthumbnail PRIVATE cxx_std_23)
    target_include_directories(test_windowthumbnail
        PRIVATE
            "${PHOSPHOR_LIBS_SOURCE_DIR}/libs/phosphor-wayland/tests"
    )
    target_link_libraries(test_windowthumbnail
        PRIVATE
            phosphorshellwidgets_test_capture_server
            PhosphorShellWidgetsQml
            PhosphorShellWidgetsQmlplugin
            PhosphorThemeQml
            PhosphorThemeQmlplugin
            PhosphorWayland::PhosphorWayland
            Qt6::Core
            Qt6::Gui
            Qt6::Qml
            Qt6::Quick
            Qt6::WaylandClient
            Qt6::Test
    )
    add_test(NAME test_windowthumbnail COMMAND test_windowthumbnail)
    phosphor_apply_test_isolation(test_windowthumbnail)
    set_property(TEST test_windowthumbnail APPEND PROPERTY LABELS "phosphorshellwidgets")
    set_property(TEST test_windowthumbnail APPEND PROPERTY TIMEOUT 30)
    phosphor_append_test_environment(test_windowthumbnail "QT_QPA_PLATFORM=offscreen")
endif()
