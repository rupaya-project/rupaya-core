add_executable(rupx-cli main.c mine.c)
target_link_libraries(rupx-cli PRIVATE rupxd-lib rupx-pow rupx_warnings)
set_target_properties(rupx-cli PROPERTIES LINKER_LANGUAGE CXX)
