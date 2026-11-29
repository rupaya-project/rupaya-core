/* SPEC.md §5.4: RandomX via the vendored reference library, light mode, cached per key. */
#include "rupx/pow.h"

#include <string.h>

#include "randomx.h"

static randomx_cache *cache;
static randomx_vm *vm;
static uint8_t cached_key[64];
static size_t cached_key_len = (size_t)-1;

void rupx_pow_release(void) {
    if (vm) randomx_destroy_vm(vm);
    if (cache) randomx_release_cache(cache);
    vm = NULL;
    cache = NULL;
    cached_key_len = (size_t)-1;
}

int rupx_pow_hash(const uint8_t *key, size_t key_len, const uint8_t *input, size_t input_len,
                  uint8_t out[32]) {
    int same = key_len == cached_key_len && key_len <= sizeof cached_key &&
               memcmp(key, cached_key, key_len) == 0;
    if (!same) {
        randomx_flags flags = randomx_get_flags();
        if (!cache && !(cache = randomx_alloc_cache(flags))) {
            /* Large pages or JIT unavailable: fall back to the portable interpreter. */
            if (!(cache = randomx_alloc_cache(RANDOMX_FLAG_DEFAULT))) return -1;
        }
        randomx_init_cache(cache, key, key_len); /* ~0.5 s: Argon2 fill of 256 MiB */
        if (vm) {
            randomx_vm_set_cache(vm, cache);
        } else if (!(vm = randomx_create_vm(flags, cache, NULL)) &&
                   !(vm = randomx_create_vm(RANDOMX_FLAG_DEFAULT, cache, NULL))) {
            return -1;
        }
        if (key_len <= sizeof cached_key) {
            memcpy(cached_key, key, key_len);
            cached_key_len = key_len;
        } else {
            cached_key_len = (size_t)-1; /* never cache over-long keys */
        }
    }
    randomx_calculate_hash(vm, input, input_len, out);
    return 0;
}

int rupx_pow_meets_target(const uint8_t hash[32], const rupx_u256 *target) {
    rupx_u256 h;
    rupx_u256_from_le(&h, hash);
    return rupx_u256_cmp(&h, target) <= 0;
}
