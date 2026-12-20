# The mobile bridge (Android wallet design, section 1): rupx-cli's commands and JSON, in-process.
add_library(rupx-mobile STATIC rupx_mobile.c)
target_include_directories(rupx-mobile PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rupx-mobile PUBLIC rupx-cli-lib rupxd-lib PRIVATE rupx_warnings)

# The Android app's native library, librupx.so (android/ builds this target through the NDK).
if(ANDROID)
  add_library(rupx SHARED rupx_jni.c)
  target_include_directories(rupx PRIVATE ${CMAKE_SOURCE_DIR}/vendor/qrencode ${CMAKE_SOURCE_DIR}/vendor/randomx/src)
  target_link_libraries(rupx PRIVATE rupx-mobile qrencode log rupx_warnings)
  # Keep the static libraries' symbols inside librupx.so. Exported, the RandomX arm64 JIT
  # template's branch to randomx_program_aarch64_main_loop goes through the PLT, and the copied
  # code then jumps out of its buffer (the in-app crash of 2026-12-16). The check enforces it.
  target_link_options(rupx PRIVATE -Wl,--exclude-libs,ALL)
  if(ANDROID_ABI STREQUAL "arm64-v8a")
  add_custom_command(TARGET rupx POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DOBJDUMP=${CMAKE_OBJDUMP} -DNM=${CMAKE_NM} -DLIB=$<TARGET_FILE:rupx>
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_jit_template.cmake
    VERBATIM)
  endif()
  set_target_properties(rupx PROPERTIES LINKER_LANGUAGE CXX)
endif()

# The desktop wallet's native library (android/desktop loads it into a JVM): the same JNI as the
# phone, built for this computer. Off by default so the normal build needs no JDK.
option(RUPX_DESKTOP_JNI "Build librupx with JNI for the desktop wallet" OFF)
if(RUPX_DESKTOP_JNI AND NOT ANDROID)
  find_package(JNI REQUIRED)
  add_library(rupx SHARED rupx_jni.c)
  target_include_directories(rupx PRIVATE ${JNI_INCLUDE_DIRS} ${CMAKE_SOURCE_DIR}/vendor/qrencode ${CMAKE_SOURCE_DIR}/vendor/randomx/src)
  target_link_libraries(rupx PRIVATE rupx-mobile qrencode rupx_warnings)
  set_target_properties(rupx PROPERTIES LINKER_LANGUAGE CXX)
  # Installed, librupx sits next to libqrencode in the app's resources folder (android/desktop).
  if(APPLE)
    set_target_properties(rupx PROPERTIES BUILD_RPATH "@loader_path")
  elseif(WIN32)
    set_target_properties(rupx PROPERTIES PREFIX "") # rupx.dll, the name System.loadLibrary("rupx") looks for
  else()
    set_target_properties(rupx PROPERTIES BUILD_RPATH "$ORIGIN")
  endif()
endif()
