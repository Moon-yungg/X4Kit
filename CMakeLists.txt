cmake_minimum_required(VERSION 3.26)
project(X4Kit VERSION 0.9.38 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

option(X4K_BUILD_TESTS "Build the unit tests" ON)
option(X4K_BUILD_EDITOR "Build the editor (host/ + frontend/)" ON)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    set(X4K_WARNINGS /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
else()
    set(X4K_WARNINGS -Wall -Wextra -Wno-missing-field-initializers -Wno-parentheses)
    # the loops here are written for C++23, where `for (auto& x : f().rows)` keeps what f() gave until the loop ends
    # (P2718): an older compiler would build them without a word and read freed memory. MSVC 19.51 keeps it only when the last call gives a
    # reference; `for (auto n : parse_xml(t)->document_element().children())` reads a document that is gone: name the document first
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS "-std=c++23")
    check_cxx_source_compiles("#if __cpp_range_based_for < 202211L\n#error\n#endif\nint main() {}" X4K_HAS_P2718)
    if(NOT X4K_HAS_P2718)
        message(FATAL_ERROR "this compiler is too old for X4Kit: GCC 15 or Clang 19 is needed")
    endif()
endif()

# The standard headers nearly every file reads are compiled once per target (a fifth to a third off each file). Only with MSVC: the
# Linux build goes without, so that a file which forgets an #include is still found
function(x4k_common_headers target)
    if(MSVC)
        set(headers <algorithm> <array> <charconv> <cmath> <cstdint> <filesystem> <format> <fstream> <functional> <map> <memory> <mutex>
            <optional> <set> <span> <sstream> <string> <string_view> <unordered_map> <vector> <pugixml.hpp> ${ARGN})
        list(TRANSFORM headers PREPEND "$<$<COMPILE_LANGUAGE:CXX>:" )
        list(TRANSFORM headers REPLACE ">$" "$<ANGLE-R>>")
        target_precompile_headers(${target} PRIVATE ${headers})
    endif()
endfunction()

if(NOT WIN32)  # (newer than what the systems X4Kit runs on have)
    add_link_options(-static-libstdc++ -static-libgcc)
endif()

if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/pugixml/src/pugixml.cpp)
    message(FATAL_ERROR "third_party/pugixml is missing: run python scripts/setup_deps.py")
endif()
# pugixml: DOM + XPath 1.0, the engine under X4's diff patches (sel / if are XPath)
add_library(pugixml STATIC third_party/pugixml/src/pugixml.cpp)
target_include_directories(pugixml PUBLIC third_party/pugixml/src)
if(MSVC)
    target_compile_options(pugixml PRIVATE /utf-8 /EHsc)
endif()

if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/zlib/inflate.c)
    message(FATAL_ERROR "third_party/zlib is missing: run python scripts/setup_deps.py")
endif()
# zlib without its gz file layer: inflate for *.xmf buffers and .gz textures, deflate for the PNGs X4Kit writes
add_library(zlib STATIC
    third_party/zlib/adler32.c
    third_party/zlib/compress.c
    third_party/zlib/crc32.c
    third_party/zlib/deflate.c
    third_party/zlib/inffast.c
    third_party/zlib/inflate.c
    third_party/zlib/inftrees.c
    third_party/zlib/trees.c
    third_party/zlib/zutil.c
)
target_include_directories(zlib PUBLIC third_party/zlib)

if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/bcdec/bcdec.h)
    message(FATAL_ERROR "third_party/bcdec is missing: run python scripts/setup_deps.py")
endif()
if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/stb/stb_dxt.h OR NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/json/single_include/nlohmann/json.hpp)
    message(FATAL_ERROR "third_party/stb or third_party/json is missing: run python scripts/setup_deps.py")
endif()
if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/src/simplifier.cpp)
    message(FATAL_ERROR "third_party/meshoptimizer is missing: run python scripts/setup_deps.py")
endif()
# meshoptimizer: only the simplifier
add_library(meshoptimizer STATIC third_party/meshoptimizer/src/simplifier.cpp third_party/meshoptimizer/src/allocator.cpp)
target_include_directories(meshoptimizer PUBLIC third_party/meshoptimizer/src)

