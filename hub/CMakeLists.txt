# MIL Hub: nova interface (borealis) do Gerenciador M.I.L.
#   PC:     cmake -S hub -B build-hub -DPLATFORM_DESKTOP=ON && cmake --build build-hub
#   Switch: cmake -S hub -B build-hub-nx -DPLATFORM_SWITCH=ON && cmake --build build-hub-nx --target mil_hub.nro
cmake_minimum_required(VERSION 3.15)

set(BOREALIS_LIBRARY ${CMAKE_CURRENT_SOURCE_DIR}/lib/borealis/library)
include(${BOREALIS_LIBRARY}/cmake/commonOption.cmake)
option(USE_SHARED_LIB "Whether to use shared libs provided by system" OFF)
cmake_dependent_option(USE_SYSTEM_FMT "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TINYXML2 "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TWEENY "" OFF "NOT USE_SHARED_LIB" ON)
include(${BOREALIS_LIBRARY}/cmake/toolchain.cmake)

project(mil_hub)
set(VERSION_MAJOR "2")
set(VERSION_MINOR "0")
set(VERSION_ALTER "0")
set(VERSION_BUILD "0")
set(PACKAGE_NAME "uk.morenogroup.milhub")
set(PROJECT_AUTHOR "MIL")
set(PROJECT_ICON ${CMAKE_CURRENT_SOURCE_DIR}/resources/img/icon.jpg)
set(PROJECT_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/resources)

if (USE_LIBROMFS)
    add_libromfs(${PROJECT_NAME} ${PROJECT_RESOURCES})
endif ()

if (PLATFORM_SWITCH)
    # O toolchain do borealis sobrescreve CMAKE_C_FLAGS e perde as flags padrão do
    # devkitPro. Sem -mtp=soft, variáveis thread_local leem TPIDR_EL0 direto, que a
    # libnx não mantém por thread: data abort (2168-0002) nas threads de rede.
    add_compile_options(-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE)
endif ()

