# libqrencode is LGPL-2.1: built as a shared library so users can relink it (vendor/VENDOR.md).
set(CMAKE_POLICY_VERSION_MINIMUM 3.5) # its CMakeLists predates CMake 4's minimum
set(BUILD_SHARED_LIBS ON)
set(WITH_TOOLS OFF CACHE BOOL "" FORCE)
set(WITHOUT_PNG ON CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_SOURCE_DIR}/vendor/qrencode ${CMAKE_BINARY_DIR}/vendor/qrencode EXCLUDE_FROM_ALL)
target_compile_options(qrencode PRIVATE -w)
set(BUILD_SHARED_LIBS OFF)

add_library(rupx-transport STATIC envelope.c tcp.c offline.c qr.c file.c)
target_include_directories(rupx-transport PUBLIC include PRIVATE ${CMAKE_SOURCE_DIR}/vendor/qrencode)
target_link_libraries(rupx-transport PUBLIC rupx-crypto qrencode PRIVATE rupx_warnings)
