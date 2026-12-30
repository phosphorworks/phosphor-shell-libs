# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# The install rules of a surface library: a library that is one STATIC QML
# module (phosphor-shell-bar and its siblings). A library that has a shared
# library too installs that one in the export set of the same package. The
# root CMakeLists.txt includes this file after it adds phosphor-libs, whose
# cmake/PhosphorSuite.cmake has the install functions that it calls.
#
# phosphor_shell_libs_install_qml_package(<target>
#     PACKAGE <package> VERSION <version>
#     [QT_COMPONENTS <component>...]
#     [PACKAGES <package>...]
#     [PKG_CONFIG <prefix>=<module>...])
#
# Installs <target> and its plugin as phosphor_install_static_qml_module()
# does, in the export set <package>Targets with the namespace <package>::, and
# the package files <package>Config.cmake and <package>ConfigVersion.cmake. The
# package config finds what the module links: the Qt6 components
# QT_COMPONENTS, the CMake packages PACKAGES, and for each PKG_CONFIG entry the
# pkg-config module <module> as the target PkgConfig::<prefix>. Then it makes
# the plugin name that Qt gave (<target>plugin) an alias of the exported
# plugin, and sets <package>_STATIC_QML_IMPORT_PATH, as the packages of
# phosphor-libs do.
include_guard(GLOBAL)

set(_PHOSPHOR_SHELL_LIBS_QML_CONFIG_IN "${CMAKE_CURRENT_LIST_DIR}/PhosphorShellLibsQmlConfig.cmake.in")

function(phosphor_shell_libs_install_qml_package target)
    cmake_parse_arguments(arg "" "PACKAGE;VERSION" "QT_COMPONENTS;PACKAGES;PKG_CONFIG" ${ARGN})
    if(arg_UNPARSED_ARGUMENTS OR NOT arg_PACKAGE OR NOT arg_VERSION)
        message(FATAL_ERROR
            "phosphor_shell_libs_install_qml_package: <target> PACKAGE <package> VERSION <version>, got: ${ARGN}")
    endif()
    set(_package "${arg_PACKAGE}")
    set(_cmake_dir "${KDE_INSTALL_LIBDIR}/cmake/${_package}")

    phosphor_install_static_qml_module(${target} EXPORT ${_package}Targets)
    phosphor_install_devel(EXPORT ${_package}Targets
        FILE ${_package}Targets.cmake
        NAMESPACE ${_package}::
        DESTINATION ${_cmake_dir}
    )

    # The values that the config template reads.
    set(PSL_PACKAGE "${_package}")
    set(PSL_TARGET "${target}")
    set(PSL_PLUGIN "${target}plugin")
    list(JOIN arg_QT_COMPONENTS " " PSL_QT_COMPONENTS)
    list(JOIN arg_PACKAGES " " PSL_PACKAGES)
    set(PSL_PKG_CONFIG "")
    foreach(_entry IN LISTS arg_PKG_CONFIG)
        if(NOT _entry MATCHES "^([A-Za-z0-9_]+)=(.+)$")
            message(FATAL_ERROR "phosphor_shell_libs_install_qml_package: PKG_CONFIG takes <prefix>=<module>, got ${_entry}")
        endif()
        string(APPEND PSL_PKG_CONFIG
            "if(NOT TARGET PkgConfig::${CMAKE_MATCH_1})\n"
            "    pkg_check_modules(${CMAKE_MATCH_1} REQUIRED QUIET IMPORTED_TARGET GLOBAL ${CMAKE_MATCH_2})\n"
            "endif()\n")
    endforeach()
    if(PSL_PKG_CONFIG)
        string(PREPEND PSL_PKG_CONFIG "find_dependency(PkgConfig)\n")
    endif()

    include(CMakePackageConfigHelpers)
    phosphor_static_qml_import_dir(PHOSPHOR_STATIC_QML_IMPORT_DIR)
    configure_package_config_file(
        "${_PHOSPHOR_SHELL_LIBS_QML_CONFIG_IN}"
        "${CMAKE_CURRENT_BINARY_DIR}/${_package}Config.cmake"
        INSTALL_DESTINATION ${_cmake_dir}
        PATH_VARS PHOSPHOR_STATIC_QML_IMPORT_DIR
    )
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/${_package}ConfigVersion.cmake"
        VERSION ${arg_VERSION}
        COMPATIBILITY SameMajorVersion
    )
    phosphor_install_devel(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/${_package}Config.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/${_package}ConfigVersion.cmake"
        DESTINATION ${_cmake_dir}
    )
endfunction()
