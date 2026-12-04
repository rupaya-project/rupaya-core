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
