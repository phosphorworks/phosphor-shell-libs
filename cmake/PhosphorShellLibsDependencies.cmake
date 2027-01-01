# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# What the shell libraries build from that is not in this repository: the
# phosphor-libs commit they build against, pinned to its archive by version,
# URL and SHA-256. nix/package.nix repeats the pin, so change both. The phosphor-libs
# tree pins its own third-party sources (Luau, jsoncons) in its
# cmake/PhosphorDependencies.cmake, at the commit pinned here.
#
# An app that adds this tree as a subproject has added
# phosphor-libs already, from its own pin, and phosphor_shell_libs_add_phosphor_libs()
# then uses that tree and fetches nothing. The app's pin wins.
#
# How phosphor-libs is obtained otherwise, in order:
#
#   1. PHOSPHOR_DEPS_ARCHIVES names a directory holding the archives under their
#      FILE names: this one and the library tree's. Each is checked against its
#      SHA-256 and extracted into the build tree. Nothing is downloaded and CPM
#      is never loaded.
#   2. PHOSPHOR_LIBS_GIT_REF names a branch, tag or commit. CPM clones
#      phosphor-libs at that ref instead of the pinned archive
#      (-DPHOSPHOR_LIBS_GIT_REF=main).
#   3. Otherwise CPM.cmake (pinned by hash) downloads the pinned archive once
#      into CPM_SOURCE_CACHE, .cache/cpm at this repository's root unless the
#      cache variable or the environment variable says otherwise.
#
# CPM's own override applies to 2 and 3: -DCPM_phosphor-libs_SOURCE=<dir> builds
# a local checkout, such as the sibling ../phosphor-libs, in place of either.
#
# Script mode, for packagers and CI:
#
#   cmake -DPHOSPHOR_DEPS_FETCH=<dir> [-DPHOSPHOR_DEPS_FETCH_TESTS=ON] -P cmake/PhosphorShellLibsDependencies.cmake
#
# downloads the phosphor-libs archive and every archive that tree pins into
# <dir>, so <dir> can be handed to PHOSPHOR_DEPS_ARCHIVES. With
# PHOSPHOR_DEPS_FETCH_TESTS it also downloads the archives only that tree's
# test suite reads, for an offline build that runs the tests.
#
# Bumping the pin: change its VERSION, URL, FILE and SHA256 together, with the
# hash taken from a download you checked.

include_guard(GLOBAL)

# The address that serves the phosphor-works repositories. Each pin of one of
# them names its archive under this address. With -DPHOSPHOR_FORGE=<url>, a
# build fetches from another address that serves the same archives, such as
# the organization under a new name. The pin files of the pinned libraries
# read the same variable. workspace/tools/sync writes the default.
if(NOT PHOSPHOR_FORGE)
    set(PHOSPHOR_FORGE "https://github.com/phosphorworks")
endif()

# ─── Pins ────────────────────────────────────────────────────────────────────
set(PHOSPHOR_SHELL_LIBS_DEPS phosphor-libs phosphor-components)

# The phosphor-libs commit (LGPL-2.1-or-later, phosphorworks/phosphor-libs)
# the shell libraries build against. A commit, not a release, so VERSION is the
# commit hash.
set(PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_VERSION "a58857c2ad0ffcc9475e7ab87409c53766544bc9")
set(PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_URL "${PHOSPHOR_FORGE}/phosphor-libs/archive/a58857c2ad0ffcc9475e7ab87409c53766544bc9.tar.gz")
set(PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_FILE "phosphor-libs-a58857c2ad0ffcc9475e7ab87409c53766544bc9.tar.gz")
set(PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_SHA256 "9c83472df9601f4fe20ac068e3d3a04e12133090f0943455ecc9564b929a6c51")

# The phosphor-components commit (LGPL-2.1-or-later,
# phosphorworks/phosphor-components) providing Phosphor.Design and Phosphor.Style for the
# phosphor-shell-* QML surfaces. Its phosphor-libs pin matches the one above.
set(PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_VERSION "84d097563a6de69f731213b4b75497e0718371fc")
set(PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_URL "${PHOSPHOR_FORGE}/phosphor-components/archive/84d097563a6de69f731213b4b75497e0718371fc.tar.gz")
set(PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_FILE "phosphor-components-84d097563a6de69f731213b4b75497e0718371fc.tar.gz")
set(PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_SHA256 "eb1eef72b4b86d51c93a1cd3cfb537074e4e4227f40ce4e4124d4e25d25b3a96")

