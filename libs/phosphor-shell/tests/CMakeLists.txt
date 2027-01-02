# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

find_package(Qt6 6.11 REQUIRED COMPONENTS Test Qml Quick)


# Shared test isolation: a private D-Bus session (so a test that touches D-Bus
# cannot activate the INSTALLED daemon, which then holds the test's stdout pipe
# open and hangs ctest after the test itself passed) plus a per-target XDG
# sandbox (so nothing writes into the developer's real ~/.config).
#
# EXISTS-guarded explicit path, not a bare `include(PhosphorTestIsolation)`:
# a bare module name resolves only through the root project's
# CMAKE_MODULE_PATH, so a standalone configure of this library (which the
# repo supports — each lib is meant to stay extractable via `git subtree
# split`) would hard-fail at generate time. Included ONCE, at the
# top, so every add_test below can isolate right where it registers; a second
# include-and-apply block would double-append the XDG environment.
if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
    set(_phosphorshell_have_isolation TRUE)
else()
    set(_phosphorshell_have_isolation FALSE)
endif()

# Isolation + per-test environment through ONE seam. With the helper present
# the environment goes through phosphor_append_test_environment — a bare
# `set_tests_properties(... ENVIRONMENT ...)` REPLACES the whole list and
# would silently drop the XDG sandbox the isolation call just installed. On a
# standalone configure (helper absent) the raw SET is the only writer, so it
# is safe there and keeps the offscreen QPA the tests rely on.
function(phosphorshell_isolate_test name env)
    if(_phosphorshell_have_isolation)
        phosphor_apply_test_isolation(${name})
        phosphor_append_test_environment(${name} "${env}")
    else()
        # Nothing listens there, so a PlacementMap never finds the host of the machine.
        set_tests_properties(${name} PROPERTIES ENVIRONMENT
            "${env};PHOSPHOR_PLACEMENT_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/${name}-placement.sock")
    endif()
endfunction()

# Smoke test for the security boundary in ShellLoader (path-traversal /
# absolute-path / dotfile rejection). Adding more PhosphorShell tests
# in this directory keeps them under one CTest target prefix.
add_executable(test_phosphorshell_shellloader test_shellloader.cpp)
target_link_libraries(test_phosphorshell_shellloader
    PRIVATE
        # The test names the app's folder (ShellLoader and the wallpaper store).
        PhosphorPaths::PhosphorPaths
        Qt6::Test
        PhosphorShell::PhosphorShell
)
add_test(NAME test_phosphorshell_shellloader COMMAND test_phosphorshell_shellloader)
phosphorshell_isolate_test(test_phosphorshell_shellloader "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_shellloader PROPERTIES
    LABELS "phosphorshell"
)

# Toplevels facade, covering the `activeToplevel` accessor's no-compositor
# contract. Needs no QML: the accessor is pure C++ and the offscreen QPA
# gives the inert-manager state the assertions are about.
add_executable(test_phosphorshell_toplevels test_toplevels.cpp)
target_link_libraries(test_phosphorshell_toplevels
    PRIVATE
        Qt6::Test
        PhosphorShell::PhosphorShell
)
add_test(NAME test_phosphorshell_toplevels COMMAND test_phosphorshell_toplevels)
phosphorshell_isolate_test(test_phosphorshell_toplevels "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_toplevels PROPERTIES
    LABELS "phosphorshell"
)

# PanelWindow::visibleBand — the input-region arithmetic. Pure and static,
# so it needs no Wayland surface and no QML.
add_executable(test_phosphorshell_panelwindow_inputregion test_panelwindow_inputregion.cpp)
target_link_libraries(test_phosphorshell_panelwindow_inputregion
    PRIVATE
        Qt6::Test
        PhosphorShell::PhosphorShell
)
add_test(NAME test_phosphorshell_panelwindow_inputregion COMMAND test_phosphorshell_panelwindow_inputregion)
phosphorshell_isolate_test(test_phosphorshell_panelwindow_inputregion "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_panelwindow_inputregion PROPERTIES
    LABELS "phosphorshell"
)

