# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# QtQuickTest harness for the Phosphor.Notifications module.
# Cases live in tst_*.qml; tst_notifications.cpp is the QUICK_TEST_MAIN
# entry point. The test links the notifications module + the modules it
# imports (Phosphor.Widgets, Phosphor.Theme) and their plugin registrars.

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick QuickShapes QuickTest Test)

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
add_executable(test_phosphor_shell_notifications tst_notifications.cpp ../../../tests/HeldKey.h
    ../../../tests/QuickTestSetup.h ../../../tests/ShellTestSetup.h)

target_compile_features(test_phosphor_shell_notifications PRIVATE cxx_std_23)

target_link_libraries(test_phosphor_shell_notifications
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickShapes
        Qt6::QuickTest
        PhosphorShell::PhosphorShell
        PhosphorShellNotificationsQml
        PhosphorShellNotificationsQmlplugin
        PhosphorDesign::PhosphorDesignQml
        PhosphorDesignQmlplugin
        PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin

)

add_test(
    NAME test_phosphor_shell_notifications
    COMMAND test_phosphor_shell_notifications -input ${CMAKE_CURRENT_SOURCE_DIR}
)
phosphor_apply_test_isolation(test_phosphor_shell_notifications)
set_property(TEST test_phosphor_shell_notifications APPEND PROPERTY LABELS "phosphorshellnotifications")
phosphor_append_test_environment(test_phosphor_shell_notifications "QT_QPA_PLATFORM=offscreen")

add_executable(test_notificationrules test_notificationrules.cpp)

target_compile_features(test_notificationrules PRIVATE cxx_std_23)

target_link_libraries(test_notificationrules
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::Test
        PhosphorShellNotificationsQml
        PhosphorShellNotificationsQmlplugin
)

add_test(NAME test_notificationrules COMMAND test_notificationrules)
phosphor_apply_test_isolation(test_notificationrules)
set_property(TEST test_notificationrules APPEND PROPERTY LABELS "phosphorshellnotifications")
phosphor_append_test_environment(test_notificationrules "QT_QPA_PLATFORM=offscreen")
