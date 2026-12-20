add_library(rupx_vectors STATIC vectors/vectors.c)
target_include_directories(rupx_vectors PUBLIC vectors unit)
target_compile_definitions(rupx_vectors PUBLIC RUPX_VECTOR_DIR="${CMAKE_CURRENT_SOURCE_DIR}/vectors")
target_link_libraries(rupx_vectors PRIVATE rupx_warnings)

# rupx_add_test(<name> <source>... [LIBS <lib>...]) registers a unit test with CTest.
function(rupx_add_test name)
  cmake_parse_arguments(T "" "" "LIBS" ${ARGN})
  add_executable(${name} ${T_UNPARSED_ARGUMENTS})
  target_link_libraries(${name} PRIVATE rupx_vectors rupx_warnings ${T_LIBS})
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 120)
  if("rupx-pow" IN_LIST T_LIBS)
    set_target_properties(${name} PROPERTIES LINKER_LANGUAGE CXX) # RandomX needs the C++ runtime
  endif()
endfunction()

rupx_add_test(test_harness unit/test_harness.c)

rupx_add_test(test_encoding unit/test_encoding.c LIBS rupx-crypto)
rupx_add_test(test_hash unit/test_hash.c LIBS rupx-crypto)
rupx_add_test(test_u256 unit/test_u256.c LIBS rupx-crypto)
rupx_add_test(test_auxpow unit/test_auxpow.c LIBS rupx-pow rupx-crypto)
rupx_add_test(test_schnorr unit/test_schnorr.c LIBS rupx-crypto)
rupx_add_test(test_slhdsa unit/test_slhdsa.c LIBS rupx-crypto)
rupx_add_test(test_tx unit/test_tx.c LIBS rupx-core)
rupx_add_test(test_sighash unit/test_sighash.c LIBS rupx-core)
rupx_add_test(test_vm unit/test_vm.c LIBS rupx-vm)
rupx_add_test(test_tx_validate unit/test_tx_validate.c LIBS rupx-core)
rupx_add_test(test_block unit/test_block.c LIBS rupx-core)
rupx_add_test(test_subsidy unit/test_subsidy.c LIBS rupx-core)
rupx_add_test(test_lwma unit/test_lwma.c LIBS rupx-core)
rupx_add_test(test_versionbits unit/test_versionbits.c LIBS rupx-core)
rupx_add_test(test_chain unit/test_chain.c LIBS rupx-core)
rupx_add_test(test_pow unit/test_pow.c LIBS rupx-core rupx-pow)
rupx_add_test(test_envelope unit/test_envelope.c LIBS rupx-transport)
find_package(Threads REQUIRED)
rupx_add_test(test_tcp unit/test_tcp.c LIBS rupx-transport Threads::Threads)
rupx_add_test(test_proxy unit/test_proxy.c LIBS rupx-transport pthread)
rupx_add_test(test_blockstore unit/test_blockstore.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_utxodb unit/test_utxodb.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_recovery unit/test_recovery.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_discovery unit/test_discovery.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_natpmp unit/test_natpmp.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_reach unit/test_reach.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_headers_parallel unit/test_headers_parallel.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_block_sigs unit/test_block_sigs.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_merge_mining unit/test_merge_mining.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_mempool unit/test_mempool.c LIBS rupxd-lib rupx-pow)
rupx_add_test(test_sync unit/test_sync.c LIBS rupxd-lib rupx-pow)
add_test(NAME test_daemons COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/integration/test_daemons.sh ${CMAKE_BINARY_DIR})
set_tests_properties(test_daemons PROPERTIES TIMEOUT 180)
add_subdirectory(fuzz)
rupx_add_test(test_silentpay unit/test_silentpay.c LIBS rupx-crypto)
rupx_add_test(test_mnemonic unit/test_mnemonic.c LIBS rupx-wallet)
rupx_add_test(test_templates unit/test_templates.c LIBS rupx-wallet)
rupx_add_test(test_walletdb unit/test_walletdb.c LIBS rupx-wallet)
rupx_add_test(test_mobile unit/test_mobile.c LIBS rupx-mobile rupx-pow)
# ~118 s on a GitHub macOS VM and over 120 s there under UBSan (it mines and syncs through the mobile bridge).
set_tests_properties(test_mobile PROPERTIES TIMEOUT 600)
foreach(it test_payment test_savings test_savings_cap test_savings_gap test_watch test_explore test_doublespend test_offline test_transports test_arrangements test_swap_rpc test_swap_python test_deposits test_light test_release_sigs test_distribution)
  add_test(NAME ${it} COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/integration/${it}.sh ${CMAKE_BINARY_DIR})
  set_tests_properties(${it} PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)