# PanelWindow property setters: the clamps (thickness floor of 1, shadow /
# carve floor of 0) and the change-gated notifies. ShellEngine feeds
# thickness() straight into visibleBand, so a broken clamp bypasses the
# band math's tested degenerate-input guard.
add_executable(test_phosphorshell_panelwindow_setters test_panelwindow_setters.cpp)
target_link_libraries(test_phosphorshell_panelwindow_setters
    PRIVATE
        Qt6::Test
        PhosphorShell::PhosphorShell
)
add_test(NAME test_phosphorshell_panelwindow_setters COMMAND test_phosphorshell_panelwindow_setters)
phosphorshell_isolate_test(test_phosphorshell_panelwindow_setters "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_panelwindow_setters PROPERTIES
    LABELS "phosphorshell"
)

# Workspaces: the QML-facing singleton and model over a backend the test
# drives, the ext-workspace-v1 client state without the wire, and the client
# against a libwayland server in the test process. None needs a compositor.
# They include the library's private headers from src/.
find_package(Wayland REQUIRED COMPONENTS Server)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
set(_phosphorshell_test_gen_dir ${CMAKE_CURRENT_BINARY_DIR}/generated-protocols)
file(MAKE_DIRECTORY ${_phosphorshell_test_gen_dir})
add_custom_command(
    OUTPUT ${_phosphorshell_test_gen_dir}/ext-workspace-v1-server-protocol.h
           ${_phosphorshell_test_gen_dir}/ext-workspace-v1-protocol.c
    COMMAND ${WAYLAND_SCANNER} server-header
            ${CMAKE_CURRENT_SOURCE_DIR}/../protocols/ext-workspace-v1.xml
            ${_phosphorshell_test_gen_dir}/ext-workspace-v1-server-protocol.h
    COMMAND ${WAYLAND_SCANNER} private-code
            ${CMAKE_CURRENT_SOURCE_DIR}/../protocols/ext-workspace-v1.xml
            ${_phosphorshell_test_gen_dir}/ext-workspace-v1-protocol.c
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../protocols/ext-workspace-v1.xml
    COMMENT "PhosphorShell tests: generating the ext-workspace-v1 server code"
)

