# Example: consume the chromium-base SDK from CMake.
#
# //base refuses to build (and its headers refuse to compile) with MSVC, so a
# Windows consumer must use clang-cl.  With the Visual Studio generator that is
# the ClangCL toolset:
#
#   python tools/make_sdk.py
#   cmake -S examples/cmake-consumer -B examples/cmake-consumer/build \
#         -G "Visual Studio 17 2022" -A x64 -T ClangCL \
#         -DCMAKE_PREFIX_PATH=<repo>/sdk
#   cmake --build examples/cmake-consumer/build --config Release
#
# tools/verify_consumers.ps1 runs this end to end.

cmake_minimum_required(VERSION 3.20)
project(chromium_base_cmake_consumer LANGUAGES CXX)

if(MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR
        "Chromium //base requires clang-cl on Windows. "
        "Re-run cmake with -T ClangCL (Visual Studio generator) or use clang-cl directly.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Finds <sdk>/lib/cmake/chromium-base/chromium-base-config.cmake, which exports
# the imported target `chromium_base` (include dirs, defines, options, the
# bundled abseil/BoringSSL/zlib/double-conversion libraries and the Windows
# system libraries).
find_package(chromium-base CONFIG REQUIRED)

add_executable(consumer main.cc)
target_link_libraries(consumer PRIVATE chromium_base)
