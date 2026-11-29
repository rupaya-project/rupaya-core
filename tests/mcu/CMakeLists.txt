# Bare-metal vector harness (T106, T110): one image per target, all of the device core and the
# published vectors, linked -nostdlib with libc_min.c only. Run with tests/mcu/run_qemu.sh.
include(${CMAKE_CURRENT_SOURCE_DIR}/vectors.cmake)
set(common main.c checks.c libc_min.c ${RUPX_MCU_VECTORS_C})

if(RUPX_MCU_ARCH STREQUAL "arm")
  set(arch_src arm/start.c)
  if(RUPX_MCU_CPU STREQUAL "cortex-m0plus")
    set(images rp2040 stm32f405) # RP2040 layout, plus the same v6-M code on the QEMU board
  else()
    set(images stm32f405)
  endif()
elseif(RUPX_MCU_ARCH STREQUAL "riscv")
  enable_language(ASM)
  set(arch_src riscv/start.S riscv/sh.c)
  set(images virt)
elseif(RUPX_MCU_ARCH STREQUAL "xtensa")
  enable_language(ASM)
  set(arch_src xtensa/start.S xtensa/sh.c)
  set(images ${RUPX_XTENSA_CHIP})
else()
  message(FATAL_ERROR "RUPX_MCU needs a toolchain file from cmake/ (it sets RUPX_MCU_ARCH)")
endif()

foreach(img IN LISTS images)
  set(t rupx-mcu-${img})
  add_executable(${t} ${common} ${arch_src})
  set_target_properties(${t} PROPERTIES SUFFIX ".elf")
  target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${t} PRIVATE rupx-core rupx-vm rupx-crypto secp256k1 rupx_warnings gcc)
  if(RUPX_MCU_ARCH STREQUAL "riscv")
    target_link_options(${t} PRIVATE -Wl,--no-warn-rwx-segments) # one RAM region on QEMU virt
  endif()
  target_link_options(${t} PRIVATE -T${CMAKE_CURRENT_SOURCE_DIR}/${RUPX_MCU_ARCH}/${img}.ld
                      -L${CMAKE_CURRENT_SOURCE_DIR}/${RUPX_MCU_ARCH} -Wl,-Map=${t}.map)
endforeach()
