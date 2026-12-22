# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

find_package(Qt6 6.11 REQUIRED COMPONENTS Test)

# Shared test isolation from phosphor-libs (a private D-Bus session and a
# per-target XDG sandbox). The guard covers a configure of this library on its
# own, where nothing has set PHOSPHOR_LIBS_CMAKE_DIR.
if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
else()
    function(phosphor_apply_test_isolation _target)
    endfunction()
    function(phosphor_append_test_environment _test_name)
        set_property(TEST ${_test_name} APPEND PROPERTY ENVIRONMENT ${ARGN})
    endfunction()
endif()

function(_phosphorservicenightlight_register target)
    add_test(NAME ${target} COMMAND ${target})
    phosphor_apply_test_isolation(${target})
    # APPEND, never a bare SET: set_tests_properties(... ENVIRONMENT ...)
    # replaces the list and would drop the sandbox installed above.
    phosphor_append_test_environment(${target} "QT_QPA_PLATFORM=offscreen")
    set_tests_properties(${target} PROPERTIES LABELS "phosphorservicenightlight")
endfunction()

# Color temperature to white point and gamma table (the exported math).
add_executable(test_phosphorservicenightlight_colortemperature test_colortemperature.cpp)
target_link_libraries(test_phosphorservicenightlight_colortemperature
    PRIVATE Qt6::Test PhosphorServiceNightLight::PhosphorServiceNightLight
)
_phosphorservicenightlight_register(test_phosphorservicenightlight_colortemperature)

# Schedule evaluation and the sun's position at injected moments. Compiles the
# internal sources directly, so they stay unexported.
add_executable(test_phosphorservicenightlight_schedule
    test_schedule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/schedule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/solarposition.cpp
)
target_include_directories(test_phosphorservicenightlight_schedule
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src
)
target_link_libraries(test_phosphorservicenightlight_schedule PRIVATE Qt6::Test)
_phosphorservicenightlight_register(test_phosphorservicenightlight_schedule)

# NightLight's state transitions over a fake GammaBackend and an injected clock,
# plus the production object's inert construction without a Wayland session.
add_executable(test_phosphorservicenightlight_nightlight test_nightlight.cpp)
target_link_libraries(test_phosphorservicenightlight_nightlight
    PRIVATE Qt6::Test PhosphorServiceNightLight::PhosphorServiceNightLight
)
_phosphorservicenightlight_register(test_phosphorservicenightlight_nightlight)

# QObject-free NightLightStore, generational inhibition table, writeGammaTable,
# zero-allocation steady-state checks, and reentrant signal teardown.
add_executable(test_phosphorservicenightlight_store test_nightlightstore.cpp)
target_link_libraries(test_phosphorservicenightlight_store
    PRIVATE Qt6::Test PhosphorServiceNightLight::PhosphorServiceNightLight
)
_phosphorservicenightlight_register(test_phosphorservicenightlight_store)

# CPU and heap-allocation benchmarks for color math, schedules, and NightLight state churn.
add_executable(test_phosphorservicenightlight_benchmark
    test_nightlight_benchmark.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/schedule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/solarposition.cpp
)
target_include_directories(test_phosphorservicenightlight_benchmark
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src
)
target_link_libraries(test_phosphorservicenightlight_benchmark
    PRIVATE Qt6::Test PhosphorServiceNightLight::PhosphorServiceNightLight
)
_phosphorservicenightlight_register(test_phosphorservicenightlight_benchmark)

# WaylandGammaBackend against an in-process libwayland server over a socket
# pair: wl_output v4 binding, metadata/done handling, wl_output_release on
# v3/v4 removal and teardown, and v1/v2 destroy fallback.
find_package(Wayland REQUIRED COMPONENTS Client Server)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
set(_nl_test_gen_dir ${CMAKE_CURRENT_BINARY_DIR}/generated-protocols)
file(MAKE_DIRECTORY ${_nl_test_gen_dir})
add_custom_command(
    OUTPUT ${_nl_test_gen_dir}/wlr-gamma-control-unstable-v1-server-protocol.h
           ${_nl_test_gen_dir}/wlr-gamma-control-unstable-v1-protocol.c
    COMMAND ${WAYLAND_SCANNER} server-header
            ${CMAKE_CURRENT_SOURCE_DIR}/../protocols/wlr-gamma-control-unstable-v1.xml
            ${_nl_test_gen_dir}/wlr-gamma-control-unstable-v1-server-protocol.h
    COMMAND ${WAYLAND_SCANNER} private-code
            ${CMAKE_CURRENT_SOURCE_DIR}/../protocols/wlr-gamma-control-unstable-v1.xml
            ${_nl_test_gen_dir}/wlr-gamma-control-unstable-v1-protocol.c
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../protocols/wlr-gamma-control-unstable-v1.xml
    COMMENT "PhosphorServiceNightLight tests: generating wlr-gamma-control server code"
)

add_library(phosphorservicenightlight_test_gamma_server STATIC
    ${_nl_test_gen_dir}/wlr-gamma-control-unstable-v1-server-protocol.h
    ${_nl_test_gen_dir}/wlr-gamma-control-unstable-v1-protocol.c
)
set_target_properties(phosphorservicenightlight_test_gamma_server PROPERTIES UNITY_BUILD OFF AUTOMOC OFF)
target_include_directories(phosphorservicenightlight_test_gamma_server PUBLIC ${_nl_test_gen_dir})
target_link_libraries(phosphorservicenightlight_test_gamma_server PUBLIC Wayland::Server)

add_executable(test_phosphorservicenightlight_waylandgammabackend
    test_waylandgammabackend.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/waylandgammabackend.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/waylandgammabackend.h
)
set_target_properties(test_phosphorservicenightlight_waylandgammabackend PROPERTIES UNITY_BUILD OFF)
target_include_directories(test_phosphorservicenightlight_waylandgammabackend PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
    ${CMAKE_CURRENT_BINARY_DIR}/../generated-protocols
)
target_link_libraries(test_phosphorservicenightlight_waylandgammabackend
    PRIVATE
        Qt6::Test
        Qt6::Gui
        PhosphorServiceNightLight::PhosphorServiceNightLight
        phosphorservicenightlight_test_gamma_server
        Wayland::Client
)
add_dependencies(test_phosphorservicenightlight_waylandgammabackend PhosphorServiceNightLight)
_phosphorservicenightlight_register(test_phosphorservicenightlight_waylandgammabackend)
set_tests_properties(test_phosphorservicenightlight_waylandgammabackend PROPERTIES TIMEOUT 30)
