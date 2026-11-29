add_executable(make_genesis make_genesis.c)
target_link_libraries(make_genesis PRIVATE rupxd-lib rupx-pow rupx_warnings)
set_target_properties(make_genesis PROPERTIES LINKER_LANGUAGE CXX)
