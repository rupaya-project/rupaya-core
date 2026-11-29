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
endfunction()

rupx_add_test(test_harness unit/test_harness.c)

rupx_add_test(test_encoding unit/test_encoding.c LIBS rupx-crypto)
rupx_add_test(test_hash unit/test_hash.c LIBS rupx-crypto)
rupx_add_test(test_schnorr unit/test_schnorr.c LIBS rupx-crypto)
rupx_add_test(test_tx unit/test_tx.c LIBS rupx-core)
rupx_add_test(test_sighash unit/test_sighash.c LIBS rupx-core)
rupx_add_test(test_vm unit/test_vm.c LIBS rupx-vm)
rupx_add_test(test_tx_validate unit/test_tx_validate.c LIBS rupx-core)