# CPM.cmake itself, the same release phosphor-libs pins, so that tree uses
# this copy.
set(PHOSPHOR_CPM_VERSION "0.43.2")
set(PHOSPHOR_CPM_SHA256 "49a3bef91ceb65bb66d57255e12d1ffd22abc2f6408fa9fe4534c544a2f232aa")

get_filename_component(_PHOSPHOR_SHELL_LIBS_DEPS_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# _phosphor_shell_libs_extract(<archive> <dest> <stamp>): <archive> unpacked into
# <dest> with its single top-level directory removed. The stamp is written after
# the extraction finishes, so one cut short is redone next time.
function(_phosphor_shell_libs_extract archive dest stamp)
    if(EXISTS "${stamp}" AND IS_DIRECTORY "${dest}")
        return()
    endif()
    file(REMOVE_RECURSE "${dest}" "${dest}.tmp")
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${dest}.tmp")
    file(GLOB _top LIST_DIRECTORIES true "${dest}.tmp/*")
    list(LENGTH _top _count)
    if(_count EQUAL 1 AND IS_DIRECTORY "${_top}")
        file(RENAME "${_top}" "${dest}")
        file(REMOVE_RECURSE "${dest}.tmp")
    else()
        file(RENAME "${dest}.tmp" "${dest}")
    endif()
    file(TOUCH "${stamp}")
endfunction()

# _phosphor_shell_libs_download_file(<url> <file> <sha256> <hint> <limit>...): <url> as <file>.
# To a .part file, renamed only once its hash checks, so a broken download
# never sits under the real name. Three tries, because a network fault is often
# short. A wrong hash or an HTTP error such as 404 gets no second one. <hint>
# ends the message of a failed download, and <limit> is the time limit that
# file(DOWNLOAD) gets.
function(_phosphor_shell_libs_download_file url file sha256 hint)
    foreach(try RANGE 1 3)
        file(DOWNLOAD "${url}" "${file}.part" ${ARGN} STATUS status LOG log)
        list(GET status 0 code)
        if(code EQUAL 0 OR try EQUAL 3
           OR (code EQUAL 22 AND NOT log MATCHES "returned error: (403|408|429|5[0-9][0-9])"))
            break()
        endif()
        message(STATUS "Could not download ${url} (${status}). Trying again in 5 seconds")
        execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 5)
    endforeach()
    if(NOT code EQUAL 0)
        file(REMOVE "${file}.part")
        list(GET status 1 why)
        message(FATAL_ERROR "Could not download ${url}: ${why}. ${hint}")
    endif()
    file(SHA256 "${file}.part" have)
    if(NOT have STREQUAL sha256)
        file(REMOVE "${file}.part")
        message(FATAL_ERROR "${url} does not match its pin:\n  expected ${sha256}\n  got      ${have}")
    endif()
    file(RENAME "${file}.part" "${file}")
endfunction()

# ─── Script mode: download every archive ─────────────────────────────────────
if(CMAKE_SCRIPT_MODE_FILE)
    if(NOT PHOSPHOR_DEPS_FETCH)
        message(FATAL_ERROR "usage: cmake -DPHOSPHOR_DEPS_FETCH=<dir> -P ${CMAKE_CURRENT_LIST_FILE}")
    endif()
    get_filename_component(_dir "${PHOSPHOR_DEPS_FETCH}" ABSOLUTE)
    file(MAKE_DIRECTORY "${_dir}")
    foreach(_name IN LISTS PHOSPHOR_SHELL_LIBS_DEPS)
        set(_file "${_dir}/${PHOSPHOR_SHELL_LIBS_DEP_${_name}_FILE}")
        set(_have "")
        if(EXISTS "${_file}")
            file(SHA256 "${_file}" _have)
        endif()
        if(NOT _have STREQUAL PHOSPHOR_SHELL_LIBS_DEP_${_name}_SHA256)
            message(STATUS "Downloading ${PHOSPHOR_SHELL_LIBS_DEP_${_name}_URL}")
            _phosphor_shell_libs_download_file("${PHOSPHOR_SHELL_LIBS_DEP_${_name}_URL}" "${_file}"
                "${PHOSPHOR_SHELL_LIBS_DEP_${_name}_SHA256}"
                "Run the script again: it keeps the archives that it has." INACTIVITY_TIMEOUT 60)
        endif()
        message(STATUS "${PHOSPHOR_SHELL_LIBS_DEP_${_name}_FILE}: ok")
    endforeach()
    # The library tree's own pins, read from the pinned tree itself.
    set(_libs_archive "${_dir}/${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_FILE}")
    set(_libs_tmp "${_dir}/.phosphor-libs-${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_VERSION}")
    _phosphor_shell_libs_extract("${_libs_archive}" "${_libs_tmp}" "${_libs_tmp}.stamp")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" "-DPHOSPHOR_DEPS_FETCH=${_dir}"
                "-DPHOSPHOR_FORGE=${PHOSPHOR_FORGE}"
                "-DPHOSPHOR_DEPS_FETCH_TESTS=${PHOSPHOR_DEPS_FETCH_TESTS}"
                -P "${_libs_tmp}/cmake/PhosphorDependencies.cmake"
        RESULT_VARIABLE _rc)
    file(REMOVE_RECURSE "${_libs_tmp}" "${_libs_tmp}.stamp")
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "Fetching the archives phosphor-libs ${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_VERSION} pins failed")
    endif()
    return()
