add_library(rupx-core STATIC tx.c sighash.c tx_validate.c block.c consensus.c chain.c versionbits.c)
if(NOT RUPX_MCU)
  target_sources(rupx-core PRIVATE assemble.c) # block assembly (miners) allocates: host only
endif()
target_include_directories(rupx-core PUBLIC include)
target_link_libraries(rupx-core PUBLIC rupx-crypto rupx-vm PRIVATE rupx_warnings)
