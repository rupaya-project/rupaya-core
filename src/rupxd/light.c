#include "light.h"

#include <stdlib.h>
#include <string.h>

#include "rupx/block.h"
#include "rupx/envelope.h"
#include "rupx/error.h"
#include "rupx/tx.h"

static void txid_leaf(void *ctx, size_t i, uint8_t out[32]) {
    rupx_txid(&((const rupx_block *)ctx)->txs[i], out);
}

uint32_t rupx_light_height(const rupx_node *n) {
    return n->cs.best_header ? n->cs.best_header->ce.height : 0;
}

int rupx_light_build_proof(rupx_node *n, const uint8_t txid[32], uint32_t from, uint8_t **out, size_t *len,
                           int *found) {
    static const uint8_t zero[32];
    uint8_t path[RUPX_MERKLE_MAX_PATH][32], id[32];
    uint32_t h, last = from + RUPX_PROOF_WINDOW - 1;
    rupx_writer w;
    size_t cap = 32 + 32 + 10 * 3 + RUPX_MERKLE_MAX_PATH * 32 + 5 + RUPX_MAX_TX_SIZE, i;
    *found = 0;
    if (!(*out = malloc(cap))) return RUPX_ERR_IO;
    rupx_writer_init(&w, *out, cap);
    if (last > n->cs.tip_height) last = n->cs.tip_height;
    for (h = from; h <= last && !*found; h++) {
        rupx_node_entry *e = rupx_cs_at(&n->cs, h);
        rupx_block b;
        if (!e || rupx_cs_load_block(&n->cs, e, &b) != RUPX_OK) continue;
        for (i = 0; i < b.n_tx; i++) {
            size_t plen, k;
            int err;
            rupx_txid(&b.txs[i], id);
            if (memcmp(id, txid, 32) != 0) continue;
            plen = rupx_merkle_path(txid_leaf, &b, b.n_tx, i, path, RUPX_MERKLE_MAX_PATH, &err);
            if (err) break;
            rupx_write_raw(&w, txid, 32);
            rupx_write_raw(&w, e->ce.hash, 32);
            rupx_write_varint(&w, i);
            rupx_write_varint(&w, b.n_tx);
            rupx_write_varint(&w, plen);
            for (k = 0; k < plen; k++) rupx_write_raw(&w, path[k], 32);
            rupx_write_bytes(&w, b.txs[i].raw, b.txs[i].len);
            *found = 1;
            break;
        }
    }
    if (!*found) { /* not in [from, from + 143]: say so, so the client can ask elsewhere */
        rupx_write_raw(&w, txid, 32);
        rupx_write_raw(&w, zero, 32);
        rupx_write_varint(&w, 0);
        rupx_write_varint(&w, 0);
        rupx_write_varint(&w, 0);
        rupx_write_bytes(&w, zero, 0);
    }
    if (w.err) {
        free(*out);
        *out = NULL;
        return RUPX_ERR_BUFFER_FULL;
    }
    *len = w.len;
    return RUPX_OK;
}

void rupx_light_on_getproof(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len) {
    rupx_reader r;
    uint8_t txid[32], *out;
    uint64_t from;
    size_t olen;
    int found;
    if (n->light) return; /* we have no blocks to search */
    rupx_reader_init(&r, pl, len);
    rupx_read_raw(&r, txid, 32);
    rupx_read_varint(&r, &from);
    if (r.err || rupx_reader_remaining(&r) || from > 0xffffffffu) {
        rupx_node_misbehave(n, p, 20);
        return;
    }
    if (rupx_light_build_proof(n, txid, (uint32_t)from, &out, &olen, &found) != RUPX_OK) return;
    rupx_node_send(n, p, RUPX_MSG_PROOF, out, olen);
    free(out);
}

static rupx_proof_req *find_req(rupx_node *n, const uint8_t txid[32]) {
    size_t i;
    for (i = 0; i < n->n_proofs; i++)
        if (memcmp(n->proofs[i].txid, txid, 32) == 0) return &n->proofs[i];
    return NULL;
}