endif()

# ─── Configure mode ──────────────────────────────────────────────────────────

# A package build that builds phosphor-libs on its own, from the commit pinned
# above, turns this on: the shell libraries then link that installed
# phosphor-libs, and the tree is not built. Each library finds the packages it
# links itself. The Nix package does this (nix/package.nix), so that
# phosphor-libs is a derivation of its own, which CI caches. Nothing checks the
# commit of the installed libraries: the build that installs them must take the
# pin from this file.
option(PHOSPHOR_LIBS_INSTALLED
    "Link an installed phosphor-libs, built from the pinned commit, instead of building the pinned tree" OFF)
# The CMake packages of the installed phosphor-libs that the shell libraries
# link. Found at the top of the tree, because the targets of a package are
# visible only in the directory that finds it and below, and the targets of one
# library reach the link of another (a static QML module passes its links on).
set(PHOSPHOR_SHELL_LIBS_PHOSPHOR_PACKAGES
    PhosphorAnimation PhosphorAudio PhosphorControl PhosphorDBus PhosphorFsLoader PhosphorIdentity PhosphorIpc
    PhosphorLayer PhosphorLayoutApi PhosphorPaths PhosphorProtocol PhosphorRegistry PhosphorRendering
    PhosphorServiceIdle PhosphorWayland)

