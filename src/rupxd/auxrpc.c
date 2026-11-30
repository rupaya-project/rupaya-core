#include "auxrpc.h"

#include <stdlib.h>
#include <string.h>

#include "miner.h"
#include "rupx/auxpow.h"
#include "rupx/block.h"
#include "rupx/error.h"

int rupx_aux_create(rupx_node *n, const uint8_t payout[32], uint8_t aux_hash[32], uint32_t *target,
                    uint32_t *height) {
    rupx_aux_template *t = &n->aux[n->aux_next++ % RUPX_AUX_TEMPLATES]; /* oldest is replaced */
    uint8_t *buf = malloc(RUPX_MAX_BLOCK_SIZE);
    size_t len;
    rupx_reader r;
    rupx_block_header h;
    int err;
    if (!buf) return RUPX_ERR_IO;
    /* shortcut: an empty block (coinbase only); pools that want fees use getblocktemplate today */
    if ((err = rupx_template_build(&n->cs, payout, NULL, NULL, 0, 0, buf, RUPX_MAX_BLOCK_SIZE, &len))) {
        free(buf);
        return err;
    }
    free(t->block);
    t->block = buf;
    t->len = len;
    rupx_reader_init(&r, buf, len);
    rupx_header_read(&r, &h);
    rupx_block_hash(&h, t->aux_hash); /* the header core, so the pow_type byte and proof can follow */
    memcpy(aux_hash, t->aux_hash, 32);
    *target = h.target;
    *height = rupx_cs_tip(&n->cs)->ce.height + 1;
    return RUPX_OK;
}

int rupx_aux_submit(rupx_node *n, const uint8_t aux_hash[32], const uint8_t *monero_block, size_t len,
                    const uint8_t (*aux_path)[32], size_t m, const uint8_t seed[32]) {
    rupx_aux_template *t = NULL;
    rupx_node_entry *e, *old = rupx_cs_tip(&n->cs);
    uint8_t proof[RUPX_AUXPOW_MAX], *blk;
    size_t plen, i;
    rupx_writer w;
    int err;
    for (i = 0; i < RUPX_AUX_TEMPLATES; i++)
        if (n->aux[i].block && memcmp(n->aux[i].aux_hash, aux_hash, 32) == 0) t = &n->aux[i];
    if (!t) return RUPX_ERR_MISSING_INPUT; /* unknown or expired template */
    if ((err = rupx_auxpow_from_monero_block(monero_block, len, aux_path, m, seed, proof, sizeof proof, &plen))) return err;
    if (!(blk = malloc(t->len + 3 + plen))) return RUPX_ERR_IO;
    /* §4.3: header (pow_type now 1), the proof, then the template's transactions unchanged */
    rupx_writer_init(&w, blk, t->len + 3 + plen);
    rupx_write_raw(&w, t->block, RUPX_HEADER_CORE_LEN);
    rupx_write_u8(&w, 1);
    rupx_write_bytes(&w, proof, plen);
    rupx_write_raw(&w, t->block + RUPX_HEADER_CORE_LEN + 1, t->len - RUPX_HEADER_CORE_LEN - 1);
    err = w.err ? RUPX_ERR_IO : rupx_cs_accept_block(&n->cs, blk, w.len, &e);
    free(blk);
    if (!err && rupx_cs_tip(&n->cs) != old) rupx_node_relay_inv(n, NULL, 2, rupx_cs_tip(&n->cs)->ce.hash);
    return err;
}

void rupx_aux_free(rupx_node *n) {
    size_t i;
    for (i = 0; i < RUPX_AUX_TEMPLATES; i++) {
        free(n->aux[i].block);
        n->aux[i].block = NULL;
    }
}
