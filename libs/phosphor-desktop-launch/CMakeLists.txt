# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorDesktopLaunch: the reader of the Exec line and the start of an app,
# for the libraries here that start apps. Each of them compiles these objects
# into itself. So there is no package, the headers are not installed, and the
# libraries do not link each other.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

find_package(Qt6 REQUIRED COMPONENTS Core DBus)

add_library(PhosphorDesktopLaunch OBJECT
    include/PhosphorDesktopLaunch/BusStart.h
    include/PhosphorDesktopLaunch/ExecLine.h
    include/PhosphorDesktopLaunch/LaunchPlan.h
    include/PhosphorDesktopLaunch/LetterStack.h
    include/PhosphorDesktopLaunch/ValueText.h
    src/busstart.cpp
    src/execline.cpp
    src/launchplan.cpp
    src/letterstack.cpp
    src/valuetext.cpp
)

target_include_directories(PhosphorDesktopLaunch PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(PhosphorDesktopLaunch PUBLIC cxx_std_23)
target_link_libraries(PhosphorDesktopLaunch PUBLIC Qt6::Core PRIVATE Qt6::DBus)

set_target_properties(PhosphorDesktopLaunch PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    UNITY_BUILD OFF
)

# The tests of the reader and of the start are in the libraries that use them.
# The same condition adds the tests there, also when one of the libraries is
# configured on its own.
if(PHOSPHOR_SHELL_LIBS_TESTS OR CMAKE_PROJECT_NAME STREQUAL "PhosphorShellLauncher"
   OR CMAKE_PROJECT_NAME STREQUAL "PhosphorServiceFiles")
    add_subdirectory(tests)
endif()
