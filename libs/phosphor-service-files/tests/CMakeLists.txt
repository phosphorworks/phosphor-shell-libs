# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

find_package(Qt6 6.11 REQUIRED COMPONENTS Gui Test)

# The test isolation of phosphor-libs: a private D-Bus, and an XDG tree and a
# HOME for each test. Its root CMakeLists.txt sets PHOSPHOR_LIBS_CMAKE_DIR. The
# guard is for a configure of this library on its own, where nothing sets it.
if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
else()
    # Stand-ins, so that the calls below need no guard. FileTestGuard still
    # keeps the tests away from the files of the user.
    function(phosphor_apply_test_isolation _target)
    endfunction()
    function(phosphor_append_test_environment _test_name)
        set_property(TEST ${_test_name} APPEND PROPERTY ENVIRONMENT ${ARGN})
    endfunction()
endif()

# Each test that touches files starts with FileTestGuard, which keeps it away
# from the files of the user.
function(_phosphorservicefiles_test target)
    add_executable(${target} ${ARGN})
    target_link_libraries(${target}
        PRIVATE
            Qt6::Test
            PhosphorServiceFiles::PhosphorServiceFiles
    )
    add_test(NAME ${target} COMMAND ${target})
    phosphor_apply_test_isolation(${target})
    # It appends. A plain set_tests_properties(... ENVIRONMENT ...) drops the
    # sandbox that the isolation set.
    phosphor_append_test_environment(${target} "QT_QPA_PLATFORM=offscreen")
    # A test that makes no FileTestGuard can open no trash at all: the library
    # ends the program. The guard puts its own folder here.
    phosphor_append_test_environment(${target} "PHOSPHOR_SERVICE_FILES_TEST_ROOT=none")
    set_tests_properties(${target} PROPERTIES
            LABELS "phosphorservicefiles"
    )
endfunction()

_phosphorservicefiles_test(test_phosphorservicefiles_guard test_filetestguard.cpp filetestguard.cpp)
_phosphorservicefiles_test(test_phosphorservicefiles_filename test_filename.cpp)
_phosphorservicefiles_test(test_phosphorservicefiles_model test_desktopfoldermodel.cpp filetestguard.cpp)
# QAbstractItemModelTester needs the types of Qt Gui.
target_link_libraries(test_phosphorservicefiles_model PRIVATE Qt6::Gui ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_exit test_exit.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_exit PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_actions
    test_fileactions.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_actions PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_actionsexit
    test_actionsexit.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_actionsexit PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_trashguard test_trashguard.cpp trashtest.cpp filetestguard.cpp)
_phosphorservicefiles_test(test_phosphorservicefiles_trash
    test_trash.cpp trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_trash PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_emptytrash
    test_emptytrash.cpp trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_emptytrash PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_trashsize
    test_trashsize.cpp trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_trashsize PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_emptyraces
    test_emptyraces.cpp trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_emptyraces PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_deletefaults
    test_deletefaults.cpp trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_deletefaults PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_desktopapps
    test_desktopapps.cpp trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_desktopapps PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_renameall
    test_renameall.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_renameall PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_trashstate
    test_trashstate.cpp trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_trashstate PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_trashmount
    test_trashmount.cpp testmounts.cpp trashtest.cpp filetestguard.cpp)
_phosphorservicefiles_test(test_phosphorservicefiles_clipboardfiles test_clipboardfiles.cpp)
_phosphorservicefiles_test(test_phosphorservicefiles_fileclipboard
    test_fileclipboard.cpp replacetest.h transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_fileclipboard PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_copy
    test_copy.cpp trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_copy PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_transfer
    test_transfer.cpp trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_transfer PRIVATE ${CMAKE_DL_LIBS})
# Another zip reader than the one of the library reads the archives.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
_phosphorservicefiles_test(test_phosphorservicefiles_pack
    test_pack.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_pack PRIVATE ${CMAKE_DL_LIBS})
