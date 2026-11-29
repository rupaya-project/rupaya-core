#include "miner.h"

#include <string.h>

#include "rupx/consensus.h"
#include "rupx/error.h"
#include "rupx/pow.h"

int rupx_template_build(rupx_chainstate *cs, const uint8_t payout[32], const uint8_t *const *txs,
                        const size_t *tx_lens, size_t n, uint64_t fees, uint8_t *out, size_t cap,
                        size_t *len) {
    rupx_node_entry *tip = rupx_cs_tip(cs);
    uint32_t height = tip->ce.height + 1;
    uint64_t now = cs->now(), mtp = rupx_cs_mtp(tip);
    rupx_header_fields hf;
    rupx_txout pay;
    pay.amount = rupx_subsidy(height) + fees;
    pay.type = RUPX_PAY_KEY;
    pay.payload = payout;
    pay.payload_len = 32;
    hf.version = 1;
    hf.prev_hash = tip->ce.hash;
    hf.timestamp = now > mtp ? now : mtp + 1; /* must exceed median-time-past (§4.4) */
    hf.target = rupx_cs_next_target(cs, tip);
    hf.nonce = 0;
    return rupx_block_assemble(&hf, height, &pay, 1, txs, tx_lens, n, out, cap, len);
}

int rupx_template_grind(const uint8_t seed_key[32], uint8_t *block, uint64_t max_tries) {
    rupx_u256 target;
    uint32_t compact = (uint32_t)block[76] | (uint32_t)block[77] << 8 | (uint32_t)block[78] << 16 |
                       (uint32_t)block[79] << 24;
    uint64_t nonce;
    uint8_t hash[32];
    int i;
    if (rupx_compact_decode(compact, &target)) return RUPX_ERR_BAD_TARGET;
    for (nonce = 0; nonce < max_tries; nonce++) {
        for (i = 0; i < 8; i++) block[80 + i] = (uint8_t)(nonce >> (8 * i));
        if (rupx_pow_hash(seed_key, 32, block, RUPX_HEADER_CORE_LEN, hash)) return RUPX_ERR_IO;
        if (rupx_pow_meets_target(hash, &target)) return RUPX_OK;
    }
    return RUPX_ERR_BAD_POW;
}
