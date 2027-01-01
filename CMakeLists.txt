# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Phosphor shell libraries: the theme and popout foundation, the Phosphor.* QML
# surfaces, and the per-domain system service libraries a desktop shell is built
# from. They build on phosphor-libs.
#
# Two ways in:
#
#   * On its own. cmake --workflow --preset dev configures, builds and tests
#     every library here. phosphor-libs comes from the commit
#     cmake/PhosphorShellLibsDependencies.cmake pins, fetched with CPM, or from
#     a local checkout with -DCPM_phosphor-libs_SOURCE=<dir>.
#   * As a subproject of an app. The app pins one commit of this repository
#     and adds it with CPM after phosphor-libs, so the app's phosphor-libs pin
#     wins and this tree fetches nothing of its own. CPM's
#     -DCPM_phosphor-shell-libs_SOURCE=<dir> builds a local checkout instead.
#
# As a subproject the app's top level has already set up ECM, the KDE settings,
# Qt and the compile definitions below. Each of those steps here is either
# idempotent or runs only at the top level, so the app's settings are the ones
# in force. The definitions that the sources need are the exception: each library
# sets them itself (cmake/PhosphorShellLibsDefinitions.cmake).

# 3.24: the phosphor-components tree added below asks for it (find_package with
# GLOBAL). The presets (CMakePresets.json) need 3.25.
cmake_minimum_required(VERSION 3.24)

