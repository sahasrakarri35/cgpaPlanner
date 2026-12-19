cmake_minimum_required(VERSION 3.25)
project(cgpa_planner LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(cgpa_warnings INTERFACE)
if(MSVC)
    target_compile_options(cgpa_warnings INTERFACE /W4 /WX /permissive- /utf-8 /external:anglebrackets /external:W0)
else()
    target_compile_options(cgpa_warnings INTERFACE -Wall -Wextra -Wpedantic -Werror)
endif()

add_library(cgpa_core STATIC
    src/scale.cpp
    src/model.cpp
    src/gpa.cpp
    src/solver.cpp
)
target_include_directories(cgpa_core PUBLIC include)
target_link_libraries(cgpa_core PRIVATE cgpa_warnings)

find_package(nlohmann_json CONFIG REQUIRED)
add_library(cgpa_io STATIC src/json_io.cpp)
target_link_libraries(cgpa_io PUBLIC cgpa_core nlohmann_json::nlohmann_json PRIVATE cgpa_warnings)

find_package(CLI11 CONFIG REQUIRED)
add_library(cgpa_cli STATIC src/cli.cpp)
target_link_libraries(cgpa_cli PUBLIC cgpa_io PRIVATE CLI11::CLI11 cgpa_warnings)

add_executable(cgpa apps/cgpa/main.cpp)
target_link_libraries(cgpa PRIVATE cgpa_cli cgpa_warnings)

enable_testing()
find_package(GTest CONFIG REQUIRED)
add_executable(cgpa_tests
    tests/scale_test.cpp
    tests/model_test.cpp
    tests/gpa_test.cpp
    tests/solver_test.cpp
    tests/solver_dp_test.cpp
    tests/json_io_test.cpp
    tests/cli_test.cpp
    tests/cli_new_test.cpp
)
target_link_libraries(cgpa_tests PRIVATE cgpa_cli cgpa_warnings GTest::gtest_main)
target_compile_definitions(cgpa_tests PRIVATE CGPA_EXAMPLES_DIR="${CMAKE_SOURCE_DIR}/examples")
include(GoogleTest)
gtest_discover_tests(cgpa_tests DISCOVERY_MODE PRE_TEST)

add_test(NAME cgpa_smoke COMMAND cgpa report ${CMAKE_SOURCE_DIR}/examples/sample_transcript.json)
set_tests_properties(cgpa_smoke PROPERTIES PASS_REGULAR_EXPRESSION "CGPA: 7.25")

# The web page has its own JavaScript calculator; check it against this program when Node is available.
find_program(NODE_EXECUTABLE node)
if(NODE_EXECUTABLE)
    add_test(NAME web_parity
             COMMAND ${NODE_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/web/parity_test.js $<TARGET_FILE:cgpa>)
endif()
