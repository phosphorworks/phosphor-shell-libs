# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# QtQuickTest harness for the Phosphor.Bar framework. Cases live in
# tst_*.qml; tst_bar.cpp is the QUICK_TEST_MAIN entry point. The test
# links the bar module + the modules it imports (Phosphor.Widgets,
# Phosphor.Theme) and their plugin registrars so the QML engine can
# resolve every import.
#
# Tray interactions use real SNI/dbusmenu exports from a Python fixture.
# Other cases do not launch it.

find_package(Qt6 6.11 REQUIRED COMPONENTS Core DBus Gui Qml Quick QuickShapes QuickTest)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Same private-bus isolation as phosphor-shell-libs/libs/phosphor-shell/tests. The
# tray tests register their own watcher and fixture apps on this private session bus.
# EXISTS-guarded explicit path, not a bare `include(PhosphorTestIsolation)`:
# a bare module name resolves only through the root project's
# CMAKE_MODULE_PATH, so a standalone configure of this library (which the
# repo supports — each lib is meant to stay extractable via `git subtree
# split`) would hard-fail at generate time. Included at the TOP so the
# environment below can route through phosphor_append_test_environment —
# a bare `set_tests_properties(... ENVIRONMENT ...)` after the isolation
# call would replace the whole list and drop the XDG sandbox.
if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
    set(_phosphorshellbar_have_isolation TRUE)
else()
    set(_phosphorshellbar_have_isolation FALSE)
endif()

add_executable(test_phosphor_shell_bar tst_bar.cpp ../../../tests/HeardText.h ../../../tests/HeldKey.h
    ../../../tests/PluralForms.h ../../../tests/QuickTestSetup.h ../../../tests/ShellTestSetup.h)

target_compile_features(test_phosphor_shell_bar PRIVATE cxx_std_23)
target_compile_definitions(test_phosphor_shell_bar PRIVATE
    PHOSPHOR_TRAY_FIXTURE_PYTHON="${Python3_EXECUTABLE}"
    # Real SNI/dbusmenu apps on the test's isolated session bus.
    PHOSPHOR_TRAY_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tray-fixture.py"
)

target_link_libraries(test_phosphor_shell_bar
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickShapes
        Qt6::QuickTest
        PhosphorControl::PhosphorControl
        PhosphorServiceBluetooth::PhosphorServiceBluetooth
        PhosphorServiceMpris::PhosphorServiceMpris
        PhosphorServiceNetwork::PhosphorServiceNetwork
        PhosphorServicePipeWire::PhosphorServicePipeWire
        PhosphorServiceUPower::PhosphorServiceUPower
        # The bar module + its plugin, plus the modules it imports and
        # their plugin registrars (Phosphor.Widgets pulls Phosphor.Theme).
        PhosphorShellBarQml
        PhosphorShellBarQmlplugin
        # BarHost is a PanelWindow, so the pane-state cases need
        # Phosphor.Shell registered too. It is instantiated but never shown:
        # the pane properties are plain QML state and showing it would want a
        # live compositor.
        PhosphorShellQml
        PhosphorShellQmlplugin
        # registerQmlTypes() lives in the C++ library, not the QML module.
        PhosphorShell::PhosphorShell
        PhosphorServiceSni::PhosphorServiceSni
        PhosphorServiceIconTheme::PhosphorServiceIconTheme
        PhosphorShellWidgetsQml
        PhosphorShellWidgetsQmlplugin
        PhosphorThemeQml
        PhosphorThemeQmlplugin
)

add_test(
    NAME test_phosphor_shell_bar
    COMMAND test_phosphor_shell_bar -input ${CMAKE_CURRENT_SOURCE_DIR}
)

if(_phosphorshellbar_have_isolation)
    phosphor_apply_test_isolation(test_phosphor_shell_bar)
    # APPEND, not a bare SET: a plain `set_tests_properties(... ENVIRONMENT
    # ...)` would replace the whole list and drop the XDG sandbox the
    # isolation call just installed.
    phosphor_append_test_environment(test_phosphor_shell_bar "QT_QPA_PLATFORM=offscreen")
    # The sound page must not connect to the sound service of the machine.
    phosphor_append_test_environment(test_phosphor_shell_bar "PIPEWIRE_REMOTE=phosphor-shell-bar-test-none")
    # The offscreen platform waits 5 ms before each frame. The tests of a
    # layout ask for thousands of frames.
    phosphor_append_test_environment(test_phosphor_shell_bar "QT_QPA_UPDATE_IDLE_TIME=0")
