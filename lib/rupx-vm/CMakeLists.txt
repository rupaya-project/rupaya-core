add_library(rupx-vm STATIC num.c vm.c)
target_include_directories(rupx-vm PUBLIC include)
target_link_libraries(rupx-vm PUBLIC rupx-crypto PRIVATE rupx_warnings)
