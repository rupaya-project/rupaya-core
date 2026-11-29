# LMDB (vendored C, vendor flags only).
add_library(rupx_lmdb STATIC ${CMAKE_SOURCE_DIR}/vendor/lmdb/mdb.c ${CMAKE_SOURCE_DIR}/vendor/lmdb/midl.c)
target_include_directories(rupx_lmdb PUBLIC ${CMAKE_SOURCE_DIR}/vendor/lmdb)
target_compile_options(rupx_lmdb PRIVATE -w)
find_package(Threads REQUIRED)
target_link_libraries(rupx_lmdb PUBLIC Threads::Threads)

# The node as a library, so every module is unit-testable; main.c is a thin wrapper.
add_library(rupxd-lib STATIC blockstore.c utxodb.c genesis.c chainstate.c miner.c mempool.c peers.c sync.c rpc.c sched.c smsgw.c)
target_include_directories(rupxd-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rupxd-lib PUBLIC rupx-core rupx-pow rupx-transport rupx_lmdb PRIVATE rupx_warnings)

add_executable(rupxd main.c)
target_link_libraries(rupxd PRIVATE rupxd-lib rupx_warnings)
set_target_properties(rupxd PROPERTIES LINKER_LANGUAGE CXX)