# It packs a file of 4 GiB and 66000 files, and a slow computer needs more than a minute for it.
set_tests_properties(test_phosphorservicefiles_pack PROPERTIES TIMEOUT 300)
target_compile_definitions(test_phosphorservicefiles_pack
    PRIVATE
        READER_PYTHON="${Python3_EXECUTABLE}"
        READER_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/readzip.py"
)
_phosphorservicefiles_test(test_phosphorservicefiles_move
    test_move.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_move PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_movedisk
    test_movedisk.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_movedisk PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_moveends
    test_moveends.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_moveends PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_moveread
    test_moveread.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_moveread PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_movesteps
    test_movesteps.cpp stepclock.h transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_movesteps PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_moveresults
    test_moveresults.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_moveresults PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_falsefault
    test_falsefault.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_falsefault PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_removalfaults
    test_removalfaults.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_removalfaults PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_renamefaults
    test_renamefaults.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_renamefaults PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_trashdoubt
    test_trashdoubt.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_trashdoubt PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_trashdoubtraces
    test_trashdoubtraces.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_trashdoubtraces PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_targetfolder
    test_targetfolder.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_targetfolder PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_intofolder
    test_intofolder.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_intofolder PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_properties
    test_fileproperties.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_properties PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_templates
    test_templates.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_templates PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_samediskfolders
    test_samediskfolders.cpp testmounts.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_samediskfolders PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_onlycopy
    test_onlycopy.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_onlycopy PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_fileid
    test_fileid.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_fileid PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_movemapped
    test_movemapped.cpp transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_movemapped PRIVATE ${CMAKE_DL_LIBS})
# /tmp is often in memory, and there the kernel tells nothing about a mapped write.
# The build folder is normally on a real disk.
phosphor_append_test_environment(test_phosphorservicefiles_movemapped "TMPDIR=${CMAKE_CURRENT_BINARY_DIR}")
_phosphorservicefiles_test(test_phosphorservicefiles_replace
    test_replace.cpp replacetest.h transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_replace PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_replaceback
    test_replaceback.cpp replacetest.h transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_replaceback PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_replaceresults
    test_replaceresults.cpp replacetest.h transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_replaceresults PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_replaceundo
    test_replaceundo.cpp replacetest.h transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_replaceundo PRIVATE ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_replacesweep
    test_replacesweep.cpp replacetest.h transfertest.h trashtest.cpp filecalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_replacesweep PRIVATE ${CMAKE_DL_LIBS})
# It runs some thousand actions, and a sanitizer makes it slow.
set_tests_properties(test_phosphorservicefiles_replacesweep PROPERTIES TIMEOUT 300)
_phosphorservicefiles_test(test_phosphorservicefiles_copymount
    test_copymount.cpp testmounts.cpp trashtest.cpp filetestguard.cpp)
_phosphorservicefiles_test(test_phosphorservicefiles_qmlfacade
    test_qmlfacade.cpp systemcalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_qmlfacade PRIVATE ${CMAKE_DL_LIBS})