else()
    # The bar loads Phosphor.Design and the placement map. They get sockets
    # where nothing listens, so the tests never follow the desktop shell or
    # the placement host of the machine.
    set_tests_properties(test_phosphor_shell_bar PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_UPDATE_IDLE_TIME=0;PIPEWIRE_REMOTE=phosphor-shell-bar-test-none;PHOSPHOR_APPEARANCE_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/test_phosphor_shell_bar-appearance.sock;PHOSPHOR_PLACEMENT_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/test_phosphor_shell_bar-placement.sock"
    )
endif()
set_tests_properties(test_phosphor_shell_bar PROPERTIES
    # LABELS so `ctest -L` can select this lib the way it can every sibling;
    # TIMEOUT because this is a QtQuickTest binary that spins a QML engine,
    # matching the other Quick-backed tests in the tree. Set AFTER the
    # isolation call, which only supplies its 120s default when no TIMEOUT
    # is set yet — last write wins.
    LABELS "phosphorshellbar"
    # The suite has the tests of the whole bar and needs about 40 s, so the
    # limit leaves room for a slower machine.
    TIMEOUT 90
)

# The order of the Bluetooth devices, with no locale and in a normal one.
foreach(_locale C en_US)
    set(_test test_phosphor_shell_bar_names_${_locale})
    add_test(
        NAME ${_test}
        COMMAND test_phosphor_shell_bar -input ${CMAKE_CURRENT_SOURCE_DIR}/tst_quick_services.qml
                QuickServicePanels::test_the_bluetooth_devices_have_the_order_of_their_names
    )
    if(_phosphorshellbar_have_isolation)
        phosphor_apply_test_isolation(test_phosphor_shell_bar ${_test})
    else()
        set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT
            "PHOSPHOR_APPEARANCE_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/${_test}-appearance.sock"
            "PHOSPHOR_PLACEMENT_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/${_test}-placement.sock")
    endif()
    set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen" "PIPEWIRE_REMOTE=phosphor-shell-bar-test-none" "LC_ALL=${_locale}.UTF-8")
    set_property(TEST ${_test} APPEND PROPERTY LABELS "phosphorshellbar")
endforeach()

# The dates of the clock and of the calendar west and east of UTC, and in
# languages other than English. A zone that the system does not know becomes UTC
# without a message. So the zones are POSIX rules, which need no zone data, and
# the test compares the offset in January, in minutes east of UTC.
function(_phosphorshellbar_add_date_test name zone offset)
    set(_test test_phosphor_shell_bar_dates_${name})
    add_test(
        NAME ${_test}
        COMMAND test_phosphor_shell_bar -input ${CMAKE_CURRENT_SOURCE_DIR}
                BarChips::test_theClockNamesTheLocalDate
                BarChips::test_theClockNamesTheDateAroundMidnight
                CalendarNavigation::test_todayUsesTheLocalCalendarDate
                CalendarNavigation::test_theHeadingHasTheLanguageOfTheLocale
                CalendarNavigation::test_aDayHasTheLanguageOfTheLocale
    )
    if(_phosphorshellbar_have_isolation)
        phosphor_apply_test_isolation(test_phosphor_shell_bar ${_test})
    else()
        set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT
            "PHOSPHOR_APPEARANCE_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/${_test}-appearance.sock"
            "PHOSPHOR_PLACEMENT_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/${_test}-placement.sock")
    endif()
    set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen" "PIPEWIRE_REMOTE=phosphor-shell-bar-test-none"
        "TZ=${zone}" "PHOSPHOR_TEST_UTC_OFFSET=${offset}" ${ARGN})
    set_property(TEST ${_test} APPEND PROPERTY LABELS "phosphorshellbar")
endfunction()
_phosphorshellbar_add_date_test(utc UTC0 0)
_phosphorshellbar_add_date_test(west "CST6CDT,M3.2.0,M11.1.0" -360)
_phosphorshellbar_add_date_test(east JST-9 540)
_phosphorshellbar_add_date_test(german UTC0 0 "LC_ALL=de_DE.UTF-8" "PHOSPHOR_TEST_LOCALE=de_DE")
_phosphorshellbar_add_date_test(polish UTC0 0 "LC_ALL=pl_PL.UTF-8" "PHOSPHOR_TEST_LOCALE=pl_PL")
_phosphorshellbar_add_date_test(japanese UTC0 0 "LC_ALL=ja_JP.UTF-8" "PHOSPHOR_TEST_LOCALE=ja_JP")