# Correções locais no borealis (submódulo de terceiros): aplicadas uma vez, na configuração.
file(GLOB HUB_BOREALIS_PATCHES ${CMAKE_CURRENT_SOURCE_DIR}/patches/*.patch)
foreach (patch ${HUB_BOREALIS_PATCHES})
    execute_process(COMMAND git -C ${CMAKE_CURRENT_SOURCE_DIR}/lib/borealis apply --reverse --check ${patch}
        RESULT_VARIABLE already_applied OUTPUT_QUIET ERROR_QUIET)
    if (NOT already_applied EQUAL 0)
        execute_process(COMMAND git -C ${CMAKE_CURRENT_SOURCE_DIR}/lib/borealis apply ${patch} RESULT_VARIABLE patch_result)
        if (NOT patch_result EQUAL 0)
            message(FATAL_ERROR "Falha ao aplicar ${patch} no borealis")
        endif ()
        message(STATUS "borealis: aplicado ${patch}")
    endif ()
endforeach ()

add_subdirectory(${BOREALIS_LIBRARY} borealis)

set(MIL_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
# ID próprio do MIL Hub ("MILH" no meio). Aparece no Eden/Ryujinx e separa saves/cache de outros homebrews.
set(MIL_HUB_TITLE_ID 01004D494C480000)
if (PLATFORM_SWITCH)
    set(MIL_HUB_DEFAULT_FORWARDER_BACKEND "ncm")
elseif (PLATFORM_DESKTOP)
    set(MIL_HUB_DEFAULT_FORWARDER_BACKEND "fake")
else ()
    set(MIL_HUB_DEFAULT_FORWARDER_BACKEND "none")
endif ()
set(MIL_HUB_FORWARDER_BACKEND "${MIL_HUB_DEFAULT_FORWARDER_BACKEND}" CACHE STRING
    "Backend do instalador embutido do atalho (ncm, fake ou none)")

file(GLOB_RECURSE HUB_SRC ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
list(FILTER HUB_SRC EXCLUDE REGEX "forwarder_backend_.*\\.cpp$")
if (MIL_HUB_FORWARDER_BACKEND AND NOT MIL_HUB_FORWARDER_BACKEND STREQUAL "none")
    set(HUB_FORWARDER_BACKEND_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/app/forwarder_backend_${MIL_HUB_FORWARDER_BACKEND}.cpp")
    if (NOT EXISTS "${HUB_FORWARDER_BACKEND_SRC}")
        message(FATAL_ERROR "Backend de forwarder desconhecido: ${MIL_HUB_FORWARDER_BACKEND}")
    endif ()
    list(APPEND HUB_SRC "${HUB_FORWARDER_BACKEND_SRC}")
    add_definitions(-DMIL_HUB_HAS_FORWARDER_BACKEND=1)
endif ()
set(MIL_CORE_SRC
    ${MIL_ROOT}/src/catalog.cpp
    ${MIL_ROOT}/src/cheats.cpp
    ${MIL_ROOT}/src/savegames.cpp
    ${MIL_ROOT}/src/config.cpp
    ${MIL_ROOT}/src/http.cpp
    ${MIL_ROOT}/src/installer.cpp
    ${MIL_ROOT}/src/core/compatibility.cpp
    ${MIL_ROOT}/src/core/delivery_urls.cpp
    ${MIL_ROOT}/src/core/encoding.cpp
)

set(MAIN_SRC ${HUB_SRC} ${MIL_CORE_SRC})
set(HUB_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/src ${MIL_ROOT}/include ${MIL_ROOT}/external/picojson
    ${BOREALIS_LIBRARY}/include/borealis/extern/nanovg)

if (PLATFORM_SWITCH)
    list(APPEND MAIN_SRC
        ${MIL_ROOT}/src/platform_switch.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/switch_init.c
        ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/ns_app_record.c)
    list(APPEND APP_PLATFORM_LIB curl archive bz2 lz4 lzma zstd mbedtls mbedcrypto mbedx509 z)
elseif (PLATFORM_DESKTOP)
    # No PC o código do app usa o mesmo shim da libnx do simulador (tests/sim).
    list(APPEND MAIN_SRC ${MIL_ROOT}/tests/sim/platform_host.cpp ${MIL_ROOT}/tests/sim/switch_shim.cpp)
    list(APPEND HUB_INCLUDES ${MIL_ROOT}/tests/sim/include)
    find_package(CURL REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBARCHIVE REQUIRED libarchive)
    find_library(MBEDCRYPTO_LIB mbedcrypto REQUIRED)
    list(APPEND HUB_INCLUDES ${LIBARCHIVE_INCLUDE_DIRS})
    list(APPEND APP_PLATFORM_LIB CURL::libcurl ${LIBARCHIVE_LIBRARIES} ${MBEDCRYPTO_LIB})
    add_definitions(-DMIL_SIM=1 -DMIL_SHIM_NO_SCREENSHOTS=1)
endif ()

find_package(Threads REQUIRED)
list(APPEND APP_PLATFORM_LIB ${CMAKE_THREAD_LIBS_INIT})
list(APPEND APP_PLATFORM_INCLUDE ${HUB_INCLUDES})

program_target(${PROJECT_NAME} "${MAIN_SRC}")
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD 17)
target_include_directories(${PROJECT_NAME} PRIVATE ${HUB_INCLUDES})
target_compile_options(${PROJECT_NAME} PRIVATE -ffunction-sections -fdata-sections ${APP_PLATFORM_OPTION})
target_link_libraries(${PROJECT_NAME} PRIVATE borealis ${APP_PLATFORM_LIB})

# Identidade do build (mostrada em "Sobre" e usada pela atualização automática).
# No CI: -DMIL_HUB_BUILD=<número da execução> -DMIL_HUB_COMMIT=<hash curto>.
set(MIL_HUB_BUILD "0" CACHE STRING "Número do build (0 = local)")
set(MIL_HUB_COMMIT "local" CACHE STRING "Commit do build")
target_compile_definitions(${PROJECT_NAME} PRIVATE
    MIL_HUB_DATA=1
    MIL_HUB_BUILD=${MIL_HUB_BUILD}
    MIL_HUB_COMMIT="${MIL_HUB_COMMIT}"
    MIL_HUB_VERSION="${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_ALTER}")

if (PLATFORM_DESKTOP)
    add_custom_target(${PROJECT_NAME}.data
        COMMAND "${CMAKE_COMMAND}" -E copy_directory ${PROJECT_RESOURCES} ${CMAKE_CURRENT_BINARY_DIR}/resources)
    if (NOT USE_LIBROMFS)
        add_dependencies(${PROJECT_NAME} ${PROJECT_NAME}.data)
    endif ()
elseif (PLATFORM_SWITCH)
    if (USE_DEKO3D)
        gen_dksh("${PROJECT_RESOURCES}/shaders")
    endif ()
    # O romfs leva também as fontes e a lista de CAs (romfs:/certs/cacert.pem).
    add_custom_target(${PROJECT_NAME}.nro DEPENDS ${PROJECT_NAME}
        COMMAND ${NX_NACPTOOL_EXE} --create "MIL Hub" "${PROJECT_AUTHOR}" "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_ALTER}" ${PROJECT_NAME}.nacp --titleid=${MIL_HUB_TITLE_ID}
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_RESOURCES} ${CMAKE_BINARY_DIR}/resources
        COMMAND ${NX_ELF2NRO_EXE} ${PROJECT_NAME}.elf ${PROJECT_NAME}.nro --icon=${PROJECT_ICON} --nacp=${PROJECT_NAME}.nacp --romfsdir=${CMAKE_BINARY_DIR}/resources
        VERBATIM)
endif ()
