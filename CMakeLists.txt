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

enable_testing()
find_package(GTest CONFIG REQUIRED)
add_executable(cgpa_tests
    tests/scale_test.cpp
    tests/model_test.cpp
    tests/gpa_test.cpp
    tests/solver_test.cpp
    tests/solver_dp_test.cpp
)
target_link_libraries(cgpa_tests PRIVATE cgpa_core cgpa_warnings GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(cgpa_tests DISCOVERY_MODE PRE_TEST)
