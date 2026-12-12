# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# phosphor_shell_libs_apply_test_qml_runtime_fixes()
#
# Qt 6.8 to 6.12.1 can destroy the JavaScript wrapper of a live object during
# an incremental collection of the QML engine (QTBUG-152364). A QML test then
# reads a member of a live object as undefined ("Cannot find member data") and
# fails in some runs only. An app turns the incremental collection off in its
# main() with PhosphorPaths::applyQmlRuntimeFixes(). The phosphor-libs that
# this branch pins does not have that function. So when this tree builds with
# a Qt below 6.12.2, CTest sets QV4_GC_TIMELIMIT=0 before it runs the tests,
# unless the environment already has a value that the QML engine reads as a
# number, as the function does. Each test inherits it, and so does each
# program that a test starts. Each directory with tests reads the script, so
# a CTest run from a directory below the build root gets it too.
#
# Call it from the root CMakeLists.txt when the tests are on.

include_guard(GLOBAL)

function(phosphor_shell_libs_apply_test_qml_runtime_fixes)
    if(NOT Qt6_VERSION OR Qt6_VERSION VERSION_GREATER_EQUAL 6.12.2)
        return()
    endif()
    # CTest reads this file with the CTestTestfile.cmake of each directory
    # that has tests, before it runs a test. A second read changes nothing.
    set(_script "${CMAKE_CURRENT_BINARY_DIR}/PhosphorShellLibsTestQmlRuntime.ctest.cmake")
    file(WRITE "${_script}"
"# Written by phosphor_shell_libs_apply_test_qml_runtime_fixes() (QTBUG-152364).
if(NOT \"\$ENV{QV4_GC_TIMELIMIT}\" MATCHES \"^[ \\t]*[-+]?[0-9]\")
  set(ENV{QV4_GC_TIMELIMIT} 0)
endif()
")
    set(_dirs "${CMAKE_CURRENT_SOURCE_DIR}")
    while(_dirs)
        list(POP_FRONT _dirs _dir)
        get_property(_subdirs DIRECTORY "${_dir}" PROPERTY SUBDIRECTORIES)
        list(APPEND _dirs ${_subdirs})
        get_property(_tests DIRECTORY "${_dir}" PROPERTY TESTS)
        if(_tests OR _dir STREQUAL CMAKE_CURRENT_SOURCE_DIR)
            set_property(DIRECTORY "${_dir}" APPEND PROPERTY TEST_INCLUDE_FILES "${_script}")
        endif()
    endwhile()
    message(STATUS "QML runtime fixes (QTBUG-152364): CTest sets QV4_GC_TIMELIMIT=0 for the tests")
endfunction()