void rupx_light_on_proof(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout out[RUPX_MAX_TX_IO];
    static const uint8_t zero[32];
    rupx_reader r;
    uint8_t txid[32], bhash[32], got[32];
    uint64_t index, n_tx, n_path;
    const uint8_t *path, *raw;
    size_t raw_len;
    rupx_proof_req *q;
    rupx_node_entry *e;
    rupx_block_header h;
    rupx_reader hr;
    rupx_tx tx;
    rupx_reader_init(&r, pl, len);
    rupx_read_raw(&r, txid, 32);
    rupx_read_raw(&r, bhash, 32);
    rupx_read_varint(&r, &index);
    rupx_read_varint(&r, &n_tx);
    rupx_read_varint(&r, &n_path);
    if (r.err || n_path > RUPX_MERKLE_MAX_PATH || rupx_reader_remaining(&r) < n_path * 32) {
        rupx_node_misbehave(n, p, 20);
        return;
    }
    path = pl + r.pos;
    r.pos += (size_t)n_path * 32;
    if (rupx_read_bytes(&r, RUPX_MAX_TX_SIZE, &raw, &raw_len) || rupx_reader_remaining(&r)) {
        rupx_node_misbehave(n, p, 20);
        return;
    }
    if (!(q = find_req(n, txid)) || q->status == RUPX_PROOF_VERIFIED) return; /* unasked, or done */
    if (memcmp(bhash, zero, 32) == 0) { /* that peer did not find it in its window */
        if (q->not_found < 255) q->not_found++;
        return;
    }
    /* §6.4: the tx is the one asked for, its block is on our best header chain, the path holds. */
    if (rupx_tx_parse(&tx, raw, raw_len, in, RUPX_MAX_TX_IO, out, RUPX_MAX_TX_IO) != RUPX_OK) goto bad;
    rupx_txid(&tx, got);
    if (memcmp(got, txid, 32) != 0) goto bad;
    if (!(e = rupx_cs_find(&n->cs, bhash)) || !n->cs.best_header ||
        rupx_cs_ancestor(n->cs.best_header, e->ce.height) != e)
        return; /* not (yet) on our best chain: maybe we lag behind; keep waiting */
    rupx_reader_init(&hr, e->header, RUPX_HEADER_LEN);
    rupx_header_read(&hr, &h);
    if (!rupx_merkle_verify(txid, (size_t)index, (size_t)n_tx, (const uint8_t(*)[32])path, (size_t)n_path, h.merkle_root))
        goto bad;
    memcpy(q->block_hash, bhash, 32);
    q->height = e->ce.height;
    q->status = RUPX_PROOF_VERIFIED;
    return;
bad:
    rupx_node_misbehave(n, p, RUPX_BAN_SCORE); /* a forged proof */
}

rupx_proof_req *rupx_light_request(rupx_node *n, const uint8_t txid[32], uint32_t from) {
    rupx_proof_req *q = find_req(n, txid);
    uint8_t msg[32 + 5];
    rupx_writer w;
    size_t i;
    if (!q) {
        if (n->n_proofs == RUPX_MAX_PROOFS) { /* forget the oldest */
            memmove(n->proofs, n->proofs + 1, (RUPX_MAX_PROOFS - 1) * sizeof n->proofs[0]);
            n->n_proofs--;
        }
        q = &n->proofs[n->n_proofs++];
        memset(q, 0, sizeof *q);
        memcpy(q->txid, txid, 32);
        q->from_height = from;
    }
    if (q->status == RUPX_PROOF_VERIFIED || (q->asked && n->now() < q->asked_at + 10)) return q;
    q->from_height = from;
    q->asked = q->not_found = 0;
    q->asked_at = n->now();
    rupx_writer_init(&w, msg, sizeof msg);
    rupx_write_raw(&w, txid, 32);
    rupx_write_varint(&w, from);
    for (i = 0; i < n->n_peers; i++) {
        rupx_peer *p = &n->peers[i];
        if (!p->ready || !(p->services & RUPX_SERVICE_FULL) || !rupx_node_is_live(n, p) || p->banned_until > n->now())
            continue;
        if (rupx_node_send(n, p, RUPX_MSG_GETPROOF, msg, w.len) == RUPX_OK) q->asked++;
    }
    return q;
}
