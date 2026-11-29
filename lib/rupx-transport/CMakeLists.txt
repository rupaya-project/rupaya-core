add_library(rupx-transport STATIC envelope.c tcp.c)
target_include_directories(rupx-transport PUBLIC include)
target_link_libraries(rupx-transport PUBLIC rupx-crypto PRIVATE rupx_warnings)
