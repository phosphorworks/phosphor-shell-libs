# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

find_package(Qt6 REQUIRED COMPONENTS Test)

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
function(phosphortheme_add_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name}
        PRIVATE
            PhosphorTheme::PhosphorTheme
            Qt6::Core
            Qt6::Gui
            Qt6::Test
    )
    add_test(NAME ${name} COMMAND ${name})
    phosphor_apply_test_isolation(${name})
    set_property(TEST ${name} APPEND PROPERTY LABELS "phosphortheme")
    phosphor_append_test_environment(${name} "QT_QPA_PLATFORM=offscreen")
endfunction()

phosphortheme_add_test(test_appearancestore)
phosphortheme_add_test(test_appearancewatcher)
phosphortheme_add_test(test_palettestore)
# test_palettestore_files holds the loadFromFile slots; test_palettestore_hotreload
# holds the hot-reload slots + the white-box resetToDefaults_releasesDirectoryWatch
# slot. All three share tests/test_palettestore_helpers.h for the
# QTemporaryDir + QFile fixture-write scaffolding.
phosphortheme_add_test(test_palettestore_files)
phosphortheme_add_test(test_palettestore_hotreload)
phosphortheme_add_test(test_templateengine)
# The Material 3 role set against a checked-in matugen 4.2 output, so the test
# does not start matugen.
phosphortheme_add_test(test_materialroles)
target_compile_definitions(test_materialroles
    PRIVATE PHOSPHORTHEME_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
phosphortheme_add_test(test_matugenrunner)
phosphortheme_add_test(test_palettegenerator)
# The auto scheme type, the surface tint and the glass correction, with the
# grounds of real matugen 4.2 palettes.
phosphortheme_add_test(test_wallpaperscheme)
target_compile_definitions(test_wallpaperscheme
    PRIVATE PHOSPHORTHEME_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
phosphortheme_add_test(test_fontfaces)
phosphortheme_add_test(test_theme_benchmark)

# Unit tests for internal QObject-free ThemeCore routines (compiled directly
# because PhosphorTheme hides internal symbols).
add_executable(test_themecore test_themecore.cpp ../src/themecore.cpp)
target_compile_features(test_themecore PRIVATE cxx_std_20)
target_link_libraries(test_themecore
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Test
)
add_test(NAME test_themecore COMMAND test_themecore)
phosphor_apply_test_isolation(test_themecore)
set_property(TEST test_themecore APPEND PROPERTY LABELS "phosphortheme")
phosphor_append_test_environment(test_themecore "QT_QPA_PLATFORM=offscreen")

# QtQuickTest harness for the QML-side singletons (Spectrum's ramp sampling
# and its clamps). Separate from the C++ tests above because it needs a QML
# engine with the Phosphor.Theme module registered: a static QML module ships
# both a library and a plugin registrar, and without the registrar the
# `import Phosphor.Theme` in the .qml cases cannot resolve.
find_package(Qt6 6.11 QUIET COMPONENTS Qml Quick QuickTest)
if(TARGET Qt6::QuickTest AND TARGET PhosphorThemeQml)
    add_executable(test_phosphor_theme_qml tst_theme_qml.cpp)
    target_compile_features(test_phosphor_theme_qml PRIVATE cxx_std_20)
    target_link_libraries(test_phosphor_theme_qml
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Qml
            Qt6::Quick
            Qt6::QuickTest
            PhosphorThemeQml
            PhosphorThemeQmlplugin
    )
    add_test(
        NAME test_phosphor_theme_qml
        COMMAND test_phosphor_theme_qml -input ${CMAKE_CURRENT_SOURCE_DIR}
    )
    phosphor_apply_test_isolation(test_phosphor_theme_qml)
    set_property(TEST test_phosphor_theme_qml APPEND PROPERTY LABELS "phosphortheme")
    # The runner spins up a QQuickView, so it needs a platform plugin;
    # offscreen keeps it display-server-free on CI.
    phosphor_append_test_environment(test_phosphor_theme_qml "QT_QPA_PLATFORM=offscreen")
endif()
