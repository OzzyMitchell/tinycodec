cmake_minimum_required(VERSION 3.20)
project(tinycodec LANGUAGES C CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "The Windows CLI and benchmark use clang-cl.")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(PNG REQUIRED)

set(deps "${CMAKE_CURRENT_BINARY_DIR}/deps")
function(tcom_dependency path url hash)
    set(file "${deps}/${path}")
    if(NOT EXISTS "${file}")
        get_filename_component(directory "${file}" DIRECTORY)
        file(MAKE_DIRECTORY "${directory}")
        file(DOWNLOAD "${url}" "${file}.part" EXPECTED_HASH "SHA256=${hash}" TLS_VERIFY ON TIMEOUT 30)
        file(RENAME "${file}.part" "${file}")
    endif()
    file(SHA256 "${file}" actual_hash)
    if(NOT actual_hash STREQUAL hash)
        message(FATAL_ERROR "Dependency checksum mismatch for ${file}")
    endif()
endfunction()

tcom_dependency(qoi/qoi.h
    "https://raw.githubusercontent.com/phoboslab/qoi/ffb2d2cb74a1de60819b21b939f7209aa53e91c1/qoi.h"
    7de6fca1a285b1c20d38f2723dec8b774eb9f144edb9710800a95feeea09375a)
tcom_dependency(stb/stb_image.h
    "https://raw.githubusercontent.com/nothings/stb/31c1ad37456438565541f4919958214b6e762fb4/stb_image.h"
    594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3)

add_library(tcom_codec STATIC tcom.c)
target_include_directories(tcom_codec PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(tcom_codec PRIVATE /clang:-fno-vectorize /clang:-fno-slp-vectorize /clang:-fno-builtin)

add_executable(tcom tcom_dependency.c)
target_include_directories(tcom SYSTEM PRIVATE "${deps}")
target_compile_definitions(tcom PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(tcom PRIVATE tcom_codec PNG::PNG)

option(TCOM_BUILD_BENCHMARK "Build the six-codec benchmark" OFF)
set(TCOM_ZING_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "Path to the stock Zing checkout")
if(TCOM_BUILD_BENCHMARK)
    tcom_dependency(qoir/qoir.h
        "https://raw.githubusercontent.com/nigeltao/qoir/ce7b583beb123d897c4f20e436a2cb9d6d40e477/src/qoir.h"
        a6d2a742484a1071cbccf02940454483671a175a0cb40c3cde24628a628df195)
    set(fpng_base "https://raw.githubusercontent.com/richgel999/fpng/925796543b9d26b8edfcdcecd94c1dac280f29fc/src")
    tcom_dependency(fpng/fpng.h "${fpng_base}/fpng.h"
        604c7e3757dba53b32f7e2523927c7e02ad90939d631a76f94f0690efa2c1fc9)
    tcom_dependency(fpng/fpng.cpp "${fpng_base}/fpng.cpp"
        b2b953f53f4b472b427bfb04a0ee1839ba66e8f32a02580e7a09d31313edd975)

    add_subdirectory("${TCOM_ZING_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/zing" EXCLUDE_FROM_ALL)
    set_property(TARGET zing libzstd_static PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)

    add_executable(tcom-benchmark benchmarks/benchmark.cpp benchmarks/adapters.c "${deps}/fpng/fpng.cpp")
    target_include_directories(tcom-benchmark SYSTEM PRIVATE "${deps}")
    target_compile_definitions(tcom-benchmark PRIVATE _CRT_SECURE_NO_WARNINGS)
    set_source_files_properties("${deps}/fpng/fpng.cpp" PROPERTIES
        COMPILE_OPTIONS "/clang:-msse4.1;/clang:-mpclmul;/clang:-fno-strict-aliasing")
    target_link_libraries(tcom-benchmark PRIVATE tcom_codec PNG::PNG zing::zing)
endif()
