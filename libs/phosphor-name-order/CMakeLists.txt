# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorNameOrder: the order of names that a person reads. It is one internal
# header. The libraries here that sort names include it in their sources only,
# so there is no package, and the header is not installed.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

find_package(Qt6 REQUIRED COMPONENTS Core)

add_library(PhosphorNameOrder INTERFACE include/PhosphorNameOrder/NameCollator.h)
target_include_directories(PhosphorNameOrder INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(PhosphorNameOrder INTERFACE cxx_std_23)
target_link_libraries(PhosphorNameOrder INTERFACE Qt6::Core)

if(PHOSPHOR_SHELL_LIBS_TESTS)
    add_subdirectory(tests)
endif()
