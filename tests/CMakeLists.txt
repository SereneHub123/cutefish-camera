# SPDX-FileCopyrightText: 2027 SereneHub123
# SPDX-License-Identifier: BSD-3-Clause

add_executable(camera-tests
    test_main.cpp
)

target_include_directories(camera-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
    ${CMAKE_CURRENT_SOURCE_DIR}/../third_party
)

target_link_libraries(camera-tests PRIVATE
    camera-core
    Cutefish::Toolkit
    Threads::Threads
)

add_test(NAME camera-tests COMMAND camera-tests)
set_tests_properties(camera-tests PROPERTIES
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 60
)

add_executable(camera-ui-tests
    test_ui.cpp
)

target_include_directories(camera-ui-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
)

target_link_libraries(camera-ui-tests PRIVATE
    camera-ui
    Cutefish::Toolkit
    Threads::Threads
)

add_test(NAME camera-ui-tests COMMAND camera-ui-tests)
set_tests_properties(camera-ui-tests PROPERTIES
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 90
)