# phosphor_shell_libs_add_phosphor_libs()
#
# Makes the phosphor-libs targets available, and leaves PHOSPHOR_LIBS_SOURCE_DIR
# naming the tree in use. A macro, so CPM loads and sets its variables in the
# caller's scope: call it from the top-level CMakeLists. With
# PHOSPHOR_LIBS_INSTALLED it only unpacks the pinned tree, for its CMake
# modules (the test helpers), and finds the installed packages
# (PHOSPHOR_SHELL_LIBS_PHOSPHOR_PACKAGES) in place of adding the targets.
macro(phosphor_shell_libs_add_phosphor_libs)
    # Asked of a target, not of PHOSPHOR_LIBS_CMAKE_DIR: that is a cache entry,
    # so it outlives the configure that set it, and a reconfigure would take a
    # stale one for a tree that is not added this time.
    if(TARGET PhosphorIpc)
        # An app added phosphor-libs before this tree, from its own pin.
    elseif(PHOSPHOR_DEPS_ARCHIVES)
        set(_psl_archive "${PHOSPHOR_DEPS_ARCHIVES}/${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_FILE}")
        if(NOT EXISTS "${_psl_archive}")
            message(FATAL_ERROR
                "PHOSPHOR_DEPS_ARCHIVES is ${PHOSPHOR_DEPS_ARCHIVES}, which has no ${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_FILE}. "
                "Fill it with cmake -DPHOSPHOR_DEPS_FETCH=<dir> -P cmake/PhosphorShellLibsDependencies.cmake")
        endif()
        file(SHA256 "${_psl_archive}" _psl_have)
        if(NOT _psl_have STREQUAL PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_SHA256)
            message(FATAL_ERROR "${_psl_archive} does not match its pin:\n"
                                "  expected ${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_SHA256}\n  got      ${_psl_have}")
        endif()
        set(_psl_root "${CMAKE_BINARY_DIR}/_phosphor_deps")
        set(_psl_dest "${_psl_root}/phosphor-libs-${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_VERSION}")
        _phosphor_shell_libs_extract("${_psl_archive}" "${_psl_dest}"
            "${_psl_root}/.phosphor-libs-${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_VERSION}-${_psl_have}")
        if(PHOSPHOR_LIBS_INSTALLED)
            set(PHOSPHOR_LIBS_CMAKE_DIR "${_psl_dest}/cmake")
        else()
            add_subdirectory("${_psl_dest}" "${CMAKE_BINARY_DIR}/_deps/phosphor-libs-build")
        endif()
    else()
        if(NOT COMMAND CPMAddPackage)
            if(NOT DEFINED CPM_SOURCE_CACHE AND NOT DEFINED ENV{CPM_SOURCE_CACHE})
                set(CPM_SOURCE_CACHE "${_PHOSPHOR_SHELL_LIBS_DEPS_ROOT}/.cache/cpm" CACHE PATH
                    "Where CPM.cmake keeps downloaded packages, shared by every build directory")
            endif()
            if(DEFINED CPM_SOURCE_CACHE)
                set(_psl_cpm "${CPM_SOURCE_CACHE}/cpm/CPM_${PHOSPHOR_CPM_VERSION}.cmake")
            else()
                set(_psl_cpm "$ENV{CPM_SOURCE_CACHE}/cpm/CPM_${PHOSPHOR_CPM_VERSION}.cmake")
            endif()
            set(_psl_cpm_have "")
            if(EXISTS "${_psl_cpm}")
                file(SHA256 "${_psl_cpm}" _psl_cpm_have)
            endif()
            if(NOT _psl_cpm_have STREQUAL PHOSPHOR_CPM_SHA256)
                _phosphor_shell_libs_download_file(
                    "https://github.com/cpm-cmake/CPM.cmake/releases/download/v${PHOSPHOR_CPM_VERSION}/CPM.cmake"
                    "${_psl_cpm}" "${PHOSPHOR_CPM_SHA256}"
                    "Configure with network access once, or pass -DPHOSPHOR_DEPS_ARCHIVES=<dir>."
                    TIMEOUT 60)
            endif()
            include("${_psl_cpm}")
        endif()
        set(PHOSPHOR_LIBS_GIT_REF "" CACHE STRING
            "Build phosphor-libs from this git branch, tag or commit instead of the pinned archive. Empty: the pin")
        set(_psl_download_only)
        if(PHOSPHOR_LIBS_INSTALLED)
            set(_psl_download_only DOWNLOAD_ONLY YES)
        endif()
        if(PHOSPHOR_LIBS_GIT_REF)
            CPMAddPackage(NAME phosphor-libs
                          GIT_REPOSITORY "${PHOSPHOR_FORGE}/phosphor-libs.git"
                          GIT_TAG "${PHOSPHOR_LIBS_GIT_REF}"
                          GIT_SHALLOW NO
                          ${_psl_download_only})
        else()
            CPMAddPackage(NAME phosphor-libs
                          URL "${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_URL}"
                          URL_HASH SHA256=${PHOSPHOR_SHELL_LIBS_DEP_phosphor-libs_SHA256}
                          ${_psl_download_only})
        endif()
        if(PHOSPHOR_LIBS_INSTALLED)
            set(PHOSPHOR_LIBS_CMAKE_DIR "${phosphor-libs_SOURCE_DIR}/cmake")
        endif()
    endif()
    if(NOT PHOSPHOR_LIBS_CMAKE_DIR)
        message(FATAL_ERROR "The phosphor-libs tree did not set PHOSPHOR_LIBS_CMAKE_DIR. It is older than the "
                            "commit cmake/PhosphorShellLibsDependencies.cmake pins.")
    endif()
    if(PHOSPHOR_LIBS_INSTALLED AND NOT TARGET PhosphorIpc)
        foreach(_psl_package IN LISTS PHOSPHOR_SHELL_LIBS_PHOSPHOR_PACKAGES)
            find_package(${_psl_package} CONFIG REQUIRED)
        endforeach()
        message(STATUS "phosphor-shell-libs: links the installed phosphor-libs in ${PhosphorPaths_DIR}")
    endif()
    get_filename_component(PHOSPHOR_LIBS_SOURCE_DIR "${PHOSPHOR_LIBS_CMAKE_DIR}/.." ABSOLUTE)
endmacro()

option(PHOSPHOR_COMPONENTS_INSTALLED
    "Link an installed phosphor-components, built from the pinned commit, instead of building the pinned tree" OFF)

