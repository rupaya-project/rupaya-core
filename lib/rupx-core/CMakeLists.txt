add_library(rupx-core STATIC tx.c sighash.c)
target_include_directories(rupx-core PUBLIC include)
target_link_libraries(rupx-core PUBLIC rupx-crypto PRIVATE rupx_warnings)
