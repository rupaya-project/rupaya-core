/* T077 / SC-001: issuance audit over the whole schedule plus 1,000 blocks, through the real block
 * parser and coinbase rules. At every height the most a coinbase may claim is accepted and one
 * paisa more is rejected; the accepted amounts must total exactly 10^16 paisa, with nothing after
 * height 525,600.
 *
 * Scope: proof of work is not ground here (a million RandomX hashes would take hours even at
 * regtest difficulty), and blocks are checked one at a time rather than chained in a node. The
 * chained, mined path is covered by the node tests on regtest and by testnet (T132). */
#include <stdio.h>

#include "rupx/block.h"
#include "rupx/consensus.h"
#include "rupx/error.h"

#define LAST_HEIGHT (RUPX_MINT_BLOCKS + 1000u)

static uint8_t blk[1024];
static rupx_tx txs[2];
static rupx_txin ins[4];
static rupx_txout outs[4];

static int claim(uint32_t height, uint64_t amount) {
    static const uint8_t prev[32] = {7}, key[32] = {8};
    rupx_header_fields hf;
    rupx_txout pay;
    rupx_block b;
    size_t len;
    int err;
    hf.version = 1;
    hf.prev_hash = prev;
    hf.timestamp = 1800000000u + 120u * height;
    hf.target = RUPX_POW_LIMIT_MAINNET;
    hf.nonce = 0;
    pay.amount = amount;
    pay.type = RUPX_PAY_KEY;
    pay.payload = key;
    pay.payload_len = 32;
    if ((err = rupx_block_assemble(&hf, height, &pay, 1, NULL, NULL, 0, blk, sizeof blk, &len)) ||
        (err = rupx_block_parse(&b, blk, len, txs, 2, ins, 4, outs, 4)) ||
        (err = rupx_block_check_coinbase_height(&b, height)))
        return err;
    return rupx_block_check_coinbase_amount(&b, height, 0);
}

int main(void) {
    uint64_t issued = 0, after = 0;
    uint32_t h;
    unsigned failures = 0;
    for (h = 1; h <= LAST_HEIGHT; h++) {
        uint64_t max = rupx_subsidy(h);
        if (claim(h, max) != RUPX_OK) {
            if (failures++ < 5) fprintf(stderr, "height %u: maximum claim %llu rejected\n", h, (unsigned long long)max);
            continue;
        }
        if (claim(h, max + 1) != RUPX_ERR_BAD_COINBASE_AMOUNT) {
            if (failures++ < 5) fprintf(stderr, "height %u: claim of %llu + 1 accepted\n", h, (unsigned long long)max);
        }
        issued += max;
        if (h > RUPX_MINT_BLOCKS) after += max;
    }
    printf("audited heights 1..%u: issued %llu paisa (%llu.%08llu RUPX), %llu after block %u, %u failures\n",
           LAST_HEIGHT, (unsigned long long)issued, (unsigned long long)(issued / 100000000u),
           (unsigned long long)(issued % 100000000u), (unsigned long long)after, RUPX_MINT_BLOCKS, failures);
    return issued == 10000000000000000ULL && after == 0 && failures == 0 ? 0 : 1;
}