project(PhosphorShellLibs VERSION 0.2.0 LANGUAGES C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(PHOSPHOR_SHELL_LIBS_TOP_LEVEL ON)
else()
    set(PHOSPHOR_SHELL_LIBS_TOP_LEVEL OFF)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Top-level setup. Skipped as a subproject, where the app has done it.
# ═══════════════════════════════════════════════════════════════════════════════

if(PHOSPHOR_SHELL_LIBS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)
    set(CMAKE_AUTOUIC ON)
    set(CMAKE_AUTOMOC_PARALLEL_ENABLED ON)

    option(CMAKE_UNITY_BUILD "Enable unity builds for faster compilation" ON)
    set(CMAKE_UNITY_BUILD_BATCH_SIZE 16 CACHE STRING "Number of sources per unity batch")
    option(ENABLE_PCH "Share one precompiled header across the test targets" ON)

    find_program(CCACHE_PROGRAM ccache)
    if(CCACHE_PROGRAM)
        set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
        set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    endif()

    set(QT_MIN_VERSION "6.11.0")
    set(KF_MIN_VERSION "6.26.0")

    find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
    set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

    # Must come before KDECMakeSettings, which includes CTest and locks
    # BUILD_TESTING into the cache as ON.
    option(BUILD_TESTING "Build the test suite" OFF)

    include(KDEInstallDirs)
    include(KDECMakeSettings)
    include(KDECompilerSettings NO_POLICY_SCOPE)
    include(FeatureSummary)

    # Makes the Qt6 string-literal rule a compile error rather than a
    # convention: no implicit const char* to QString.
    add_compile_definitions(QT_NO_CAST_FROM_ASCII)

    include(KDEClangFormat)
    file(GLOB_RECURSE PHOSPHOR_SHELL_LIBS_CLANG_FORMAT_FILES
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/*.h
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/*.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/examples/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/examples/*.h
    )
    kde_clang_format(${PHOSPHOR_SHELL_LIBS_CLANG_FORMAT_FILES})
endif()

# The libraries' tests build only in this repository's own build, or in a
# library configured on its own. An app or the workspace superbuild that adds
# the tree never builds them: each repository runs only its own tests.
if(BUILD_TESTING AND PHOSPHOR_SHELL_LIBS_TOP_LEVEL)
    set(PHOSPHOR_SHELL_LIBS_TESTS ON)
else()
    set(PHOSPHOR_SHELL_LIBS_TESTS OFF)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Shared lookups. find_package is idempotent, so these also run as a subproject.
# ═══════════════════════════════════════════════════════════════════════════════
# At this scope, before phosphor-libs is added. An IMPORTED target belongs to the
# directory that found it, and phosphor-libs' own top level, which repeats these
# lookups, is a subdirectory here: the targets it found there (Qt's private
# modules, XKB through GuiPrivate) would be invisible to the libraries below, and
# Qt's QML plugin dependency walk warns for each one.

if(NOT DEFINED QT_MIN_VERSION)
    set(QT_MIN_VERSION "6.11.0")
endif()

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS
    Concurrent
    Core
    DBus
    Gui
    Qml
    Quick
    QuickControls2
    ShaderTools
    Svg
    WaylandClient
    Widgets
)

qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

# The private Qt modules the libraries use (QRhi, QShaderBaker, the Wayland
# QPA plugin). Looked up here, once, so each IMPORTED target is visible to
# every library and consumer.
# Some distros (Fedora) create these targets inside the public module's
# Config file instead of shipping standalone ones, hence the TARGET checks.
foreach(_phosphor_private GuiPrivate ShaderToolsPrivate WaylandClientPrivate)
    if(NOT TARGET Qt6::${_phosphor_private})
        find_package(Qt6${_phosphor_private} CONFIG REQUIRED)
    endif()
endforeach()

# ═══════════════════════════════════════════════════════════════════════════════
# phosphor-libs
# ═══════════════════════════════════════════════════════════════════════════════
# The libraries every shell library links. Added first, so each find_package
# below resolves to its in-tree target. phosphor-libs' own top level does the Qt
# lookups (private modules included) every library here shares.

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PhosphorShellLibsDependencies.cmake")
phosphor_shell_libs_add_phosphor_libs()
phosphor_shell_libs_add_phosphor_components()

# The shared test helpers (PhosphorTestIsolation, PhosphorTestPch) live in
# phosphor-libs, reachable by name from here on.
list(APPEND CMAKE_MODULE_PATH "${PHOSPHOR_LIBS_CMAKE_DIR}")

# The install rules of the STATIC QML modules of the surface libraries. They call
# the install functions of phosphor-libs.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PhosphorShellLibsQml.cmake")

# ═══════════════════════════════════════════════════════════════════════════════
# Libraries
# ═══════════════════════════════════════════════════════════════════════════════
#
# Order matters: phosphor-shell links theme and popout, so they precede it.
# icontheme is consumed by sni and notifications, so it configures first among
# the services.

add_subdirectory(libs/phosphor-name-order) # The order of names that a person reads; an internal header
add_subdirectory(libs/phosphor-theme)   # M3 color-token store + Phosphor.Theme QML singletons
add_subdirectory(libs/phosphor-popout)  # central popout coordinator (lifetime, focus, scope arbitration)
add_subdirectory(libs/phosphor-shell)   # shell infrastructure and QML types
add_subdirectory(libs/phosphor-shell-widgets)  # Phosphor.Widgets M3 atom library; depends on phosphor-theme
add_subdirectory(libs/phosphor-shell-notifications) # Phosphor.Notifications center, cards and rules; depends on theme + widgets
add_subdirectory(libs/phosphor-shell-control-center) # Phosphor.ControlCenter tile surface; depends on theme + widgets
add_subdirectory(libs/phosphor-desktop-launch)       # Reader of the Exec line and start of an app; compiled into the launcher and the files service
add_subdirectory(libs/phosphor-shell-launcher)       # Launcher core: ILauncherProvider implementations, fzf-style matcher, .desktop scanner; depends on registry
add_subdirectory(libs/phosphor-shell-bar)      # Phosphor.Bar connected-corner bar surface; depends on theme + widgets
add_subdirectory(libs/phosphor-shell-power)    # Phosphor.Power session menu; depends on theme + widgets
add_subdirectory(libs/phosphor-shell-dashboard) # Phosphor.Dashboard: keybind cheatsheet; depends on theme + widgets + phosphor-ipc
add_subdirectory(libs/phosphor-shell-desktop)  # Phosphor.Desktop: the desktop icons, their places and the menu; depends on widgets + shell + phosphor-wayland
add_subdirectory(libs/phosphor-shell-picker)   # Phosphor.Picker wallpaper and theme strip; depends on theme + widgets
add_subdirectory(libs/phosphor-shell-filepicker) # FilePickerModel filesystem and places model for shell file pickers
add_subdirectory(libs/phosphor-shell-polkit)   # Phosphor.Polkit authentication prompt; depends on theme + widgets
add_subdirectory(libs/phosphor-shell-lock)     # Phosphor.Lock lockscreen surface; depends on theme + widgets + phosphor-wayland (lock surfaces)

# Order: icontheme is consumed by sni (SNI publisher uses the
# image provider + theme resolver), so configure it first. The
# other service libraries are independent.
add_subdirectory(libs/phosphor-service-icontheme) # XDG icon-theme resolver + Qt image provider
add_subdirectory(libs/phosphor-service-sni)       # StatusNotifierItem host + watcher + dbusmenu
add_subdirectory(libs/phosphor-service-upower)    # UPower battery / power-supply readouts
add_subdirectory(libs/phosphor-service-mpris)     # MPRIS2 media-player discovery + control
add_subdirectory(libs/phosphor-service-pipewire)  # PipeWire mixer
add_subdirectory(libs/phosphor-service-network)   # NetworkManager devices / connectivity
add_subdirectory(libs/phosphor-service-bluetooth) # BlueZ adapters / devices / pairing
add_subdirectory(libs/phosphor-service-brightness) # display / keyboard backlight brightness
add_subdirectory(libs/phosphor-service-notifications) # org.freedesktop.Notifications server
add_subdirectory(libs/phosphor-service-files)         # desktop folder model and file actions
add_subdirectory(libs/phosphor-service-polkit)        # PolicyKit authentication agent
add_subdirectory(libs/phosphor-service-clipboard)     # Wayland clipboard history (data-control)
add_subdirectory(libs/phosphor-service-lock)          # PAM auth + ext-session-lock-v1 coordination
add_subdirectory(libs/phosphor-service-session)       # logind session/power actions + inhibitors
add_subdirectory(libs/phosphor-service-nightlight)    # night light over wlr-gamma-control (compositor-neutral)

# The KDE settings of this build set the same definitions, so a library that does
# not set them itself compiles here and fails in a program without the settings.
if(PHOSPHOR_SHELL_LIBS_TOP_LEVEL)
    file(GLOB _psl_library_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/libs/*/CMakeLists.txt")
    foreach(_psl_library_file IN LISTS _psl_library_files)
        file(STRINGS "${_psl_library_file}" _psl_definitions_line
            REGEX "^include\\(.*/cmake/PhosphorShellLibsDefinitions\\.cmake\"\\)$")
        if(NOT _psl_definitions_line)
            message(FATAL_ERROR "${_psl_library_file} does not include cmake/PhosphorShellLibsDefinitions.cmake.")
        endif()
    endforeach()
endif()

# A program outside the tree that links the installed STATIC QML modules, built
# against an install of this build.
if(PHOSPHOR_SHELL_LIBS_TESTS)
    add_subdirectory(tests/static-qml-install)

    # Each button that a module makes from a type of Qt takes a held key as one press.
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    file(GLOB _psl_held_dirs CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/libs/*/qml")
    set(_psl_held_check "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_held_keys.py")
    add_test(NAME phosphor_shell_libs_held_keys
        COMMAND "${Python3_EXECUTABLE}" -I "${_psl_held_check}" ${_psl_held_dirs})
    add_test(NAME phosphor_shell_libs_held_keys_selftest
        COMMAND "${Python3_EXECUTABLE}" -I "${_psl_held_check}" --selftest)
    if(COMMAND phosphor_apply_command_test_isolation)
        phosphor_apply_command_test_isolation(phosphor_shell_libs_held_keys)
        phosphor_apply_command_test_isolation(phosphor_shell_libs_held_keys_selftest)
    endif()

    # Each text of the QML modules sets a weight of the type scale, and each
    # control shows the pointer. The checks belong to the source tree of
    # phosphor-components, beside the design. An installed phosphor-components
    # (PHOSPHOR_COMPONENTS_INSTALLED) has no source tree. The checks read only
    # source, so the CI build is enough.
    if(TARGET PhosphorDesignQml)
        get_target_property(_psl_design_dir PhosphorDesignQml SOURCE_DIR)
        include("${_psl_design_dir}/tests/TextWeightTest.cmake")
        file(GLOB _psl_qml_dirs CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/libs/*/qml")
        phosphor_add_text_weight_test(phosphor_shell_libs_text_weight ${_psl_qml_dirs})
        include("${_psl_design_dir}/tests/HoverTest.cmake")
        phosphor_add_hover_test(phosphor_shell_libs_hover ${_psl_qml_dirs})
    endif()
endif()

# Example demos and CLI acceptance harnesses are not part of the installed
# product, and no test uses them. They are built only when asked for, so CI
# and the apps that add this tree never build them. The Nix flake builds from
# a source tree with examples/ stripped (flake.nix removes it from the
# fileset), so the directory must also exist.
option(PHOSPHOR_SHELL_LIBS_BUILD_EXAMPLES "Build the demos and acceptance harnesses in examples/" OFF)
if(PHOSPHOR_SHELL_LIBS_BUILD_EXAMPLES AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples")
# Phosphor SDK groundwork demos:
#   phosphor-theme-demo  — swatch-sheet viewer, hot-reloads the PaletteStore.
#   phosphor-theme-cli   — headless wallpaper → matugen → palette → template.
#   phosphor-popout-demo — popout arbitration harness (popout + theme).
#   phosphor-registry-demo — in-process IBarWidgetFactory registration
#                            (registry + theme).
#   phosphor-ipc-demo    — three IpcTargets driven by an IPC client.
#   phosphor-widgets-kitchen-sink — every Phosphor.Widgets atom in its
#                            enabled/disabled states (widgets + theme).
#   phosphor-osd-demo — OsdDrawerPanel, driven by buttons and an IPC client.
#   phosphor-toast-demo — ToastDrawerCard, fed by a real NotificationServer
#                            (notify-send) + buttons; DND exercises the rules.
add_subdirectory(examples/phosphor-theme-demo)
add_subdirectory(examples/phosphor-theme-cli)
add_subdirectory(examples/phosphor-popout-demo)
add_subdirectory(examples/phosphor-registry-demo)
add_subdirectory(examples/phosphor-ipc-demo)
add_subdirectory(examples/phosphor-widgets-kitchen-sink)
add_subdirectory(examples/demo-bar-types)
add_subdirectory(examples/phosphor-osd-demo)
add_subdirectory(examples/phosphor-toast-demo)
add_subdirectory(examples/phosphor-control-center-demo)
add_subdirectory(examples/phosphor-launcher-demo)
add_subdirectory(examples/phosphor-authentication-preview)

# phosphor-perscreen-demo. Acceptance harness for the Phosphor.Shell
# PerScreen helper. Opens a small window per monitor;
# hot-plug a display → window appears. Links PhosphorShell::PhosphorShellQml
# (PerScreen lives in libs/phosphor-shell).
add_subdirectory(examples/phosphor-perscreen-demo)

# phosphor-service-pipewire-cli. Acceptance harness for the
# phosphor-service-pipewire library. Headless driver
# exercising the read paths (list sinks/sources/streams, default),
# write paths (set-volume, mute/unmute), and metadata writes
# (set-default-sink/source) against a live PipeWire + WirePlumber
# daemon.
add_subdirectory(examples/phosphor-service-pipewire-cli)

# phosphor-service-network-cli. Acceptance harness for the
# phosphor-service-network library. Headless driver
# exercising the read paths (status, list-devices, list-connections,
# list-aps) and write paths (scan, connect) against a live
# org.freedesktop.NetworkManager.
add_subdirectory(examples/phosphor-service-network-cli)

# phosphor-service-bluetooth-cli. Acceptance harness for the
# phosphor-service-bluetooth library. Headless driver exercising
# the read paths (status, list-adapters, list-devices) and write paths
# (power, scan, pair, connect, trust, remove) against a live org.bluez, with
# an interactive pairing agent.
add_subdirectory(examples/phosphor-service-bluetooth-cli)

# phosphor-service-brightness-cli. Acceptance harness for the
# phosphor-service-brightness library. Headless driver exercising
# the read path (list, get) and write path (set) against real sysfs backlights
# and logind.
add_subdirectory(examples/phosphor-service-brightness-cli)

# phosphor-service-notifications-cli. Acceptance harness for the
# phosphor-service-notifications library. Both a server (watch: own
# org.freedesktop.Notifications and log incoming Notify + close events) and a
# client (send / close / info via D-Bus).
add_subdirectory(examples/phosphor-service-notifications-cli)

# phosphor-service-polkit-cli. Acceptance harness for the phosphor-service-polkit
# library. Runs as the session's PolicyKit authentication agent and
# answers PAM prompts (trigger with `pkexec true`).
add_subdirectory(examples/phosphor-service-polkit-cli)

# phosphor-service-idle-cli. Acceptance harness for the phosphor-service-idle
# library. Reports idle support, logs each idle stage as it fires
# with a wall-clock timestamp, and can hold an inhibition for a fixed duration
# (--inhibit-for).
add_subdirectory(examples/phosphor-service-idle-cli)

# phosphor-service-clipboard-cli. Acceptance harness for the
# phosphor-service-clipboard library. Watches the clipboard, lists
# the history, and copies an entry back.
add_subdirectory(examples/phosphor-service-clipboard-cli)

# phosphor-service-lock-cli. Acceptance harness for the phosphor-service-lock
# library. Authenticates the user (PAM) and drives the session lock.
add_subdirectory(examples/phosphor-service-lock-cli)

# phosphor-service-session-cli. Acceptance harness for the
# phosphor-service-session library. Drives the logind session
# capabilities + actions (status / lock / logout / suspend / ... / power-off).
add_subdirectory(examples/phosphor-service-session-cli)

# phosphor-service-nightlight-cli. Acceptance harness for the
# phosphor-service-nightlight library. Holds a color temperature on every output
# of the running compositor through wlr-gamma-control for a few seconds, then
# fades back.
add_subdirectory(examples/phosphor-service-nightlight-cli)

# phosphor-registry-plugin-demo. Sibling of phosphor-registry-demo
# that exercises PluginLoader and the live reload of added or removed
# plugins. The third (CPU-meter) widget builds as a separate bar-widget
# Qt plugin and is loaded by PluginLoader from the build tree's plugin
# root, which it searches ahead of the standard plugin paths. Links
# PhosphorTheme.
add_subdirectory(examples/phosphor-registry-plugin-demo)
endif()

# ═══════════════════════════════════════════════════════════════════════════════
# Top-level finish
# ═══════════════════════════════════════════════════════════════════════════════

if(PHOSPHOR_SHELL_LIBS_TOP_LEVEL)
    # One precompiled header shared by every test target, phosphor-libs' as
    # well. An app that adds this tree makes the same call itself.
    if(BUILD_TESTING AND ENABLE_PCH)
        include(PhosphorTestPch)
        phosphor_share_test_pch()
    endif()

    # Every test of this tree runs with the test isolation of phosphor-libs.
    # Last, so that it sees every test. The static QML install check is not a
    # Qt program: it is a CMake script that builds a consumer.
    if(PHOSPHOR_SHELL_LIBS_TESTS)
        include(PhosphorTestIsolation)
        phosphor_check_test_isolation(EXCLUDE phosphor_shell_libs_static_qml_install)
        # Link the QML runtime fixes of an app's main() into each test program
        # that can create a QML engine.
        include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PhosphorShellLibsTestQmlRuntime.cmake")
        phosphor_shell_libs_apply_test_qml_runtime_fixes()

        # No test may reach a trash of the user. A private HOME does not cover
        # the trash on the other disks. ctest reads this file before the tests
        # start, and each test inherits the variable. ctest in a subfolder of
        # the build does not read it.
        set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PhosphorShellLibsTestEnvironment.cmake")
        add_test(NAME phosphor_shell_libs_test_environment
            COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PhosphorShellLibsCheckTestEnvironment.cmake")
    endif()

    feature_summary(WHAT REQUIRED_PACKAGES_FOUND REQUIRED_PACKAGES_NOT_FOUND
                         OPTIONAL_PACKAGES_FOUND OPTIONAL_PACKAGES_NOT_FOUND
                    FATAL_ON_MISSING_REQUIRED_PACKAGES)
endif()
