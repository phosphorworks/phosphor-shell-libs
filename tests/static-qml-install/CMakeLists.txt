# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# The STATIC QML modules of an installed phosphor-shell-libs, as a program that
# links the installed tree uses them (the Nix package of an app does). The
# test installs this build into a DESTDIR, then configures and builds
# consumer/ against it with find_package, and runs its programs: one links each
# module and its plugin, one lets qt_import_qml_plugins() link the plugins that
# its QML file imports, and one links no module and loads the installed SHARED
# plugin of Phosphor.Theme. RunInstallTest.cmake does the steps.
#
# A DESTDIR install moves only a tree whose package files name relative
# directories. A build that names an absolute library or include directory,
# as the Nix package does ($out/lib), installs package files that name the
# final location, where nothing is installed yet, so it has no such test. Its
# CI checks the installed files instead (nix-verify in ci.yml).
foreach(_psl_dir IN ITEMS CMAKE_INSTALL_LIBDIR CMAKE_INSTALL_INCLUDEDIR KDE_INSTALL_LIBDIR KDE_INSTALL_INCLUDEDIR)
    if(IS_ABSOLUTE "${${_psl_dir}}")
        message(STATUS "phosphor_shell_libs_static_qml_install: not built, ${_psl_dir} is absolute")
        return()
    endif()
endforeach()

add_test(NAME phosphor_shell_libs_static_qml_install
    COMMAND ${CMAKE_COMMAND}
        "-DPHOSPHOR_BUILD_DIR=${CMAKE_BINARY_DIR}"
        "-DPHOSPHOR_INSTALL_PREFIX=${CMAKE_INSTALL_PREFIX}"
        "-DPHOSPHOR_INSTALL_LIBDIR=${KDE_INSTALL_LIBDIR}"
        "-DPHOSPHOR_INSTALL_QMLDIR=${KDE_INSTALL_QMLDIR}"
        "-DPHOSPHOR_SHARED_THEME=${PHOSPHOR_THEME_QML_INSTALL}"
        "-DPHOSPHOR_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/work"
        "-DPHOSPHOR_CONSUMER_DIR=${CMAKE_CURRENT_SOURCE_DIR}/consumer"
        "-DPHOSPHOR_GENERATOR=${CMAKE_GENERATOR}"
        "-DPHOSPHOR_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        "-DPHOSPHOR_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
        "-DPHOSPHOR_CXX_FLAGS=${CMAKE_CXX_FLAGS}"
        "-DPHOSPHOR_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/RunInstallTest.cmake"
)
# The install copies the whole tree, phosphor-libs' included, and the consumer
# build compiles Qt's generated sources, which takes longer than a unit test.
set_tests_properties(phosphor_shell_libs_static_qml_install PROPERTIES
    TIMEOUT 600
    LABELS install
)
