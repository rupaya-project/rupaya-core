# LMDB (vendored C, vendor flags only).
add_library(rupx_lmdb STATIC ${CMAKE_SOURCE_DIR}/vendor/lmdb/mdb.c ${CMAKE_SOURCE_DIR}/vendor/lmdb/midl.c)
target_include_directories(rupx_lmdb PUBLIC ${CMAKE_SOURCE_DIR}/vendor/lmdb)
target_compile_options(rupx_lmdb PRIVATE -w)
find_package(Threads REQUIRED)
target_link_libraries(rupx_lmdb PUBLIC Threads::Threads)

# The node as a library, so every module is unit-testable; main.c is a thin wrapper.
add_library(rupxd-lib STATIC blockstore.c utxodb.c genesis.c chainstate.c miner.c mempool.c peers.c sync.c rpc.c sched.c smsgw.c discovery.c light.c auxrpc.c natpmp.c main.c)
target_include_directories(rupxd-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

# Compiled seed peers (T096): contrib/seeds/<net>.txt -> generated/seeds.h, re-run when they change.
set(RUPX_SEEDS_H "/* Generated from contrib/seeds/ by src/rupxd/CMakeLists.txt. Do not edit. */\n")
foreach(net mainnet testnet)
  set(f ${CMAKE_SOURCE_DIR}/contrib/seeds/${net}.txt)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${f})
  file(STRINGS ${f} lines REGEX "^[^#\t ]")
  string(APPEND RUPX_SEEDS_H "static const char *const rupx_seeds_${net}[] = {")
  foreach(l IN LISTS lines)
    string(STRIP "${l}" l)
    string(APPEND RUPX_SEEDS_H "\"${l}\", ")
  endforeach()
  string(APPEND RUPX_SEEDS_H "0};\n")
endforeach()
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/generated/seeds.h.tmp "${RUPX_SEEDS_H}")
configure_file(${CMAKE_CURRENT_BINARY_DIR}/generated/seeds.h.tmp ${CMAKE_CURRENT_BINARY_DIR}/generated/seeds.h COPYONLY)
target_link_libraries(rupxd-lib PUBLIC rupx-core rupx-pow rupx-transport rupx_lmdb PRIVATE rupx_warnings)

add_executable(rupxd rupxd_entry.c)
target_link_libraries(rupxd PRIVATE rupxd-lib rupx_warnings)
set_target_properties(rupxd PROPERTIES LINKER_LANGUAGE CXX)
