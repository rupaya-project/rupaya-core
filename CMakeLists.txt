cmake_minimum_required(VERSION 3.16)
project(rupaya VERSION 0.2.0 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# RUPX_MCU: build only rupx-crypto, rupx-vm and rupx-core, freestanding (no RandomX, no I/O).
option(RUPX_MCU "Microcontroller build: crypto/VM/core only" OFF)
option(RUPX_FUZZ "Build libFuzzer harnesses (clang only)" OFF)
if(NOT RUPX_MCU)
  enable_language(CXX) # RandomX (vendored, node-only) is C++; our own code stays C99
endif()
# The desktop wallet's librupx.so links the static libraries: Linux needs them built with -fPIC.
if(RUPX_DESKTOP_JNI)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()
# glibc hides POSIX and BSD calls (fdopen, strdup, nanosleep, explicit_bzero ...) under -std=c99.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_compile_definitions(_DEFAULT_SOURCE)
endif()
# Windows (MinGW-w64, for the desktop wallet's librupx): Windows 10 APIs (AF_UNIX, WSAPoll), 64-bit
# file offsets, C99 printf, and no MinGW runtime DLLs to ship. The OS differences live in
# lib/rupx-transport/include/rupx/os.h.
if(WIN32)
  add_compile_definitions(_WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX _FILE_OFFSET_BITS=64 __USE_MINGW_ANSI_STDIO=1)
  string(APPEND CMAKE_SHARED_LINKER_FLAGS " -static -static-libgcc -static-libstdc++")
  string(APPEND CMAKE_EXE_LINKER_FLAGS " -static -static-libgcc -static-libstdc++")
endif()

# Reproducible builds (FR-031): no build machine's paths in the binaries (assert messages, debug
# info), so the same source gives the same bytes wherever it is built.
add_compile_options(-ffile-prefix-map=${CMAKE_SOURCE_DIR}=. -ffile-prefix-map=${CMAKE_BINARY_DIR}=build)

# Warnings apply to our code only, never to vendored sources.
add_library(rupx_warnings INTERFACE)
if(WIN32)
  # Windows is built by the release workflow only; the POSIX builds and their tests are the gate.
  target_compile_options(rupx_warnings INTERFACE -Wall -Wextra)
else()
  target_compile_options(rupx_warnings INTERFACE -Wall -Wextra -Werror -pedantic)
endif()

set(RUPX_LIBS rupx-crypto rupx-vm rupx-core)
if(NOT RUPX_MCU)
  list(APPEND RUPX_LIBS rupx-transport)
endif()

# Units are added as their CMakeLists.txt land (Phase 2 onwards).
foreach(unit IN LISTS RUPX_LIBS)
  if(EXISTS ${CMAKE_SOURCE_DIR}/lib/${unit}/CMakeLists.txt)
    add_subdirectory(lib/${unit})
  endif()
endforeach()

if(NOT RUPX_MCU)
  foreach(exe rupxd rupx-cli rupx-mobile)
    if(EXISTS ${CMAKE_SOURCE_DIR}/src/${exe}/CMakeLists.txt)
      add_subdirectory(src/${exe})
    endif()
  endforeach()
  if(NOT WIN32) # Windows builds the desktop wallet's library only (and rupxd, rupx-cli)
    add_subdirectory(contrib/genesis)
    add_subdirectory(contrib/release)
    enable_testing()
    add_subdirectory(tests)
  endif()
else()
  add_subdirectory(tests/mcu) # the bare-metal vector harness (T106)
endif()
