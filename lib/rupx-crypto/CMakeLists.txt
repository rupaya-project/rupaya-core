# libsecp256k1, static, with only the modules RUPX needs. Its own tests/tools are not built here.
set(BUILD_SHARED_LIBS OFF)
set(SECP256K1_ENABLE_MODULE_SCHNORRSIG ON CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_EXTRAKEYS ON CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_ECDH ON CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_RECOVERY OFF CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_MUSIG OFF CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_ELLSWIFT OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_EXHAUSTIVE_TESTS OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_BENCHMARK OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_CTIME_TESTS OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SECP256K1_INSTALL OFF CACHE BOOL "" FORCE)
if(RUPX_MCU)
  set(SECP256K1_ASM OFF CACHE STRING "" FORCE)
  # Device sizes: an 8 KiB verification table instead of 1 MiB; no signing tables to speak of;
  # our own two default callbacks instead of libsecp256k1's fprintf + abort.
  set(SECP256K1_ECMULT_WINDOW_SIZE 8 CACHE STRING "" FORCE)
  set(SECP256K1_ECMULT_GEN_KB 2 CACHE STRING "" FORCE)
  set(SECP256K1_USE_EXTERNAL_DEFAULT_CALLBACKS ON CACHE BOOL "" FORCE)
  set(SECP256K1_ENABLE_MODULE_ECDH OFF CACHE BOOL "" FORCE) # silent payments are host-only
endif()
add_subdirectory(${CMAKE_SOURCE_DIR}/vendor/secp256k1 ${CMAKE_BINARY_DIR}/vendor/secp256k1 EXCLUDE_FROM_ALL)

# The vendored SHA-256 uses libsecp256k1 internal headers, so it is compiled with vendor flags only.
add_library(rupx_sha256_vendor OBJECT sha256_vendor.c)
target_include_directories(rupx_sha256_vendor PRIVATE
  ${CMAKE_SOURCE_DIR}/vendor/secp256k1/src include)

add_library(rupx-crypto STATIC
  error.c encoding.c hash.c schnorr.c slhdsa.c u256.c $<TARGET_OBJECTS:rupx_sha256_vendor>)
target_include_directories(rupx-crypto PUBLIC include)
target_link_libraries(rupx-crypto PUBLIC secp256k1 PRIVATE rupx_warnings)
if(RUPX_MCU)
  target_compile_definitions(rupx-crypto PUBLIC RUPX_MCU_BUILD)
else()
  target_sources(rupx-crypto PRIVATE silentpay.c bech32m.c auxpow.c) # wallet protocol, merge mining: host only
  # trezor-crypto subset for wallets (BIP39, SHA-512/HMAC/PBKDF2, ChaCha20-Poly1305): vendor flags.
  set(TZ ${CMAKE_SOURCE_DIR}/vendor/trezor-crypto)
  add_library(rupx_trezor STATIC ${TZ}/bip39.c ${TZ}/bip39_english.c ${TZ}/sha2.c ${TZ}/hmac.c ${TZ}/pbkdf2.c
    ${TZ}/memzero.c ${TZ}/consteq.c ${TZ}/fault_handler_noop.c ${TZ}/chacha20poly1305/chacha20poly1305.c
    ${TZ}/chacha20poly1305/chacha_merged.c ${TZ}/chacha20poly1305/poly1305-donna.c ${TZ}/chacha20poly1305/rfc7539.c)
  target_include_directories(rupx_trezor PUBLIC ${TZ} ${TZ}/chacha20poly1305)
  target_compile_definitions(rupx_trezor PUBLIC USE_BIP39_CACHE=0)
  target_compile_options(rupx_trezor PRIVATE -w)
  # glibc hides strnlen (bip39.c) under -std=c99 unless POSIX 2008 is asked for.
  target_compile_definitions(rupx_trezor PRIVATE $<$<PLATFORM_ID:Linux>:_POSIX_C_SOURCE=200809L>)
endif()

# RandomX proof of work: host/node only (needs >= 256 MiB and C++), never in RUPX_MCU builds.
if(NOT RUPX_MCU)
  add_subdirectory(${CMAKE_SOURCE_DIR}/vendor/randomx ${CMAKE_BINARY_DIR}/vendor/randomx EXCLUDE_FROM_ALL)
  target_compile_options(randomx PRIVATE -w) # vendor code: silence its warnings only
  add_library(rupx-pow STATIC pow.c pow_miner.c)
  find_package(Threads REQUIRED)
  target_include_directories(rupx-pow PUBLIC include PRIVATE ${CMAKE_SOURCE_DIR}/vendor/randomx/src)
  target_link_libraries(rupx-pow PUBLIC rupx-crypto randomx Threads::Threads PRIVATE rupx_warnings)
endif()