foreach(_name workspaces workspacestate extworkspaceclient)
    add_executable(test_phosphorshell_${_name} test_${_name}.cpp)
    target_include_directories(test_phosphorshell_${_name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
    target_link_libraries(test_phosphorshell_${_name}
        PRIVATE
            Qt6::Test
            PhosphorShell::PhosphorShell
    )
    add_test(NAME test_phosphorshell_${_name} COMMAND test_phosphorshell_${_name})
    phosphorshell_isolate_test(test_phosphorshell_${_name} "QT_QPA_PLATFORM=offscreen")
    set_tests_properties(test_phosphorshell_${_name} PROPERTIES LABELS "phosphorshell" TIMEOUT 30)
endforeach()
# The protocol's interface tables for the test's server side. A static
# library of its own, so the C file stays out of the C++ test target and its
# shared precompiled header.
add_library(phosphorshell_test_extworkspace_server STATIC
    ${_phosphorshell_test_gen_dir}/ext-workspace-v1-server-protocol.h
    ${_phosphorshell_test_gen_dir}/ext-workspace-v1-protocol.c
)
target_include_directories(phosphorshell_test_extworkspace_server PUBLIC ${_phosphorshell_test_gen_dir})
target_link_libraries(phosphorshell_test_extworkspace_server PUBLIC Wayland::Server)
target_link_libraries(test_phosphorshell_extworkspaceclient
    PRIVATE
        phosphorshell_test_extworkspace_server
        Qt6::WaylandClient
)

# PlacementMapParser: the connection-free JSON → cells half of the bar's placement
# map, plus the forScreen() ownership guard. No placement host runs, so the
# screen must read as mode -1 with no cells.
add_executable(test_phosphorshell_placementmapparser test_placementmapparser.cpp)
target_link_libraries(test_phosphorshell_placementmapparser
    PRIVATE
        Qt6::Test
        Qt6::Qml
        PhosphorShell::PhosphorShell
)
add_test(NAME test_phosphorshell_placementmapparser COMMAND test_phosphorshell_placementmapparser)
phosphorshell_isolate_test(test_phosphorshell_placementmapparser "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_placementmapparser PROPERTIES LABELS "phosphorshell")

add_executable(test_phosphorshell_placementmap_live test_placementmap_live.cpp)
target_include_directories(test_phosphorshell_placementmap_live PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(test_phosphorshell_placementmap_live PRIVATE
    Qt6::Test PhosphorIpc::PhosphorIpcCore PhosphorShell::PhosphorShell)
add_test(NAME test_phosphorshell_placementmap_live COMMAND test_phosphorshell_placementmap_live)
phosphorshell_isolate_test(test_phosphorshell_placementmap_live "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_placementmap_live PROPERTIES LABELS "phosphorshell")


# PerScreenPanels: the per-screen panel instantiator. Registers its types
# into a test-local URI, so it needs neither a shell file nor a layer-shell
# compositor.
add_executable(test_phosphorshell_perscreenpanels test_perscreenpanels.cpp)
target_link_libraries(test_phosphorshell_perscreenpanels
    PRIVATE
        Qt6::Test
        Qt6::Qml
        Qt6::Quick
        PhosphorShell::PhosphorShell
)
add_test(NAME test_phosphorshell_perscreenpanels COMMAND test_phosphorshell_perscreenpanels)
# TWO screens, via the offscreen plugin's configfile option. The default
# offscreen platform reports exactly one, and with one output "kept the
# delegate's own screen binding" and "assigned the row's screen" are the same
# pointer — so anExplicitScreenBindingIsNotOverwritten could only ever skip.
# It runs for real with this. Load-bearing: routed through the isolation seam
# so nothing can later wipe it with a bare ENVIRONMENT SET.
phosphorshell_isolate_test(test_phosphorshell_perscreenpanels
    "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_SOURCE_DIR}/two-screens.json")
set_tests_properties(test_phosphorshell_perscreenpanels PROPERTIES
    LABELS "phosphorshell"
    TIMEOUT 30
)

# PerScreen QML helper. Loads PerScreen.qml directly from
# the source tree via QQmlComponent::setData with a path-imported
# directory, so the test doesn't depend on the Phosphor.Shell static
# plugin being importable from a unit-test binary.
# perscreen_fakemodel.h declares a Q_OBJECT subclass of QAbstractListModel.
# AUTOMOC needs it listed as a source so the moc'd vtable / staticMetaObject
# get generated and linked into this target.
add_executable(test_phosphorshell_perscreen
    test_perscreen.cpp
    perscreen_fakemodel.h
)
target_link_libraries(test_phosphorshell_perscreen
    PRIVATE
        Qt6::Test
        Qt6::Qml
        Qt6::Quick
        PhosphorShell::PhosphorShell
)
# Source-dir path to the QML directory holding PerScreen.qml. Embedded
# at compile time so the test doesn't need install or relative-path
# resolution from $CWD.
target_compile_definitions(test_phosphorshell_perscreen
    PRIVATE
        PERSCREEN_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../qml/Phosphor/Shell"
)
add_test(NAME test_phosphorshell_perscreen COMMAND test_phosphorshell_perscreen)
phosphorshell_isolate_test(test_phosphorshell_perscreen "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_perscreen PROPERTIES
    LABELS "phosphorshell"
    TIMEOUT 30
)

# The PersistentProperties scan, for state declared inside a PanelWindow.
# materializePanels detaches panels from the QML root, so a findChildren
# from the root alone cannot see them. Builds a real shell against the mock
# layer-shell transport, which is why this links PhosphorLayer directly and
# reaches into that library's test mocks.
add_executable(test_phosphorshell_persistentproperties_scan test_persistentproperties_scan.cpp)
target_link_libraries(test_phosphorshell_persistentproperties_scan
    PRIVATE
        # The test names the app's folder (ShellLoader and the wallpaper store).
        PhosphorPaths::PhosphorPaths
        Qt6::Test
        Qt6::Qml
        Qt6::Quick
        PhosphorShell::PhosphorShell
        PhosphorShell::PhosphorShellQml
        PhosphorShellQmlplugin
        PhosphorLayer::PhosphorLayer
)
add_test(NAME test_phosphorshell_persistentproperties_scan COMMAND test_phosphorshell_persistentproperties_scan)
phosphorshell_isolate_test(test_phosphorshell_persistentproperties_scan "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_persistentproperties_scan PROPERTIES
    LABELS "phosphorshell"
    TIMEOUT 60
)

# ShellEngine::addEngineEnvironment: each engine of a load and of a reload sees
# the variable, and the shell QML does not. Builds a real shell against the
# mock layer-shell transport, as the PersistentProperties scan does.
add_executable(test_phosphorshell_engineenvironment test_engineenvironment.cpp)
target_link_libraries(test_phosphorshell_engineenvironment
    PRIVATE
        # The test names the app's folder (ShellLoader and the wallpaper store).
        PhosphorPaths::PhosphorPaths
        Qt6::Test
        Qt6::Qml
        Qt6::Quick
        PhosphorShell::PhosphorShell
        PhosphorShell::PhosphorShellQml
        PhosphorShellQmlplugin
        PhosphorLayer::PhosphorLayer
)
add_test(NAME test_phosphorshell_engineenvironment COMMAND test_phosphorshell_engineenvironment)
phosphorshell_isolate_test(test_phosphorshell_engineenvironment "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_engineenvironment PROPERTIES
    LABELS "phosphorshell"
    TIMEOUT 60
)

# The input-region re-arm on interactiveThickness. Needs a materialized
# panel, so it builds a real shell against the mock layer-shell transport.
add_executable(test_phosphorshell_inputregion_rearm test_inputregion_rearm.cpp)
target_link_libraries(test_phosphorshell_inputregion_rearm
    PRIVATE
        # The test names the app's folder (ShellLoader and the wallpaper store).
        PhosphorPaths::PhosphorPaths
        Qt6::Test
        Qt6::Qml
        Qt6::Quick
        PhosphorShell::PhosphorShell
        PhosphorShell::PhosphorShellQml
        PhosphorShellQmlplugin
        PhosphorLayer::PhosphorLayer
)
add_test(NAME test_phosphorshell_inputregion_rearm COMMAND test_phosphorshell_inputregion_rearm)
phosphorshell_isolate_test(test_phosphorshell_inputregion_rearm "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_inputregion_rearm PROPERTIES
    LABELS "phosphorshell"
    TIMEOUT 60
)

# A screen change does not rebuild the shell: the panels follow their outputs.
# Builds a real shell against the mock layer-shell transport and two offscreen
# screens. Qt6::GuiPrivate is for QWindowSystemInterface, which reports the
# mode change of a screen the way a platform plugin does.
add_executable(test_phosphorshell_shellengine_screens test_shellengine_screens.cpp)
target_link_libraries(test_phosphorshell_shellengine_screens
    PRIVATE
        # The test names the app's folder (ShellLoader and the wallpaper store).
        PhosphorPaths::PhosphorPaths
        Qt6::Test
        Qt6::Qml
        Qt6::Quick
        Qt6::GuiPrivate
        PhosphorShell::PhosphorShell
        PhosphorShell::PhosphorShellQml
        PhosphorShellQmlplugin
        PhosphorLayer::PhosphorLayer
)
add_test(NAME test_phosphorshell_shellengine_screens COMMAND test_phosphorshell_shellengine_screens)
phosphorshell_isolate_test(test_phosphorshell_shellengine_screens
    "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_SOURCE_DIR}/two-screens.json")
set_tests_properties(test_phosphorshell_shellengine_screens PROPERTIES
    LABELS "phosphorshell"
    TIMEOUT 60
)

# The model of the screens, when the primary output goes away. Qt6::GuiPrivate is
# for QWindowSystemInterface, which adds and removes a screen the way a platform
# plugin does.
add_executable(test_phosphorshell_screenmodel test_screenmodel.cpp)
target_link_libraries(test_phosphorshell_screenmodel
    PRIVATE
        Qt6::Test
        Qt6::GuiPrivate
        PhosphorShell::PhosphorShell
        PhosphorLayer::PhosphorLayer
)
add_test(NAME test_phosphorshell_screenmodel COMMAND test_phosphorshell_screenmodel)
phosphorshell_isolate_test(test_phosphorshell_screenmodel "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_screenmodel PROPERTIES
    LABELS "phosphorshell"
    TIMEOUT 30
)

# The rule for a held Escape, in windows that no compositor shows.
add_executable(test_phosphorshell_shellengine_keys test_shellengine_keys.cpp ../../../tests/HeldKey.h)
target_link_libraries(test_phosphorshell_shellengine_keys
    PRIVATE
        Qt6::Test
        Qt6::Quick
        PhosphorShell::PhosphorShell
)
add_test(NAME test_phosphorshell_shellengine_keys COMMAND test_phosphorshell_shellengine_keys)
phosphorshell_isolate_test(test_phosphorshell_shellengine_keys "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_shellengine_keys PROPERTIES
    LABELS "phosphorshell"
)

# WallpaperService as the shell's own wallpaper store: the per-screen map,
# the preview layer, and persistence.
add_executable(test_phosphorshell_wallpaperservice test_wallpaperservice.cpp)
target_link_libraries(test_phosphorshell_wallpaperservice
    PRIVATE
        Qt6::Test
        Qt6::Gui
        PhosphorShell::PhosphorShell
)
add_test(NAME test_phosphorshell_wallpaperservice COMMAND test_phosphorshell_wallpaperservice)
phosphorshell_isolate_test(test_phosphorshell_wallpaperservice "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_wallpaperservice PROPERTIES
    LABELS "phosphorshell"
    TIMEOUT 30
)

qt_add_executable(test_phosphorshell_systemstats test_systemstats.cpp)
target_link_libraries(test_phosphorshell_systemstats PRIVATE Qt6::Test PhosphorShell::PhosphorShell)
add_test(NAME test_phosphorshell_systemstats COMMAND test_phosphorshell_systemstats)
phosphorshell_isolate_test(test_phosphorshell_systemstats "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_systemstats PROPERTIES LABELS "phosphorshell" TIMEOUT 30)

add_executable(test_phosphorshell_benchmark test_shell_benchmark.cpp)
target_include_directories(test_phosphorshell_benchmark PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(test_phosphorshell_benchmark PRIVATE Qt6::Test PhosphorShell::PhosphorShell)
add_test(NAME test_phosphorshell_benchmark COMMAND test_phosphorshell_benchmark)
phosphorshell_isolate_test(test_phosphorshell_benchmark "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_benchmark PROPERTIES LABELS "phosphorshell" TIMEOUT 60)

add_executable(test_phosphorshell_procparser test_procparser.cpp ../src/procparser.cpp)
target_compile_features(test_phosphorshell_procparser PRIVATE cxx_std_23)
target_link_libraries(test_phosphorshell_procparser PRIVATE Qt6::Core Qt6::Test)
add_test(NAME test_phosphorshell_procparser COMMAND test_phosphorshell_procparser)
phosphorshell_isolate_test(test_phosphorshell_procparser "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_procparser PROPERTIES LABELS "phosphorshell" TIMEOUT 30)

add_executable(test_phosphorshell_popupwindow test_popupwindow.cpp)
target_include_directories(test_phosphorshell_popupwindow PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(test_phosphorshell_popupwindow
    PRIVATE
        Qt6::Test
        Qt6::Quick
        Qt6::WaylandClient
        Qt6::WaylandClientPrivate
        PhosphorShell::PhosphorShell
)
add_test(NAME test_phosphorshell_popupwindow COMMAND test_phosphorshell_popupwindow)
phosphorshell_isolate_test(test_phosphorshell_popupwindow "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorshell_popupwindow PROPERTIES LABELS "phosphorshell" TIMEOUT 30)

# The mock layer-shell transport lives in phosphor-layer's own test tree, which
# is not an exported interface. Name the directory explicitly so the include
# reads `mocks/mocktransport.h`, the same spelling phosphor-layer's tests use.
# The previous `../../phosphor-layer/tests/mocks/...` form resolved only by
# accident, through an -I that the PhosphorLayer link happens to contribute,
# and would have broken silently the moment that link changed.
foreach(_mock_consumer test_phosphorshell_persistentproperties_scan
                       test_phosphorshell_engineenvironment
                       test_phosphorshell_inputregion_rearm
                       test_phosphorshell_shellengine_screens)
    if(TARGET ${_mock_consumer})
        target_include_directories(${_mock_consumer}
            PRIVATE ${PHOSPHOR_LIBS_SOURCE_DIR}/libs/phosphor-layer/tests)
    endif()
endforeach()