if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/ufbx/ufbx.c OR NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/jolt/Jolt/Jolt.h)
    message(FATAL_ERROR "third_party/ufbx or third_party/jolt is missing: run python scripts/setup_deps.py")
endif()
if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/libogg/src/framing.c OR NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/libvorbis/lib/vorbisenc.c)
    message(FATAL_ERROR "third_party/libogg or third_party/libvorbis is missing: run python scripts/setup_deps.py")
endif()
# Ogg Vorbis, reading and writing (core/src/sound_file.cpp)
set(X4K_VORBIS third_party/libvorbis/lib)
set(X4K_OGG third_party/libogg)
add_library(vorbis STATIC core/src/vorbis_check.c ${X4K_OGG}/src/bitwise.c ${X4K_OGG}/src/framing.c)
foreach(part analysis bitrate block codebook envelope floor0 floor1 info lookup lpc lsp mapping0 mdct psy registry res0 sharedbook smallft synthesis vorbisenc
        vorbisfile window)
    target_sources(vorbis PRIVATE ${X4K_VORBIS}/${part}.c)
endforeach()
target_include_directories(vorbis SYSTEM PUBLIC third_party/libvorbis/include ${X4K_OGG}/include)
target_include_directories(vorbis PRIVATE ${X4K_VORBIS})
if(MSVC)
    target_compile_options(vorbis PRIVATE /W0)
else()
    # (config_types.h is what libogg's own build makes; Windows and macOS need none)
    target_include_directories(vorbis SYSTEM PUBLIC ${CMAKE_BINARY_DIR}/ogg_config)
    file(WRITE ${CMAKE_BINARY_DIR}/ogg_config/ogg/config_types.h
        "#pragma once\n#include <stdint.h>\ntypedef int16_t ogg_int16_t;\ntypedef uint16_t ogg_uint16_t;\ntypedef int32_t ogg_int32_t;\ntypedef uint32_t ogg_uint32_t;\ntypedef int64_t ogg_int64_t;\ntypedef uint64_t ogg_uint64_t;\n")
    target_compile_options(vorbis PRIVATE -w)
endif()

add_library(ufbx STATIC third_party/ufbx/ufbx.c)
target_include_directories(ufbx PUBLIC third_party/ufbx)
# Jolt: only what builds and writes collision shapes; std::vector, since its 64-bit sizes are what the game's files hold.
# The game was built with fast floating point: with it the hulls' volumes agree to the last bit as well
set(X4K_JOLT ${CMAKE_SOURCE_DIR}/third_party/jolt/Jolt)
file(GLOB X4K_JOLT_SOURCES ${X4K_JOLT}/AABBTree/*.cpp ${X4K_JOLT}/Geometry/*.cpp ${X4K_JOLT}/TriangleSplitter/*.cpp
    ${X4K_JOLT}/Physics/Collision/*.cpp ${X4K_JOLT}/Physics/Collision/Shape/*.cpp ${X4K_JOLT}/ObjectStream/*.cpp)
add_library(jolt STATIC ${X4K_JOLT_SOURCES} ${X4K_JOLT}/Core/Color.cpp ${X4K_JOLT}/Core/Factory.cpp ${X4K_JOLT}/Core/IssueReporting.cpp
    ${X4K_JOLT}/Core/Memory.cpp ${X4K_JOLT}/Core/RTTI.cpp ${X4K_JOLT}/Core/StringTools.cpp ${X4K_JOLT}/Physics/Body/MassProperties.cpp)
target_include_directories(jolt SYSTEM PUBLIC third_party/jolt)
target_compile_definitions(jolt PUBLIC JPH_USE_STD_VECTOR)
if(MSVC)
    target_compile_options(jolt PRIVATE /EHsc /fp:fast)
else()
    target_compile_options(jolt PRIVATE -ffast-math -w)
endif()

add_subdirectory(core)
if(X4K_BUILD_EDITOR)
    add_subdirectory(host)  # first: x4kit-cli's MCP server stands on its x4_backend
endif()
add_subdirectory(apps/x4kit)

if(X4K_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