# The library does not export its threads, so this test builds their source.
_phosphorservicefiles_test(test_phosphorservicefiles_workerthreads test_workerthreads.cpp ../src/workerthreads.cpp)
target_include_directories(test_phosphorservicefiles_workerthreads PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(test_phosphorservicefiles_workerthreads PRIVATE ${CMAKE_DL_LIBS})

# The library does not export these marks.
_phosphorservicefiles_test(test_phosphorservicefiles_hidings test_hidings.cpp ../src/hidings.cpp ../src/nametext.cpp)
target_include_directories(test_phosphorservicefiles_hidings PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(test_phosphorservicefiles_hidings PRIVATE PhosphorDesktopLaunch)
_phosphorservicefiles_test(test_phosphorservicefiles_removals test_removals.cpp ../src/removals.cpp)
target_include_directories(test_phosphorservicefiles_removals PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)

# The parts of the app links. The library does not export them, so these tests
# build their sources.
_phosphorservicefiles_test(test_phosphorservicefiles_execline
    test_execline.cpp ../src/desktopfile.cpp ../src/nametext.cpp
    ../src/approvalkey.cpp)
_phosphorservicefiles_test(test_phosphorservicefiles_approvalstore
    test_approvalstore.cpp systemcalls.cpp filetestguard.cpp
    ../src/approvalstore.cpp ../src/descriptor.cpp ../src/filecontent.cpp ../src/nametext.cpp)
_phosphorservicefiles_test(test_phosphorservicefiles_systemapps
    test_systemapps.cpp systemcalls.cpp filetestguard.cpp
    ../src/systemapps.cpp ../src/descriptor.cpp ../src/filecontent.cpp)
target_link_libraries(test_phosphorservicefiles_approvalstore PRIVATE ${CMAKE_DL_LIBS})
target_link_libraries(test_phosphorservicefiles_systemapps PRIVATE ${CMAKE_DL_LIBS})
foreach(_test execline approvalstore)
    target_link_libraries(test_phosphorservicefiles_${_test} PRIVATE PhosphorDesktopLaunch)
endforeach()
foreach(_test execline approvalstore systemapps)
    target_include_directories(test_phosphorservicefiles_${_test} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
endforeach()

_phosphorservicefiles_test(test_phosphorservicefiles_applinks
    test_applinks.cpp systemcalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_applinks PRIVATE ${CMAKE_DL_LIBS})
target_compile_definitions(test_phosphorservicefiles_applinks
    PRIVATE LAUNCHED_APP="$<TARGET_FILE:phosphordesktoplaunch_launchedapp>")
add_dependencies(test_phosphorservicefiles_applinks phosphordesktoplaunch_launchedapp)
_phosphorservicefiles_test(test_phosphorservicefiles_fileopener
    test_fileopener.cpp systemcalls.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_fileopener PRIVATE Qt6::DBus ${CMAKE_DL_LIBS})
target_compile_definitions(test_phosphorservicefiles_fileopener
    PRIVATE LAUNCHED_APP="$<TARGET_FILE:phosphordesktoplaunch_launchedapp>")
add_dependencies(test_phosphorservicefiles_fileopener phosphordesktoplaunch_launchedapp)
_phosphorservicefiles_test(test_phosphorservicefiles_busapp test_busapp.cpp filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_busapp PRIVATE Qt6::DBus)
_phosphorservicefiles_test(test_phosphorservicefiles_fileshare test_fileshare.cpp fakeportal.h filetestguard.cpp)
target_link_libraries(test_phosphorservicefiles_fileshare PRIVATE Qt6::DBus)
# The machine has no dbus-run-session.
set_tests_properties(test_phosphorservicefiles_fileshare PROPERTIES SKIP_RETURN_CODE 77)
# The rules of mimeapps.list and the save of this file.
_phosphorservicefiles_test(test_phosphorservicefiles_mimeapps
    test_mimeapps.cpp renamecalls.cpp filetestguard.cpp
    ../src/appcatalog.cpp ../src/appchoice.cpp ../src/approvalkey.cpp ../src/descriptor.cpp ../src/desktopfile.cpp
    ../src/entrymove.cpp ../src/filecontent.cpp ../src/filetype.cpp ../src/folderscan.cpp ../src/launchplan.cpp
    ../src/mimeapps.cpp ../src/mimeappsfile.cpp ../src/nametext.cpp ../src/systemapps.cpp ../src/trashgate.cpp)
target_include_directories(test_phosphorservicefiles_mimeapps PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(test_phosphorservicefiles_mimeapps PRIVATE PhosphorDesktopLaunch ${CMAKE_DL_LIBS})
_phosphorservicefiles_test(test_phosphorservicefiles_fulldisk
    test_fulldisk.cpp filetestguard.cpp
    ../src/descriptor.cpp ../src/desktopfile.cpp ../src/entrymove.cpp ../src/filecontent.cpp ../src/mimeapps.cpp
    ../src/mimeappsfile.cpp ../src/nametext.cpp ../src/trashgate.cpp)
target_include_directories(test_phosphorservicefiles_fulldisk PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(test_phosphorservicefiles_fulldisk PRIVATE PhosphorDesktopLaunch)
# These sources have equal names in their anonymous namespaces.
set_target_properties(
    test_phosphorservicefiles_execline
    test_phosphorservicefiles_approvalstore
    test_phosphorservicefiles_systemapps
    test_phosphorservicefiles_applinks
    test_phosphorservicefiles_fileopener
    test_phosphorservicefiles_mimeapps
    test_phosphorservicefiles_fulldisk
    PROPERTIES UNITY_BUILD OFF
)