endforeach()
# ~75 s normally, ~380 s under UBSan (every wallet command resyncs through the instrumented node).
set_tests_properties(test_arrangements PROPERTIES TIMEOUT 900)
# ~150 s alone under UBSan but up to ~280 s inside a -j6 run (SLH-DSA signing and key derivation).
set_tests_properties(test_savings test_savings_cap PROPERTIES TIMEOUT 600)
# Same reason for the gap test: 21 synced savingsaddress calls and a 20-key look-ahead on restore.
set_tests_properties(test_savings_gap PROPERTIES TIMEOUT 600)
# The watch test hands out up to 40 savings addresses, each a synced call (desktop wallet pairing).
set_tests_properties(test_watch PROPERTIES TIMEOUT 600)
# These two start daemons on fixed ports and sometimes fail beside other tests, so ctest runs them alone.
set_tests_properties(test_daemons test_transports PROPERTIES RUN_SERIAL TRUE)
rupx_add_test(supply_cap unit/supply_cap.c LIBS rupx-core)
rupx_add_test(test_coinbase_limits unit/test_coinbase_limits.c LIBS rupxd-lib rupx-pow)
add_test(NAME test_genesis_tool COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/integration/test_genesis_tool.sh ${CMAKE_BINARY_DIR})
add_executable(hashrate_drop_90 sim/scenarios/hashrate_drop_90.c)
target_link_libraries(hashrate_drop_90 PRIVATE rupx-core rupx_warnings m)
add_test(NAME hashrate_drop_90 COMMAND hashrate_drop_90)
add_executable(full_schedule sim/scenarios/full_schedule.c)
target_link_libraries(full_schedule PRIVATE rupx-core rupx_warnings)
add_test(NAME full_schedule COMMAND full_schedule)
set_tests_properties(full_schedule PROPERTIES TIMEOUT 600)
rupx_add_test(test_reorg_mempool unit/test_reorg_mempool.c LIBS rupxd-lib rupx-pow)
add_subdirectory(sim)
rupx_add_test(test_qr unit/test_qr.c LIBS rupx-transport rupx-core)
rupx_add_test(test_bundle unit/test_bundle.c LIBS rupx-transport)
rupx_add_test(test_sms_codec unit/test_sms_codec.c LIBS rupx-transport rupx-core)
rupx_add_test(test_smsgw unit/test_smsgw.c LIBS rupxd-lib rupx-pow)

# The device harness built for the host (T106): the same checks and embedded vectors, run natively,
# so CI checks them on every change even where no cross toolchain is installed.
include(${CMAKE_SOURCE_DIR}/tests/mcu/vectors.cmake)
add_executable(test_mcu_harness mcu/host_main.c mcu/checks.c ${RUPX_MCU_VECTORS_C})
target_include_directories(test_mcu_harness PRIVATE ${CMAKE_SOURCE_DIR}/tests/mcu)
target_link_libraries(test_mcu_harness PRIVATE rupx-core rupx-vm rupx-crypto rupx_warnings)
add_test(NAME test_mcu_harness COMMAND test_mcu_harness)
set_tests_properties(test_mcu_harness PROPERTIES PASS_REGULAR_EXPRESSION "ALL VECTORS PASS")

# T113: device benchmark (not a test: run tests/bench/pi_bench.sh on the device itself).
add_executable(bench_device bench/bench_device.c)
target_link_libraries(bench_device PRIVATE rupx-pow rupx-crypto rupx_warnings)
set_target_properties(bench_device PROPERTIES LINKER_LANGUAGE CXX)

# Tests that mine or hash with RandomX: minutes under sanitizers (instrumented hashing, run alongside
# the others). The two multi-threaded ones reserve 4 cores so ctest -j does not oversubscribe.
set_tests_properties(test_pow test_reorg_mempool test_recovery test_sync test_mempool test_utxodb
                     test_headers_parallel test_block_sigs test_merge_mining PROPERTIES TIMEOUT 900)
set_tests_properties(test_headers_parallel test_block_sigs PROPERTIES PROCESSORS 4)

# T115: a second implementation of transaction validation, written from SPEC.md alone (SLH-DSA
# verification excepted: borrowed from the reference), must agree
# with every tx, sighash, contextual-validation and script vector (FR-030).
add_test(NAME spec_only_validator COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tests/vectors/py/validate_tx.py
         ${CMAKE_SOURCE_DIR}/tests/vectors)
set_tests_properties(spec_only_validator PROPERTIES PASS_REGULAR_EXPRESSION "^207/207 vectors agree")

# T116: every consensus rule in SPEC.md is in the Shariah rationale table, citing real code and tests.
add_test(NAME rationale_complete COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tests/docs/check_rationale.py ${CMAKE_SOURCE_DIR})
add_test(NAME spec_coverage COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tests/docs/check_spec_coverage.py ${CMAKE_SOURCE_DIR})
add_test(NAME constitution COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tests/docs/check_constitution.py ${CMAKE_SOURCE_DIR})
