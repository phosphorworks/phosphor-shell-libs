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
function(_phosphorservicenotifications_test target source)
    add_executable(${target} ${source})
    target_link_libraries(${target}
        PRIVATE
            Qt6::Test
            PhosphorServiceNotifications::PhosphorServiceNotifications
    )
    add_test(NAME ${target} COMMAND ${target})
    phosphor_apply_test_isolation(${target})
    # APPEND, never a bare SET: `set_tests_properties(... PROPERTIES
    # ENVIRONMENT ...)` REPLACES the whole list and would drop the XDG
    # sandbox `phosphor_apply_test_isolation` just installed.
    phosphor_append_test_environment(${target} "QT_QPA_PLATFORM=offscreen")
    set_tests_properties(${target} PROPERTIES
            LABELS "phosphorservicenotifications"
    )
endfunction()

# Smoke test: exercises the milestone-1 contract (QML registration idempotency,
# the static service/object identifiers, GetServerInformation / GetCapabilities,
# id allocation incl. replaces_id reuse, and the CloseNotification close-reason
# signal) against a server built on a private peer bus, so it never touches the
# real org.freedesktop.Notifications name on the developer's session.
_phosphorservicenotifications_test(test_phosphorservicenotifications_smoke test_smoke.cpp)

# QML facade test: a real QQmlEngine imports the module and proves the
# imperative registration yields a usable facade (NotificationModel instantiates
# and binds, the Notification.Urgency enum resolves, model.count is reactive).
_phosphorservicenotifications_test(test_phosphorservicenotifications_qmlfacade test_qmlfacade.cpp)

# Wire test: drives Notify / CloseNotification / GetServerInformation across a
# peer-to-peer D-Bus connection so arguments go through real marshalling. This
# is the only place the image-data (iiibiiay) hint decode can be exercised (an
# in-process QDBusArgument is in marshalling mode and cannot be read back).
_phosphorservicenotifications_test(test_phosphorservicenotifications_wire test_wire.cpp)

# Benchmark: measures CPU time and heap allocations on notify/close churn,
# replaces_id updates, pause/resume batches, and model role reads.
_phosphorservicenotifications_test(test_phosphorservicenotifications_benchmark test_benchmark.cpp)

# Store test: exercises NotificationStore directly without QObject or D-Bus
# (generational handles, swap-and-pop, deterministic expiry, zero steady-state allocations).
_phosphorservicenotifications_test(test_phosphorservicenotifications_store test_store.cpp)
