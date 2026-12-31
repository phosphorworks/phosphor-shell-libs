# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

find_package(Qt6 6.11 REQUIRED COMPONENTS Test)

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
function(_phosphorservicepolkit_test target source)
    qt_add_executable(${target} ${source})
    target_link_libraries(${target}
        PRIVATE
            Qt6::Test
            PhosphorServicePolkit::PhosphorServicePolkit
    )
    add_test(NAME ${target} COMMAND ${target})
    phosphor_apply_test_isolation(${target})
    # APPEND, never a bare SET: `set_tests_properties(... PROPERTIES
    # ENVIRONMENT ...)` REPLACES the whole list and would drop the XDG
    # sandbox `phosphor_apply_test_isolation` just installed.
    phosphor_append_test_environment(${target} "QT_QPA_PLATFORM=offscreen")
    set_tests_properties(${target} PROPERTIES
            LABELS "phosphorservicepolkit"
    )
endfunction()

# Smoke test: exercises the deterministic facade contract (QML-registration
# idempotency, the default object path, inert construction / registration against
# a bogus session so no real polkitd registration can occur, and the
# cancel / authenticate / respond no-op guards).
_phosphorservicepolkit_test(test_phosphorservicepolkit_smoke test_smoke.cpp)

# QML facade test: a real QQmlEngine imports the module and proves the
# imperative registration yields a usable facade (PolkitAgent instantiates and
# binds; its registered / activeRequest properties read through QML, with
# activeRequest null on a bare agent).
_phosphorservicepolkit_test(test_phosphorservicepolkit_qmlfacade test_qmlfacade.cpp)

_phosphorservicepolkit_test(test_phosphorservicepolkit_lifecycle test_lifecycle.cpp)
target_include_directories(test_phosphorservicepolkit_lifecycle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)

_phosphorservicepolkit_test(test_phosphorservicepolkit_store test_polkitstore.cpp)

# The registration against a fake polkitd on a private bus, also one that gives
# no answer.
find_package(Qt6 REQUIRED COMPONENTS DBus)
_phosphorservicepolkit_test(test_phosphorservicepolkit_silentpolkitd test_silentpolkitd.cpp)
target_link_libraries(test_phosphorservicepolkit_silentpolkitd PRIVATE Qt6::DBus)

# Decode unit test: drives the internal Details/Identity -> Qt-types decode with
# real polkit-qt values. It links PolkitQt6-1::Core directly (the lib links it
# PRIVATE, so it is not transitive) and includes the lib's src/ for the internal
# polkitdecode.h header.
find_package(PolkitQt6-1 REQUIRED)
_phosphorservicepolkit_test(test_phosphorservicepolkit_decode test_decode.cpp)
target_sources(test_phosphorservicepolkit_decode PRIVATE ../src/polkitdecode.cpp)
target_link_libraries(test_phosphorservicepolkit_decode
    PRIVATE PolkitQt6-1::Core PkgConfig::POLKIT_GOBJECT ${CMAKE_DL_LIBS})
target_include_directories(test_phosphorservicepolkit_decode PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
# The headers of polkit need -pthread, which does not fit the shared precompiled header.
set_target_properties(test_phosphorservicepolkit_decode PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)

# CPU and heap-allocation benchmarks for PolkitAgent getters and conversation cycles.
_phosphorservicepolkit_test(test_phosphorservicepolkit_benchmark test_polkit_benchmark.cpp)
target_include_directories(test_phosphorservicepolkit_benchmark PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
