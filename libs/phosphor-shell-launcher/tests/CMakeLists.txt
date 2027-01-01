# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Qt Test harness for the launcher core. Pure C++ over the matcher and the
# .desktop parser; the scanner tests read the fixture tree under
# fixtures/, whose path is compiled in so ctest needs no working directory.

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Test)

# Shared test isolation: a private D-Bus session plus a per-target XDG
# sandbox. Guarded so a standalone `git subtree split` configure of this
# library still works without the top-level module.
# The module lives in phosphor-libs, whose top-level CMakeLists names its cmake/
# directory PHOSPHOR_LIBS_CMAKE_DIR. Guarded so a configure of this library on
# its own, where nothing has set it, still works without the isolation.
if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
endif()

function(phosphorshelllauncher_add_test name)
    add_executable(${name} ${name}.cpp)
    target_compile_features(${name} PRIVATE cxx_std_23)
    target_compile_definitions(${name}
        PRIVATE PHOSPHOR_LAUNCHER_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    )
    target_link_libraries(${name}
        PRIVATE
            Qt6::Core
            Qt6::Test
            PhosphorShellLauncher::PhosphorShellLauncher
    )
    add_test(NAME ${name} COMMAND ${name})
    set_property(TEST ${name} APPEND PROPERTY LABELS "phosphorshelllauncher")
    # Pin the locale, because the names have the order of the locale.
    set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT "LC_ALL=C.UTF-8")
    if(COMMAND phosphor_apply_test_isolation)
        phosphor_apply_test_isolation(${name})
    endif()
endfunction()

phosphorshelllauncher_add_test(test_fuzzymatcher)
phosphorshelllauncher_add_test(test_appcatalog)
# The same in a normal locale. The order of the apps must not change.
add_test(NAME test_appcatalog_locale COMMAND test_appcatalog)
set_property(TEST test_appcatalog_locale APPEND PROPERTY LABELS "phosphorshelllauncher")
set_property(TEST test_appcatalog_locale APPEND PROPERTY ENVIRONMENT "LC_ALL=en_US.UTF-8")
if(COMMAND phosphor_apply_test_isolation)
    phosphor_apply_test_isolation(test_appcatalog test_appcatalog_locale)
endif()
phosphorshelllauncher_add_test(test_appstripmodel)
phosphorshelllauncher_add_test(test_desktopentry)
phosphorshelllauncher_add_test(test_calculatorprovider)
phosphorshelllauncher_add_test(test_commandprovider)
phosphorshelllauncher_add_test(test_actionsprovider)
phosphorshelllauncher_add_test(test_appsprovider)
phosphorshelllauncher_add_test(test_launchermodel)
# The start of an app, with a program of the tests in place of each app.
phosphorshelllauncher_add_test(test_applaunch)
find_package(Qt6 6.11 REQUIRED COMPONENTS DBus)
target_link_libraries(test_applaunch PRIVATE Qt6::DBus)
target_compile_definitions(test_applaunch
    PRIVATE LAUNCHED_APP="$<TARGET_FILE:phosphordesktoplaunch_launchedapp>")
add_dependencies(test_applaunch phosphordesktoplaunch_launchedapp)
# The thread of a look-up. The library does not export it.
phosphorshelllauncher_add_test(test_lookupthread)
target_sources(test_lookupthread PRIVATE ../src/lookupthread.cpp)
target_include_directories(test_lookupthread PRIVATE ../src)
# ClipboardProvider, against a fake service. The provider talks to its
# service purely by name, so the fake is the contract.
phosphorshelllauncher_add_test(test_clipboardprovider)
phosphorshelllauncher_add_test(test_emojiprovider)
# WindowsProvider, against a fake toplevel model. Same reasoning as the
# clipboard test: the source is reached by role and property name, so the
# fake IS the contract.
phosphorshelllauncher_add_test(test_windowsprovider)
phosphorshelllauncher_add_test(test_launcher_benchmark)

# CalculatorProvider's copy path needs a QGuiApplication for the clipboard,
# so it cannot join the guiless helper above: that helper's binaries are
# deliberately QCoreApplication-only, which is what pins the headless
# refusal in test_calculatorprovider.
find_package(Qt6 6.11 REQUIRED COMPONENTS Gui)
add_executable(test_calculatorprovider_clipboard test_calculatorprovider_clipboard.cpp)
target_compile_features(test_calculatorprovider_clipboard PRIVATE cxx_std_23)
target_link_libraries(test_calculatorprovider_clipboard
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Test
        PhosphorShellLauncher::PhosphorShellLauncher
)
add_test(NAME test_calculatorprovider_clipboard COMMAND test_calculatorprovider_clipboard)
set_property(TEST test_calculatorprovider_clipboard APPEND PROPERTY LABELS "phosphorshelllauncher")
set_property(TEST test_calculatorprovider_clipboard APPEND PROPERTY ENVIRONMENT "LC_ALL=C.UTF-8")
set_property(TEST test_calculatorprovider_clipboard APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
if(COMMAND phosphor_apply_test_isolation)
    phosphor_apply_test_isolation(test_calculatorprovider_clipboard)
endif()

# The surface's keyboard contract, as a QtQuickTest over a fake model.
# Links the Phosphor.Launcher module + its registrar, plus the modules it
# imports and their registrars, so the QML engine resolves every import.
find_package(Qt6 6.11 REQUIRED COMPONENTS Gui Qml Quick QuickShapes QuickTest)
add_executable(test_phosphor_shell_launcher_qml tst_launcher_qml.cpp ../../../tests/HeldKey.h
    ../../../tests/QuickTestSetup.h ../../../tests/ShellTestSetup.h)
target_compile_features(test_phosphor_shell_launcher_qml PRIVATE cxx_std_23)
target_link_libraries(test_phosphor_shell_launcher_qml
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickShapes
        Qt6::QuickTest
        PhosphorShell::PhosphorShell
        PhosphorShellLauncherQml
        PhosphorShellLauncherQmlplugin
        PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin
)
add_test(
    NAME test_phosphor_shell_launcher_qml
    COMMAND test_phosphor_shell_launcher_qml -input ${CMAKE_CURRENT_SOURCE_DIR}
)
set_property(TEST test_phosphor_shell_launcher_qml APPEND PROPERTY LABELS "phosphorshelllauncher")
if(COMMAND phosphor_apply_test_isolation)
    phosphor_apply_test_isolation(test_phosphor_shell_launcher_qml)
    phosphor_append_test_environment(test_phosphor_shell_launcher_qml "QT_QPA_PLATFORM=offscreen")
else()
    # The test loads Phosphor.Design. It gets an appearance socket
    # where nothing listens, so the theme never follows the desktop shell of
    # the machine.
    set_property(TEST test_phosphor_shell_launcher_qml APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        "PHOSPHOR_APPEARANCE_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/test_phosphor_shell_launcher_qml-appearance.sock")
endif()
