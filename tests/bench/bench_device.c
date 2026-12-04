/* T113: measure what limits a full node on this device, and project SC-006 and SC-011.
 *   bench_device [threads]      (default: every core)
 * Prints one JSON object. Projections, not a replay of real chain data:
 *  - worst-case block validation = a full 1 MB block of the smallest signed transactions (one
 *    Schnorr check each, spread over every core) + its proof of work + hashing every byte three
 *    times (ids, witness commitment, sighash prefixes: linear since each prefix is hashed once);
 *  - initial sync of 262,800 blocks = every header's proof of work on all cores + one RandomX
 *    cache build per seed key + validating each block at the average fill given (default 10%). */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "rupx/hash.h"
#include "rupx/pow.h"
#include "rupx/schnorr.h"
#include "rupx/slhdsa.h"

#define SYNC_BLOCKS 262800.0
#define SEED_EPOCH 2048.0
#define MIN_TX_BYTES 110.0 /* 1 input, 1 output, one 64-byte signature */

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
    unsigned threads = argc > 1 ? (unsigned)atoi(argv[1]) : (unsigned)sysconf(_SC_NPROCESSORS_ONLN);
    double fill = getenv("RUPX_BENCH_FILL") ? atof(getenv("RUPX_BENCH_FILL")) : 0.10;
    uint8_t sk[32], pk[32], msg[32], sig[64], key[32] = {1}, hdr[88] = {0}, out[32];
    static uint8_t mb[1 << 20];
    double t, verify_s, sha_mb_s, pow1_s, powN_s, cache_s, block_s, sync_s;
    double slh_keygen_ms, slh_sign_ms, slh_verify_ms;
    int i, n;
    rupx_pow_miner *m;
    memset(sk, 7, 32);
    memset(msg, 9, 32);
    rupx_schnorr_sign(sig, pk, msg, sk, NULL);
    for (t = now(), n = 0; now() - t < 2.0; n += 100)
        for (i = 0; i < 100; i++)
            if (rupx_schnorr_verify(sig, msg, pk) != 0) return 1;
    verify_s = n / (now() - t);
    { /* SLH-DSA-SHA2-128s (§1.5): fixed seed and message; keygen and sign once, verify 20 times */
        static uint8_t ssig[RUPX_SLHDSA_SIG_LEN];
        uint8_t seed[48], spk[RUPX_SLHDSA_PK_LEN], ssk[RUPX_SLHDSA_SK_LEN];
        memset(seed, 5, sizeof seed);
        t = now(), rupx_slhdsa_keygen(seed, spk, ssk), slh_keygen_ms = (now() - t) * 1e3;
        t = now(), rupx_slhdsa_sign(ssk, msg, sizeof msg, ssig), slh_sign_ms = (now() - t) * 1e3;
        t = now();
        for (i = 0; i < 20; i++)
            if (rupx_slhdsa_verify(spk, msg, sizeof msg, ssig) != 0) return 1;
        slh_verify_ms = (now() - t) * 1e3 / 20;
    }
    for (t = now(), n = 0; now() - t < 1.0; n++) rupx_sha256d(mb, sizeof mb, out);
    sha_mb_s = n / (now() - t);
    rupx_pow_hash(key, 32, hdr, 88, out); /* builds the light-mode cache once */
    for (t = now(), n = 0; now() - t < 3.0; n++) { hdr[80] = (uint8_t)n; rupx_pow_hash(key, 32, hdr, 88, out); }
    pow1_s = n / (now() - t);
    rupx_pow_release();
    t = now();
    if (!(m = rupx_pow_miner_create(key, 32, threads, 0))) return 1;
    cache_s = now() - t;
    threads = rupx_pow_miner_threads(m);
    {
        uint64_t tries = (uint64_t)(pow1_s * threads * 3), found;
        rupx_u256 impossible;
        volatile int stop = 0;
        memset(&impossible, 0, sizeof impossible); /* target 0: grind exactly `tries` hashes */
        t = now();
        found = (uint64_t)rupx_pow_grind(m, hdr, &impossible, tries, &stop);
        (void)found;
        powN_s = tries / (now() - t);
    }
    rupx_pow_miner_free(m);
    block_s = (1e6 / MIN_TX_BYTES) / (verify_s * threads) + 1.0 / pow1_s + 3.0 / sha_mb_s;
    sync_s = SYNC_BLOCKS / powN_s + (SYNC_BLOCKS / SEED_EPOCH) * cache_s +
             SYNC_BLOCKS * fill * ((1e6 / MIN_TX_BYTES) / (verify_s * threads) + 3.0 / sha_mb_s);
    printf("{\"threads\":%u,\"schnorr_verify_per_s\":%.0f,\"sha256d_mb_per_s\":%.1f,\"randomx_light_per_s_1\":%.1f,"
           "\"randomx_light_per_s_all\":%.1f,\"randomx_cache_build_s\":%.2f,\"block_fill\":%.2f,"
           "\"slhdsa_keygen_ms\":%.1f,\"slhdsa_sign_ms\":%.1f,\"slhdsa_verify_ms\":%.2f,\"sc006_worst_block_s\":%.2f,\"sc006_worst_block_1thread_s\":%.2f,\"sc006_pass\":%s,\"sc011_sync_hours\":%.1f,\"sc011_pass\":%s}\n",
           threads, verify_s, sha_mb_s, pow1_s, powN_s, cache_s, fill, slh_keygen_ms, slh_sign_ms, slh_verify_ms, block_s,
           (1e6 / MIN_TX_BYTES) / verify_s + 1.0 / pow1_s + 3.0 / sha_mb_s, block_s < 2.0 ? "true" : "false",
           sync_s / 3600, sync_s < 86400 ? "true" : "false");
    return 0;
}
