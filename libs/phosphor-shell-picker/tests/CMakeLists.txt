# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Qt Test harness for the picker's C++: the candidate scan over the
# fixture tree under fixtures/ (compiled in, so ctest needs no working
# directory), the retint controller against a fake runner and the real
# PaletteStore, and the preset list over a fixture palette directory.

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui QuickTest Test)

# Shared test isolation: a private D-Bus session plus a per-target XDG
# sandbox. Guarded so a standalone configure of this library still works
# without the top-level module.
# The module lives in phosphor-libs, whose top-level CMakeLists names its cmake/
# directory PHOSPHOR_LIBS_CMAKE_DIR. Guarded so a configure of this library on
# its own, where nothing has set it, still works without the isolation.
if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
endif()

function(phosphorshellpicker_add_test name)
    add_executable(${name} ${name}.cpp)
    target_compile_features(${name} PRIVATE cxx_std_23)
    target_compile_definitions(${name}
        PRIVATE PHOSPHOR_PICKER_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    )
    target_link_libraries(${name}
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Test
            PhosphorShellPickerQml
            PhosphorShellPickerQmlplugin
            PhosphorTheme::PhosphorTheme
    )
    add_test(NAME ${name} COMMAND ${name})
    set_property(TEST ${name} APPEND PROPERTY LABELS "phosphorshellpicker")
    # Pin the locale, because the names have the order of the locale.
    set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT "LC_ALL=C.UTF-8")
    if(COMMAND phosphor_apply_test_isolation)
        phosphor_apply_test_isolation(${name})
    else()
        # Some tests load Phosphor.Design. Each test gets an appearance
        # socket where nothing listens, so the theme never follows the
        # desktop shell of the machine.
        set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT
            "PHOSPHOR_APPEARANCE_SOCKET=${CMAKE_CURRENT_BINARY_DIR}/${name}-appearance.sock")
    endif()
    if(COMMAND phosphor_append_test_environment)
        phosphor_append_test_environment(${name} "QT_QPA_PLATFORM=offscreen")
    endif()
endfunction()

phosphorshellpicker_add_test(test_appearancelibrary)
phosphorshellpicker_add_test(test_wallpapercandidates)
phosphorshellpicker_add_test(test_retintcontroller)
phosphorshellpicker_add_test(test_themepresets)
# The test names the app's folder, where the presets sit.
target_link_libraries(test_themepresets PRIVATE PhosphorPaths::PhosphorPaths)
# The same in a normal locale. The order of the names must not change.
foreach(_name test_appearancelibrary test_wallpapercandidates test_themepresets)
    add_test(NAME ${_name}_locale COMMAND ${_name})
    set_property(TEST ${_name}_locale APPEND PROPERTY LABELS "phosphorshellpicker")
    set_property(TEST ${_name}_locale APPEND PROPERTY ENVIRONMENT "LC_ALL=en_US.UTF-8")
    if(COMMAND phosphor_apply_test_isolation)
        phosphor_apply_test_isolation(${_name} ${_name}_locale)
        phosphor_append_test_environment(${_name}_locale "QT_QPA_PLATFORM=offscreen")
    endif()
endforeach()
# The QML half: AppearancePalettes against the fixture palette library, and
# WallpaperSurface's crossfade against a fake wallpaper service. Loads the real
# files through `import Phosphor.Picker`, so it links the module's registrar
# (already in the function above) and the shell library whose PanelWindow the
# surface is built on.
phosphorshellpicker_add_test(test_pickerwallpaper)
target_link_libraries(test_pickerwallpaper PRIVATE Qt6::Qml Qt6::Quick PhosphorShell::PhosphorShell PhosphorPaths::PhosphorPaths)
phosphorshellpicker_add_test(test_picker_benchmark)
target_link_libraries(test_picker_benchmark PRIVATE PhosphorPaths::PhosphorPaths)
phosphorshellpicker_add_test(test_pickercore)
phosphorshellpicker_add_test(test_appearancedialogs)
target_link_libraries(test_appearancedialogs PRIVATE Qt6::Qml Qt6::Quick)
phosphorshellpicker_add_test(test_palettefolder)
target_link_libraries(test_palettefolder PRIVATE Qt6::Qml Qt6::Quick Qt6::QuickTest PhosphorPaths::PhosphorPaths)
phosphorshellpicker_add_test(test_listfocus)
target_link_libraries(test_listfocus PRIVATE Qt6::Qml Qt6::Quick PhosphorPaths::PhosphorPaths)
phosphorshellpicker_add_test(test_lookswatches)
target_link_libraries(test_lookswatches PRIVATE Qt6::Qml Qt6::Quick)
# The picture and its corners. The check of the corners needs a GPU API, so it skips offscreen.
phosphorshellpicker_add_test(test_lookimage)
target_link_libraries(test_lookimage PRIVATE Qt6::Qml Qt6::Quick)
