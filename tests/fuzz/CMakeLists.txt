# Each harness: libFuzzer binary under RUPX_FUZZ, else a standalone mutation driver run by CTest.
set(VDIR ${CMAKE_SOURCE_DIR}/tests/vectors)
set(SEEDS_fuzz_tx ${VDIR}/tx.hex ${VDIR}/tx_validate.hex)
set(SEEDS_fuzz_block ${VDIR}/block.hex)
set(SEEDS_fuzz_script ${VDIR}/script_push.hex ${VDIR}/script_flow.hex ${VDIR}/script_stack.hex
    ${VDIR}/script_compare.hex ${VDIR}/script_arith.hex ${VDIR}/script_crypto.hex ${VDIR}/script_time.hex)
set(SEEDS_fuzz_envelope ${VDIR}/envelope.hex)
set(SEEDS_fuzz_auxpow ${VDIR}/auxpow.hex)
set(SEEDS_fuzz_pst)     # no PST vector file: random inputs in the smoke run; libFuzzer finds the format
set(SEEDS_fuzz_address) # likewise; mode 1 builds checksummed strings itself
foreach(h fuzz_tx fuzz_block fuzz_script fuzz_envelope fuzz_auxpow fuzz_pst fuzz_address)
  if(RUPX_FUZZ)
    add_executable(${h} ${h}.c)
    target_link_options(${h} PRIVATE -fsanitize=fuzzer)
  else()
    add_executable(${h} ${h}.c standalone.c)
    target_link_libraries(${h} PRIVATE rupx_vectors)
    add_test(NAME ${h}_smoke COMMAND ${h} ${SEEDS_${h}})
    set_tests_properties(${h}_smoke PROPERTIES TIMEOUT 300)
  endif()
  target_link_libraries(${h} PRIVATE rupx-core rupx-transport)
endforeach()
target_link_libraries(fuzz_pst PRIVATE rupx-wallet)
target_link_libraries(fuzz_address PRIVATE rupx-wallet)
