# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# QtQuickTest harness for Phosphor.Dashboard. Cases live in tst_*.qml;
# tst_dashboard.cpp is the QUICK_TEST_MAIN entry point. The test links
# the module + the modules it imports (Phosphor.Design, Phosphor.Widgets,
# Phosphor.Theme) and their plugin registrars so the QML engine can resolve
# every import. No placement host and no PlacementMap singleton: the cases bind fakes.

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes QuickTest Test)

# Shared test isolation: a placement socket where nothing listens (ShortcutCatalog
# connects on construction, and no test may read from the host of the developer),
# a private D-Bus session and a per-target XDG sandbox.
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
    # load Phosphor.Design. Each test still gets an appearance socket and a
    # placement socket where nothing listens, so nothing follows the desktop
    # shell or the shortcuts of the machine.
    function(phosphor_apply_test_isolation _target)
        set_property(TEST ${_target} APPEND PROPERTY ENVIRONMENT
            "PHOSPHOR_APPEARANCE_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/${_target}-appearance.sock"
            "PHOSPHOR_PLACEMENT_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/${_target}-placement.sock")
    endfunction()
    function(phosphor_append_test_environment _test_name)
        set_property(TEST ${_test_name} APPEND PROPERTY ENVIRONMENT ${ARGN})
    endfunction()
endif()
add_executable(test_phosphor_shell_dashboard tst_dashboard.cpp ../../../tests/HeldKey.h
    ../../../tests/PluralForms.h ../../../tests/QuickTestSetup.h)

target_compile_features(test_phosphor_shell_dashboard PRIVATE cxx_std_23)

target_link_libraries(test_phosphor_shell_dashboard
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickShapes
        Qt6::QuickTest
        PhosphorShellDashboardQml
        PhosphorShellDashboardQmlplugin
        PhosphorDesign::PhosphorDesignQml
        PhosphorDesignQmlplugin
        PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin
)

add_test(
    NAME test_phosphor_shell_dashboard
    COMMAND test_phosphor_shell_dashboard -input ${CMAKE_CURRENT_SOURCE_DIR}
)
phosphor_apply_test_isolation(test_phosphor_shell_dashboard)
set_property(TEST test_phosphor_shell_dashboard APPEND PROPERTY LABELS "phosphorshelldashboard")
phosphor_append_test_environment(test_phosphor_shell_dashboard "QT_QPA_PLATFORM=offscreen")

qt_add_executable(test_shortcutreferencemodel
    test_shortcutreferencemodel.cpp
    ../src/shortcutreferencestore.cpp
    ../src/shortcutreferencemodel.cpp
)
target_link_libraries(test_shortcutreferencemodel PRIVATE Qt6::Test Qt6::Gui Qt6::Qml)
add_test(NAME test_shortcutreferencemodel COMMAND test_shortcutreferencemodel)
phosphor_apply_test_isolation(test_shortcutreferencemodel)
set_property(TEST test_shortcutreferencemodel APPEND PROPERTY LABELS "phosphorshelldashboard")

qt_add_executable(test_shortcutreferencestore
    test_shortcutreferencestore.cpp
    ../src/shortcutreferencestore.cpp
)
target_link_libraries(test_shortcutreferencestore PRIVATE Qt6::Test Qt6::Gui)
add_test(NAME test_shortcutreferencestore COMMAND test_shortcutreferencestore)
phosphor_apply_test_isolation(test_shortcutreferencestore)
set_property(TEST test_shortcutreferencestore APPEND PROPERTY LABELS "phosphorshelldashboard")

qt_add_executable(test_shortcutcatalog test_shortcutcatalog.cpp ../src/shortcutcatalog.cpp)
target_link_libraries(test_shortcutcatalog PRIVATE Qt6::Test Qt6::Qml PhosphorIpc::PhosphorIpcCore)
add_test(NAME test_shortcutcatalog COMMAND test_shortcutcatalog)
phosphor_apply_test_isolation(test_shortcutcatalog)
set_property(TEST test_shortcutcatalog APPEND PROPERTY LABELS "phosphorshelldashboard")

qt_add_executable(test_shortcutreferencemodel_benchmark
    test_shortcutreferencemodel_benchmark.cpp
    ../src/shortcutreferencestore.cpp
    ../src/shortcutreferencemodel.cpp
    ../src/shortcutcatalog.cpp
)
target_link_libraries(test_shortcutreferencemodel_benchmark
    PRIVATE
        Qt6::Test
        Qt6::Gui
        Qt6::Qml
        PhosphorIpc::PhosphorIpcCore
)
add_test(NAME test_shortcutreferencemodel_benchmark COMMAND test_shortcutreferencemodel_benchmark)
phosphor_apply_test_isolation(test_shortcutreferencemodel_benchmark)
set_property(TEST test_shortcutreferencemodel_benchmark APPEND PROPERTY LABELS "phosphorshelldashboard")
