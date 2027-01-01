# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

find_package(Qt6 6.11 REQUIRED COMPONENTS Gui Test)

# The test isolation of phosphor-libs: a private D-Bus, and an XDG tree and a
# HOME for each test. Its root CMakeLists.txt sets PHOSPHOR_LIBS_CMAKE_DIR. The
# guard is for a configure of this library on its own, where nothing sets it.
if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
else()
    # Stand-ins, so that the calls below need no guard. TestHome still keeps
    # the tests away from the files of the user.
    function(phosphor_apply_test_isolation _target)
    endfunction()
    function(phosphor_append_test_environment _test_name)
        set_property(TEST ${_test_name} APPEND PROPERTY ENVIRONMENT ${ARGN})
    endfunction()
endif()

function(_phosphorshelldesktop_test target source)
    add_executable(${target} ${source})
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
    # QAbstractItemModelTester needs the types of Qt Gui.
    target_link_libraries(${target}
        PRIVATE
            Qt6::Gui
            Qt6::Test
            PhosphorShellDesktopQml
            PhosphorShellDesktopQmlplugin
            PhosphorWayland::PhosphorWayland
    )
    add_test(NAME ${target} COMMAND ${target})
    phosphor_apply_test_isolation(${target})
    phosphor_append_test_environment(${target} "QT_QPA_PLATFORM=offscreen")
    set_property(TEST ${target} APPEND PROPERTY LABELS "phosphorshelldesktop")
endfunction()

_phosphorshelldesktop_test(test_phosphorshelldesktop_layout test_layout.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_dropplan test_dropplan.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_dragshare test_dragshare.cpp)
target_sources(test_phosphorshelldesktop_dragshare PRIVATE fakeshare.h)
_phosphorshelldesktop_test(test_phosphorshelldesktop_picturesize test_picturesize.cpp)
# It has a picture format of its own, whose reader hangs.
target_compile_definitions(test_phosphorshelldesktop_picturesize PRIVATE QT_STATICPLUGIN)
_phosphorshelldesktop_test(test_phosphorshelldesktop_placefile test_placefile.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_placewriter test_placewriter.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_iconselection test_iconselection.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_selectionrandom test_selectionrandom.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_icons test_desktopicons.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_drag test_icondrag.cpp)
target_sources(test_phosphorshelldesktop_drag PRIVATE fakeshare.h)
target_link_libraries(test_phosphorshelldesktop_drag PRIVATE PhosphorShell::PhosphorShell)
# The picture of the drag has the same size on a monitor with another scale.
add_test(NAME test_phosphorshelldesktop_dragscale COMMAND test_phosphorshelldesktop_drag theStartOfADrag)
phosphor_apply_test_isolation(test_phosphorshelldesktop_drag test_phosphorshelldesktop_dragscale)
phosphor_append_test_environment(test_phosphorshelldesktop_dragscale "QT_QPA_PLATFORM=offscreen")
phosphor_append_test_environment(test_phosphorshelldesktop_dragscale "QT_SCALE_FACTOR=2")
set_property(TEST test_phosphorshelldesktop_dragscale APPEND PROPERTY LABELS "phosphorshelldesktop")
_phosphorshelldesktop_test(test_phosphorshelldesktop_menu test_desktopmenu.cpp)
target_link_libraries(test_phosphorshelldesktop_menu PRIVATE PhosphorShell::PhosphorShell)
_phosphorshelldesktop_test(test_phosphorshelldesktop_iconmenu test_iconmenu.cpp)
target_link_libraries(test_phosphorshelldesktop_iconmenu PRIVATE PhosphorShell::PhosphorShell)
_phosphorshelldesktop_test(test_phosphorshelldesktop_dialogs test_dialogs.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_filetasks test_filetasks.cpp)
target_sources(test_phosphorshelldesktop_filetasks PRIVATE ../../../tests/PluralForms.h)
_phosphorshelldesktop_test(test_phosphorshelldesktop_allowlaunch test_allowlaunch.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_openwith test_openwith.cpp)
phosphor_append_test_environment(test_phosphorshelldesktop_openwith "LC_ALL=en_US.UTF-8")
# The same with no locale. The order of the apps must not change.
add_test(NAME test_phosphorshelldesktop_openwith_nolocale COMMAND test_phosphorshelldesktop_openwith)
phosphor_apply_test_isolation(test_phosphorshelldesktop_openwith test_phosphorshelldesktop_openwith_nolocale)
phosphor_append_test_environment(test_phosphorshelldesktop_openwith_nolocale "QT_QPA_PLATFORM=offscreen" "LC_ALL=C")
set_property(TEST test_phosphorshelldesktop_openwith_nolocale APPEND PROPERTY LABELS "phosphorshelldesktop")
_phosphorshelldesktop_test(test_phosphorshelldesktop_properties test_properties.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_newlink test_newlink.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_places test_desktopplaces.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_qmlfacade test_qmlfacade.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_random test_random.cpp)
_phosphorshelldesktop_test(test_phosphorshelldesktop_trouble test_trouble.cpp)

# The view with the real folder model, and the dialogs with the real data. The library itself does not know
# phosphor-service-files, which the tree adds later.
if(PHOSPHOR_SHELL_LIBS_TESTS)
    _phosphorshelldesktop_test(test_phosphorshelldesktop_realfolder test_realfolder.cpp)
    target_link_libraries(test_phosphorshelldesktop_realfolder PRIVATE PhosphorServiceFiles::PhosphorServiceFiles PhosphorShell::PhosphorShell)
    _phosphorshelldesktop_test(test_phosphorshelldesktop_realdata test_realdata.cpp)
    target_link_libraries(test_phosphorshelldesktop_realdata PRIVATE PhosphorServiceFiles::PhosphorServiceFiles)
endif()
