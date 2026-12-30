# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Qml Test)

if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
endif()

add_executable(test_filepickermodel test_filepickermodel.cpp)
target_compile_features(test_filepickermodel PRIVATE cxx_std_23)
target_link_libraries(test_filepickermodel
    PRIVATE
        Qt6::Core
        Qt6::Qml
        Qt6::Test
        PhosphorShellFilePicker::PhosphorShellFilePicker
)
add_test(NAME test_filepickermodel COMMAND test_filepickermodel)
set_property(TEST test_filepickermodel APPEND PROPERTY LABELS "phosphorshellfilepicker")
set_property(TEST test_filepickermodel APPEND PROPERTY ENVIRONMENT "LC_ALL=C.UTF-8")
if(COMMAND phosphor_apply_test_isolation)
    phosphor_apply_test_isolation(test_filepickermodel)
endif()
# The same in a normal locale. The order of the names must not change.
add_test(NAME test_filepickermodel_locale COMMAND test_filepickermodel)
set_property(TEST test_filepickermodel_locale APPEND PROPERTY LABELS "phosphorshellfilepicker")
set_property(TEST test_filepickermodel_locale APPEND PROPERTY ENVIRONMENT "LC_ALL=en_US.UTF-8")
if(COMMAND phosphor_apply_test_isolation)
    phosphor_apply_test_isolation(test_filepickermodel test_filepickermodel_locale)
endif()
