# The mobile bridge (Android wallet design, section 1): rupx-cli's commands and JSON, in-process.
add_library(rupx-mobile STATIC rupx_mobile.c)
target_include_directories(rupx-mobile PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rupx-mobile PUBLIC rupx-cli-lib rupxd-lib PRIVATE rupx_warnings)

# The Android app's native library, librupx.so (android/ builds this target through the NDK).
if(ANDROID)
  add_library(rupx SHARED rupx_jni.c)
  target_include_directories(rupx PRIVATE ${CMAKE_SOURCE_DIR}/vendor/qrencode ${CMAKE_SOURCE_DIR}/vendor/randomx/src)
  target_link_libraries(rupx PRIVATE rupx-mobile qrencode log rupx_warnings)
  # The RandomX arm64 JIT jumps outside its code buffer inside the app process (Pixel 6,
  # Android 17), so the app uses the interpreter: same hashes, slower. See rupx_jni.c.
  target_link_options(rupx PRIVATE -Wl,--wrap=randomx_get_flags)
  set_target_properties(rupx PROPERTIES LINKER_LANGUAGE CXX)
endif()
