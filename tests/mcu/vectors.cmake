# The vector files a device runs (every transaction, sighash, script and validation vector, plus
# hashes and BIP340 verification), embedded as C by embed_vectors.py. Used by the device build and
# by the host build of the same harness.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(_vdir ${CMAKE_SOURCE_DIR}/tests/vectors)
set(RUPX_MCU_VECTOR_FILES
  ${_vdir}/hash.hex ${_vdir}/merkle_proof.hex ${_vdir}/bip340.hex ${_vdir}/slhdsa.hex ${_vdir}/tx.hex ${_vdir}/sighash.hex ${_vdir}/tx_validate.hex
  ${_vdir}/script_push.hex ${_vdir}/script_flow.hex ${_vdir}/script_stack.hex ${_vdir}/script_compare.hex
  ${_vdir}/script_arith.hex ${_vdir}/script_crypto.hex ${_vdir}/script_time.hex ${_vdir}/scripts_arrangements.hex)
set(RUPX_MCU_VECTORS_C ${CMAKE_CURRENT_BINARY_DIR}/vectors_embedded.c)
add_custom_command(OUTPUT ${RUPX_MCU_VECTORS_C}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/mcu/embed_vectors.py ${RUPX_MCU_VECTORS_C} ${RUPX_MCU_VECTOR_FILES}
  DEPENDS ${CMAKE_SOURCE_DIR}/tests/mcu/embed_vectors.py ${RUPX_MCU_VECTOR_FILES}
  COMMENT "Embedding test vectors for the device harness")

# The RP2040 image gets the same vectors minus SLH-DSA: its ~100 KB of signatures do not fit the
# RP2040's 264 KB SRAM image, and SLH-DSA runs on the M0+ QEMU target (stm32f405 image) instead.
# The ~8 KB pay_pq_* tx_validate transactions are left out for the same reason (embed_vectors.py --exclude-prefix).
set(RUPX_MCU_VECTOR_FILES_RP2040 ${RUPX_MCU_VECTOR_FILES})
list(FILTER RUPX_MCU_VECTOR_FILES_RP2040 EXCLUDE REGEX "slhdsa\\.hex$")
set(RUPX_MCU_VECTORS_RP2040_C ${CMAKE_CURRENT_BINARY_DIR}/vectors_embedded_rp2040.c)
add_custom_command(OUTPUT ${RUPX_MCU_VECTORS_RP2040_C}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/mcu/embed_vectors.py --exclude-prefix pay_pq_ ${RUPX_MCU_VECTORS_RP2040_C} ${RUPX_MCU_VECTOR_FILES_RP2040}
  DEPENDS ${CMAKE_SOURCE_DIR}/tests/mcu/embed_vectors.py ${RUPX_MCU_VECTOR_FILES_RP2040}
  COMMENT "Embedding test vectors for the RP2040 image (no SLH-DSA)")

# The ESP32-S3 image keeps SLH-DSA but, like the RP2040, drops the ~8 KB pay_pq_* transactions:
# with them its 288 KB DRAM overflows by 14 KB (the other targets run them).
set(RUPX_MCU_VECTORS_NOPQ_C ${CMAKE_CURRENT_BINARY_DIR}/vectors_embedded_nopq.c)
add_custom_command(OUTPUT ${RUPX_MCU_VECTORS_NOPQ_C}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/mcu/embed_vectors.py --exclude-prefix pay_pq_ ${RUPX_MCU_VECTORS_NOPQ_C} ${RUPX_MCU_VECTOR_FILES}
  DEPENDS ${CMAKE_SOURCE_DIR}/tests/mcu/embed_vectors.py ${RUPX_MCU_VECTOR_FILES}
  COMMENT "Embedding test vectors for the ESP32-S3 image (no pay_pq_*)")