# Adds the modules of the phosphor-components tree in <root> that no parent has
# added yet, each as a STATIC module only.
macro(_phosphor_shell_libs_add_component_modules root)
    set(PHOSPHOR_COMPONENTS_QML_INSTALL OFF)
    if(NOT TARGET PhosphorDesign::PhosphorDesignQml)
        add_subdirectory("${root}/libs/phosphor-design" "${CMAKE_BINARY_DIR}/_deps/phosphor-design-build")
    endif()
    if(NOT TARGET PhosphorStyle::PhosphorStyleQml)
        add_subdirectory("${root}/libs/phosphor-style" "${CMAKE_BINARY_DIR}/_deps/phosphor-style-build")
    endif()
endmacro()

# phosphor_shell_libs_add_phosphor_components()
#
# Makes Phosphor.Design (PhosphorDesign::PhosphorDesignQml and
# PhosphorDesignQmlplugin) and Phosphor.Style (PhosphorStyle::PhosphorStyleQml
# and PhosphorStyleQmlplugin) available to the phosphor-shell-* QML surfaces.
# Reuses each target that a parent app or the workspace superbuild has already
# added from phosphor-components. Only libs/phosphor-design and
# libs/phosphor-style are added in-tree, so phosphor-shell-libs pulls no other
# module of phosphor-components.
macro(phosphor_shell_libs_add_phosphor_components)
    if(TARGET PhosphorDesign::PhosphorDesignQml AND TARGET PhosphorStyle::PhosphorStyleQml)
        # A parent app or the workspace superbuild already added phosphor-components.
    elseif(PHOSPHOR_COMPONENTS_INSTALLED)
        find_package(PhosphorDesign CONFIG REQUIRED)
        find_package(PhosphorStyle CONFIG REQUIRED)
        message(STATUS "phosphor-shell-libs: links the installed phosphor-components in ${PhosphorDesign_DIR}")
    elseif(PHOSPHOR_DEPS_ARCHIVES)
        set(_psl_pc_archive "${PHOSPHOR_DEPS_ARCHIVES}/${PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_FILE}")
        if(NOT EXISTS "${_psl_pc_archive}")
            message(FATAL_ERROR
                "PHOSPHOR_DEPS_ARCHIVES is ${PHOSPHOR_DEPS_ARCHIVES}, which has no "
                "${PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_FILE}. "
                "Fill it with cmake -DPHOSPHOR_DEPS_FETCH=<dir> -P cmake/PhosphorShellLibsDependencies.cmake")
        endif()
        file(SHA256 "${_psl_pc_archive}" _psl_pc_have)
        if(NOT _psl_pc_have STREQUAL PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_SHA256)
            message(FATAL_ERROR "${_psl_pc_archive} does not match its pin:\n"
                                "  expected ${PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_SHA256}\n  got      ${_psl_pc_have}")
        endif()
        set(_psl_pc_root "${CMAKE_BINARY_DIR}/_phosphor_deps")
        set(_psl_pc_dest "${_psl_pc_root}/phosphor-components-${PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_VERSION}")
        _phosphor_shell_libs_extract("${_psl_pc_archive}" "${_psl_pc_dest}"
            "${_psl_pc_root}/.phosphor-components-${PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_VERSION}-${_psl_pc_have}")
        _phosphor_shell_libs_add_component_modules("${_psl_pc_dest}")
    else()
        set(PHOSPHOR_COMPONENTS_GIT_REF "" CACHE STRING
            "Build phosphor-components from this git branch, tag or commit instead of the pinned archive. Empty: the pin")
        if(PHOSPHOR_COMPONENTS_GIT_REF)
            CPMAddPackage(NAME phosphor-components
                          GIT_REPOSITORY "${PHOSPHOR_FORGE}/phosphor-components.git"
                          GIT_TAG "${PHOSPHOR_COMPONENTS_GIT_REF}"
                          GIT_SHALLOW NO
                          DOWNLOAD_ONLY YES)
        else()
            CPMAddPackage(NAME phosphor-components
                          URL "${PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_URL}"
                          URL_HASH SHA256=${PHOSPHOR_SHELL_LIBS_DEP_phosphor-components_SHA256}
                          DOWNLOAD_ONLY YES)
        endif()
        _phosphor_shell_libs_add_component_modules("${phosphor-components_SOURCE_DIR}")
    endif()
    foreach(_psl_pc_target PhosphorDesign::PhosphorDesignQml PhosphorStyle::PhosphorStyleQml)
        if(NOT TARGET ${_psl_pc_target})
            message(FATAL_ERROR "phosphor-components defines no ${_psl_pc_target}")
        endif()
    endforeach()
endmacro()
