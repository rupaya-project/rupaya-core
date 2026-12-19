# Wallet logic as a library so tests can use it; the CLI is a thin front end.
add_library(rupx-wallet STATIC keys.c walletdb.c json.c paystate.c scan.c send.c templates.c pst.c inherit.c)
target_include_directories(rupx-wallet PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rupx-wallet PUBLIC rupx-core rupx-vm rupx_trezor rupx-transport PRIVATE rupx_warnings)

# The command line as a library: rupx-cli and the mobile bridge (src/rupx-mobile) run the same code.
add_library(rupx-cli-lib STATIC main.c mine.c wallet_cmd.c arrange_cmd.c explore.c)
target_include_directories(rupx-cli-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rupx-cli-lib PUBLIC rupx-wallet rupxd-lib rupx-pow PRIVATE rupx_warnings)
add_executable(rupx-cli cli_entry.c)
target_link_libraries(rupx-cli PRIVATE rupx-cli-lib rupx_warnings)
set_target_properties(rupx-cli PROPERTIES LINKER_LANGUAGE CXX)
