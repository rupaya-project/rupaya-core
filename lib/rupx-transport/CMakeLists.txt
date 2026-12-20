# libqrencode is LGPL-2.1: built as a shared library so users can relink it (vendor/VENDOR.md).
set(CMAKE_POLICY_VERSION_MINIMUM 3.5) # its CMakeLists predates CMake 4's minimum
set(BUILD_SHARED_LIBS ON)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW) # let its option(BUILD_SHARED_LIBS) take our ON on a fresh configure (Android builds)
set(WITH_TOOLS OFF CACHE BOOL "" FORCE)
set(WITHOUT_PNG ON CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_SOURCE_DIR}/vendor/qrencode ${CMAKE_BINARY_DIR}/vendor/qrencode EXCLUDE_FROM_ALL)
target_compile_options(qrencode PRIVATE -w)
set(BUILD_SHARED_LIBS OFF)

add_library(rupx-transport STATIC envelope.c tcp.c offline.c qr.c file.c proxy.c lan.c pt.c)
# Bluetooth RFCOMM (T094) needs BlueZ headers: Linux only, and only if libbluetooth-dev is installed.
include(CheckIncludeFile)
check_include_file(bluetooth/rfcomm.h RUPX_HAVE_BLUETOOTH_H)
if(RUPX_HAVE_BLUETOOTH_H)
  target_compile_definitions(rupx-transport PRIVATE RUPX_HAVE_BLUETOOTH)
  target_link_libraries(rupx-transport PRIVATE bluetooth)
endif()
target_include_directories(rupx-transport PUBLIC include PRIVATE ${CMAKE_SOURCE_DIR}/vendor/qrencode)
target_link_libraries(rupx-transport PUBLIC rupx-crypto qrencode PRIVATE rupx_warnings)
if(WIN32)
  target_link_libraries(rupx-transport PUBLIC ws2_32 bcrypt iphlpapi) # sockets, OS randomness, default route (rupx/os.h)
endif()
