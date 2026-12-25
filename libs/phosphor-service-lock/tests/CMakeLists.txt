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
function(_phosphorservicelock_test target source)
    add_executable(${target} ${source})
    target_link_libraries(${target}
        PRIVATE
            Qt6::Test
            PhosphorServiceLock::PhosphorServiceLock
    )
    add_test(NAME ${target} COMMAND ${target})
    phosphor_apply_test_isolation(${target})
    # APPEND, never a bare SET: `set_tests_properties(... PROPERTIES
    # ENVIRONMENT ...)` REPLACES the whole list and would drop the XDG
    # sandbox `phosphor_apply_test_isolation` just installed.
    phosphor_append_test_environment(${target} "QT_QPA_PLATFORM=offscreen")
    set_tests_properties(${target} PROPERTIES
            LABELS "phosphorservicelock"
    )
endfunction()

# Smoke test: exercises the deterministic facade contract (QML-registration
# idempotency and inert construction with no live compositor). The PAM
# authenticator and lock state machine are exercised by the unit tests and the
# CLI demo as they land.
_phosphorservicelock_test(test_phosphorservicelock_smoke test_smoke.cpp)

# QML facade test: a real QQmlEngine imports the module and proves the imperative
# registration yields a usable facade (LockService instantiates, its supported /
# state / locked surface reads through QML, and the invokables run).
_phosphorservicelock_test(test_phosphorservicelock_qmlfacade test_qmlfacade.cpp)

# PAM authenticator unit test: links the lib and exercises the public
# PamAuthenticator's credential-free contract (configured service, fast-fail on
# bad input, the concurrency guard, and that a nonexistent user is rejected
# through the real off-thread PAM path). Authenticating a valid user needs real
# credentials and is left to the CLI demo.
_phosphorservicelock_test(test_phosphorservicelock_pam test_pamauthenticator.cpp)

# Lock state-machine unit test: compiles the internal state machine + seams
# directly (no lib link, no PAM, no compositor) and drives them with fakes, so
# the lock policy is exercised deterministically.
add_executable(test_phosphorservicelock_statemachine
    test_statemachine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/lockstatemachine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/lockstore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/isessionlock.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/iauthenticator.cpp
    # Listed so AUTOMOC generates the IAuthenticator metaobject: its source file
    # name (iauthenticator.cpp) does not match the public header (IAuthenticator.h).
    ${CMAKE_CURRENT_SOURCE_DIR}/../include/PhosphorServiceLock/IAuthenticator.h
)
target_include_directories(test_phosphorservicelock_statemachine
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../src
        ${CMAKE_CURRENT_SOURCE_DIR}/../include
        ${CMAKE_CURRENT_BINARY_DIR}/..
)
target_link_libraries(test_phosphorservicelock_statemachine PRIVATE Qt6::Test)
add_test(NAME test_phosphorservicelock_statemachine COMMAND test_phosphorservicelock_statemachine)
phosphor_apply_test_isolation(test_phosphorservicelock_statemachine)
# APPEND, never a bare SET: `set_tests_properties(... PROPERTIES
# ENVIRONMENT ...)` REPLACES the whole list and would drop the XDG
# sandbox `phosphor_apply_test_isolation` just installed.
phosphor_append_test_environment(test_phosphorservicelock_statemachine "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorservicelock_statemachine PROPERTIES
    LABELS "phosphorservicelock"
)

# Which lock service drives the session lock of the process. Compiles the internal
# backend directly, because the library does not export it.
_phosphorservicelock_test(test_phosphorservicelock_wayland test_waylandsessionlock.cpp)
target_sources(test_phosphorservicelock_wayland PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/waylandsessionlock.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/isessionlock.cpp
)
target_include_directories(test_phosphorservicelock_wayland PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(test_phosphorservicelock_wayland PRIVATE PhosphorWayland::PhosphorWayland)

# QObject-free LockStore unit tests: transitions, generational epochs, and LockService::store().
_phosphorservicelock_test(test_phosphorservicelock_store test_lockstore.cpp)

# CPU and heap-allocation benchmarks for lock state transitions and LockService getters.
add_executable(test_phosphorservicelock_benchmark
    test_lock_benchmark.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/lockstatemachine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/isessionlock.cpp
)
target_include_directories(test_phosphorservicelock_benchmark
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../src
        ${CMAKE_CURRENT_SOURCE_DIR}/../include
        ${CMAKE_CURRENT_BINARY_DIR}/..
)
target_link_libraries(test_phosphorservicelock_benchmark
    PRIVATE
        Qt6::Test
        PhosphorServiceLock::PhosphorServiceLock
)
add_test(NAME test_phosphorservicelock_benchmark COMMAND test_phosphorservicelock_benchmark)
phosphor_apply_test_isolation(test_phosphorservicelock_benchmark)
phosphor_append_test_environment(test_phosphorservicelock_benchmark "QT_QPA_PLATFORM=offscreen")
set_tests_properties(test_phosphorservicelock_benchmark PROPERTIES
    LABELS "phosphorservicelock"
)
