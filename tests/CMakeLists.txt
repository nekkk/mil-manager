# Testes que rodam no PC (sem devkitPro): parsers de catálogo, cheats e saves.
#   cmake -S tests -B build-host && cmake --build build-host && ctest --test-dir build-host --output-on-failure
cmake_minimum_required(VERSION 3.20)
project(mil_manager_host_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(MIL_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

find_library(MBEDCRYPTO_LIB mbedcrypto REQUIRED)

add_library(mil_core OBJECT
    ${MIL_ROOT}/src/catalog.cpp
    ${MIL_ROOT}/src/cheats.cpp
    ${MIL_ROOT}/src/savegames.cpp
    ${MIL_ROOT}/src/core/compatibility.cpp
    ${MIL_ROOT}/src/core/delivery_urls.cpp
    ${MIL_ROOT}/src/core/encoding.cpp
)
target_include_directories(mil_core PUBLIC ${MIL_ROOT}/include ${MIL_ROOT}/external/picojson)
target_link_libraries(mil_core PUBLIC ${MBEDCRYPTO_LIB})

add_executable(core_tests core_tests.cpp)
target_link_libraries(core_tests PRIVATE mil_core)
target_compile_definitions(core_tests PRIVATE MIL_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

add_executable(parse_benchmark parse_benchmark.cpp)
target_link_libraries(parse_benchmark PRIVATE mil_core)

add_executable(forwarder_tests
    forwarder_tests.cpp
    ${MIL_ROOT}/hub/src/app/diag.cpp
    ${MIL_ROOT}/hub/src/app/threads.cpp
    ${MIL_ROOT}/hub/src/app/forwarder.cpp
    ${MIL_ROOT}/hub/src/app/forwarder_backend_fake.cpp
    sim/switch_shim.cpp
)
target_include_directories(forwarder_tests PRIVATE
    ${MIL_ROOT}/hub/src
    ${MIL_ROOT}/external/picojson
    sim/include
)
target_compile_definitions(forwarder_tests PRIVATE
    MIL_SIM=1
    MIL_SHIM_NO_SCREENSHOTS=1
    MIL_FORWARDER_NO_BRLS=1
    MIL_HUB_HAS_FORWARDER_BACKEND=1
    MIL_FORWARDER_RESOURCES_DIR="${MIL_ROOT}/hub/resources/forwarder"
)
target_link_libraries(forwarder_tests PRIVATE ${MBEDCRYPTO_LIB} pthread)

enable_testing()
add_test(NAME core_tests COMMAND core_tests)
add_test(NAME forwarder_tests COMMAND forwarder_tests)

# ---- Simulador: o app real rodando no PC com um shim da libnx ----------------
option(MIL_BUILD_SIM "Compila o simulador de PC (precisa de curl, libarchive e mbedtls)" ON)
if(MIL_BUILD_SIM)
    find_package(CURL REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBARCHIVE REQUIRED libarchive)

    add_executable(mil_sim
        ${MIL_ROOT}/src/main.cpp
        ${MIL_ROOT}/src/app.cpp
        ${MIL_ROOT}/src/config.cpp
        ${MIL_ROOT}/src/graphics.cpp
        ${MIL_ROOT}/src/http.cpp
        ${MIL_ROOT}/src/installer.cpp
        sim/platform_host.cpp
        sim/switch_shim.cpp
    )
    target_include_directories(mil_sim PRIVATE
        sim/include
        ${MIL_ROOT}/external/font8x8
        ${MIL_ROOT}/external/stb
        ${LIBARCHIVE_INCLUDE_DIRS}
    )
    target_compile_definitions(mil_sim PRIVATE MIL_SIM=1)
    target_compile_options(mil_sim PRIVATE -Wno-narrowing)
    target_link_libraries(mil_sim PRIVATE mil_core CURL::libcurl ${LIBARCHIVE_LIBRARIES} ${MBEDCRYPTO_LIB} pthread)
endif()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME text_encoding COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_text_encoding.py)
endif()
