# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Test)

if(PHOSPHOR_LIBS_CMAKE_DIR AND EXISTS "${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake")
    include(${PHOSPHOR_LIBS_CMAKE_DIR}/PhosphorTestIsolation.cmake)
endif()

add_executable(test_namecollator test_namecollator.cpp)
target_link_libraries(test_namecollator PRIVATE PhosphorNameOrder Qt6::Core Qt6::Test)
add_test(NAME test_namecollator COMMAND test_namecollator)
set_property(TEST test_namecollator APPEND PROPERTY LABELS "phosphornameorder")
if(COMMAND phosphor_apply_test_isolation)
    phosphor_apply_test_isolation(test_namecollator)
endif()
