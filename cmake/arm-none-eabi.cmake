# Bare-metal ARM toolchain for the RUPX_MCU build (crypto/VM/core only).
# Select the core with -DRUPX_MCU_CPU=cortex-m4 (default, e.g. STM32F4) or cortex-m0plus (RP2040).
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_AR arm-none-eabi-ar)
set(CMAKE_RANLIB arm-none-eabi-ranlib)
set(RUPX_MCU_ARCH arm)
# No OS to link test programs against during compiler checks.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(RUPX_MCU_CPU "cortex-m4" CACHE STRING "Target core: cortex-m4 or cortex-m0plus")
if(RUPX_MCU_CPU STREQUAL "cortex-m4")
  set(_rupx_cpu_flags "-mcpu=cortex-m4 -mthumb -mfloat-abi=soft")
elseif(RUPX_MCU_CPU STREQUAL "cortex-m0plus")
  set(_rupx_cpu_flags "-mcpu=cortex-m0plus -mthumb")
else()
  message(FATAL_ERROR "Unsupported RUPX_MCU_CPU: ${RUPX_MCU_CPU}")
endif()

set(CMAKE_C_FLAGS_INIT "${_rupx_cpu_flags} -ffreestanding -isystem ${CMAKE_CURRENT_LIST_DIR}/mcu-libc -ffunction-sections -fdata-sections")
# -nostdlib: the image brings its own five string functions (tests/mcu/libc_min.c), nothing else.
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_rupx_cpu_flags} -nostdlib -Wl,--gc-sections")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
