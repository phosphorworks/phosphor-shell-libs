# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

find_package(Qt6 6.11 REQUIRED COMPONENTS Gui Test)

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
    # module-level state that does not exist without the module.
    function(phosphor_apply_test_isolation _target)
    endfunction()
    function(phosphor_append_test_environment _test_name)
        set_property(TEST ${_test_name} APPEND PROPERTY ENVIRONMENT ${ARGN})
    endfunction()
endif()
function(_phosphorservicebrightness_test target source)
    add_executable(${target} ${source})
    target_link_libraries(${target}
        PRIVATE
            Qt6::Test
            PhosphorServiceBrightness::PhosphorServiceBrightness
    )
    add_test(NAME ${target} COMMAND ${target})
    phosphor_apply_test_isolation(${target})
    # APPEND, never a bare SET: `set_tests_properties(... PROPERTIES
    # ENVIRONMENT ...)` REPLACES the whole list and would drop the XDG
    # sandbox `phosphor_apply_test_isolation` just installed.
    phosphor_append_test_environment(${target} "QT_QPA_PLATFORM=offscreen")
    set_tests_properties(${target} PROPERTIES
            LABELS "phosphorservicebrightness"
    )
endfunction()

# Smoke test: exercises the library contract against a fake sysfs tree and an
# in-process fake logind session. Covers QML registration idempotency, sysfs
# enumeration with the kbd_backlight filter, percentage math with zero-max
# safety, the logind write path (including the late session-path binding), the
# external-display (DDC/CI) device surface, live watcher updates, and the
# model's add/remove/dataChanged transactions.
_phosphorservicebrightness_test(test_phosphorservicebrightness_smoke test_smoke.cpp)
_phosphorservicebrightness_test(test_phosphorservicebrightness_store test_brightnessstore.cpp)
_phosphorservicebrightness_test(test_phosphorservicebrightness_benchmark test_brightness_benchmark.cpp)

# The worker of the external monitors, with a fake backend that can hang. The
# test compiles the sources of the library, because the library does not export
# its internal types. It does so without libddcutil, so the test cannot open a
# real monitor.
_phosphorservicebrightness_test(test_phosphorservicebrightness_monitorworker test_monitorworker.cpp)
target_sources(test_phosphorservicebrightness_monitorworker PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include/PhosphorServiceBrightness/BrightnessDevice.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../include/PhosphorServiceBrightness/BrightnessHost.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../include/PhosphorServiceBrightness/BrightnessDeviceModel.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/brightnessdevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/brightnessdevicemodel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/brightnesshost.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/brightnessstore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/monitoroutputs.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/monitorworker.cpp
)
target_compile_definitions(test_phosphorservicebrightness_monitorworker
    PRIVATE PHOSPHORSERVICEBRIGHTNESS_STATIC_DEFINE
)
target_include_directories(test_phosphorservicebrightness_monitorworker
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../src
        ${CMAKE_CURRENT_SOURCE_DIR}/../include
)
target_link_libraries(test_phosphorservicebrightness_monitorworker PRIVATE Qt6::DBus Qt6::Gui PhosphorDBus::PhosphorDBus)
# Two of the sources have a constant of the same name, as in the library target.
set_target_properties(test_phosphorservicebrightness_monitorworker PROPERTIES UNITY_BUILD OFF)
set_tests_properties(test_phosphorservicebrightness_monitorworker PROPERTIES TIMEOUT 60)
