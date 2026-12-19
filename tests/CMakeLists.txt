# Testes que rodam no PC (sem devkitPro): parsers de catálogo, cheats e saves.
#   cmake -S tests -B build-host && cmake --build build-host && ctest --test-dir build-host --output-on-failure
cmake_minimum_required(VERSION 3.20)
project(mil_manager_host_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(MIL_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_library(mil_core STATIC
    ${MIL_ROOT}/src/catalog.cpp
    ${MIL_ROOT}/src/cheats.cpp
    ${MIL_ROOT}/src/savegames.cpp
)
target_include_directories(mil_core PUBLIC ${MIL_ROOT}/include ${MIL_ROOT}/external/picojson)

add_executable(core_tests core_tests.cpp)
target_link_libraries(core_tests PRIVATE mil_core)
target_compile_definitions(core_tests PRIVATE MIL_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

add_executable(parse_benchmark parse_benchmark.cpp)
target_link_libraries(parse_benchmark PRIVATE mil_core)

enable_testing()
add_test(NAME core_tests COMMAND core_tests)
