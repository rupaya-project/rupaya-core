/* SPEC.md §6.4 headers-first sync: locators, serving headers, requesting and accepting blocks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "node.h"
#include "rupx/error.h"

#define HEADERS_BYTES (1 << 20) /* one HEADERS message, at most (within the 2 MiB envelope limit) */
#define MAX_HEADERS 2000
#define BLOCKS_PER_REQUEST 16
#define REQUEST_TIMEOUT 30 /* seconds before a missing block may be requested again */

/* Locator from `from`: heights h, h−1 … h−9, then doubling steps, then genesis. */
void rupx_sync_send_getheaders(rupx_node *n, rupx_peer *p, rupx_node_entry *from) {
    uint8_t buf[1 + 32 * 33 + 32];
    if (!rupx_node_is_live(n, p)) return; /* nobody on a file/QR/SMS/broadcast link can answer */
    rupx_writer w;
    uint32_t h = from->ce.height, step = 1;
    size_t count = 0, count_pos;
    rupx_writer_init(&w, buf, sizeof buf);
    count_pos = w.len;
    rupx_write_u8(&w, 0); /* patched below; ≤ 32 fits one varint byte */
    for (;;) {
        rupx_write_raw(&w, rupx_cs_ancestor(from, h)->ce.hash, 32);
        if (++count == 31 || h == 0) break;
        if (count >= 10) step *= 2;
        h = h > step ? h - step : 0;
    }
    if (h != 0) {
        rupx_write_raw(&w, rupx_cs_ancestor(from, 0)->ce.hash, 32);
        count++;
    }
    buf[count_pos] = (uint8_t)count;
    {
        uint8_t zero[32] = {0};
        rupx_write_raw(&w, zero, 32);
    }
    rupx_node_send(n, p, RUPX_MSG_GETHEADERS, buf, w.len);
}

void rupx_sync_on_getheaders(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len) {
    rupx_reader r;
    uint64_t count, i;
    rupx_node_entry *start = NULL;
    const uint8_t *stop;
    uint8_t *out;
    rupx_writer w;
    uint32_t h, sent = 0;
    rupx_reader_init(&r, pl, len);
    if (rupx_read_varint(&r, &count) || count > 32 || rupx_reader_remaining(&r) != (count + 1) * 32) {
        rupx_node_misbehave(n, p, 20);
        return;
    }
    for (i = 0; i < count && !start; i++) {
        rupx_node_entry *e = rupx_cs_find(&n->cs, pl + r.pos + i * 32);
        if (e && rupx_cs_at(&n->cs, e->ce.height) == e) start = e; /* first locator on our active chain */
    }
    if (!start) start = rupx_cs_at(&n->cs, 0);
    stop = pl + r.pos + count * 32;
    if (!(out = malloc(HEADERS_BYTES))) return;
    rupx_writer_init(&w, out, HEADERS_BYTES);
    rupx_write_u8(&w, 0); rupx_write_u8(&w, 0); rupx_write_u8(&w, 0); /* room for the count */
    for (h = start->ce.height + 1; h <= n->cs.tip_height && sent < MAX_HEADERS; h++) {
        rupx_node_entry *e = rupx_cs_at(&n->cs, h);
        size_t used = rupx_cs_wire_header(e, out + w.len, HEADERS_BYTES - w.len); /* with any §5.5 proof */
        if (!used) break; /* full: merge-mined headers are larger; the peer asks again from here */
        w.len += used;
        sent++;
        if (memcmp(e->ce.hash, stop, 32) == 0) break;
    }
    {
        /* Prefix with the minimal varint count by shifting the headers into place. */
        uint8_t cnt[RUPX_VARINT_MAX_LEN];
        rupx_writer cw;
        rupx_writer_init(&cw, cnt, sizeof cnt);
        rupx_write_varint(&cw, sent);
        memmove(out + cw.len, out + 3, w.len - 3);
        memcpy(out, cnt, cw.len);
        rupx_node_send(n, p, RUPX_MSG_HEADERS, out, cw.len + w.len - 3);
    }
    free(out);
}

void rupx_sync_request_blocks(rupx_node *n, rupx_peer *p) {
    rupx_node_entry *want[BLOCKS_PER_REQUEST], *e = n->cs.best_header;
    uint8_t buf[1 + BLOCKS_PER_REQUEST * 33];
    size_t k = 0, i;
    uint64_t now = n->now();
    /* Blocks only into a full node, and only from a FULL peer (§6.4 services). */
    if (n->light || !(p->services & 1) || !rupx_node_is_live(n, p)) return;
    /* Lowest missing blocks on the best-header branch (everything above where it meets the active
     * chain), not already in flight. Blocks above a gap may already have data, so walk the whole
     * branch rather than stopping at the first block that has it. */
    for (; e && rupx_cs_at(&n->cs, e->ce.height) != e; e = (rupx_node_entry *)e->ce.prev) {
        if (e->status & RUPX_ENTRY_DATA) continue;
        if (e->requested_at && now < e->requested_at + REQUEST_TIMEOUT) continue;
        if (k < BLOCKS_PER_REQUEST) {
            want[k++] = e;
        } else {
            memmove(want, want + 1, (BLOCKS_PER_REQUEST - 1) * sizeof want[0]);
            want[BLOCKS_PER_REQUEST - 1] = e;
        }
    }
    if (k == 0) return;
    buf[0] = (uint8_t)k;
    for (i = 0; i < k; i++) { /* want[] runs high → low; request low → high */
        buf[1 + i * 33] = 2;
        memcpy(buf + 2 + i * 33, want[k - 1 - i]->ce.hash, 32);
        want[k - 1 - i]->requested_at = now;
    }
    rupx_node_send(n, p, RUPX_MSG_GETDATA, buf, 1 + k * 33);
}

/* SC-011: show initial-sync progress (at most every 10 s, only while far behind). */
static void sync_progress(rupx_node *n) {
    static uint64_t last_t, last_count;
    uint64_t now = n->now();
    rupx_node_entry *best = n->cs.best_header;
    if (!best || now < last_t + 10) return;
    if (last_t && n->cs.headers_verified > last_count)
        printf("rupxd: headers %u verified (%llu/s on %u threads)\n", best->ce.height,
               (unsigned long long)((n->cs.headers_verified - last_count) / (now - last_t)), n->cs.verify_threads);
    fflush(stdout);
    last_t = now;
    last_count = n->cs.headers_verified;
}

void rupx_sync_on_headers(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len) {
    rupx_reader r;
    uint64_t count;
    rupx_node_entry *e = NULL;
    static const uint8_t *hdrs[MAX_HEADERS], *auxs[MAX_HEADERS];
    static size_t alens[MAX_HEADERS];
    uint64_t i;
    rupx_reader_init(&r, pl, len);
    if (rupx_read_varint(&r, &count) || count > MAX_HEADERS) {
        rupx_node_misbehave(n, p, 20);
        return;
    }
    for (i = 0; i < count; i++)
        if (rupx_cs_read_wire_header(&r, &hdrs[i], &auxs[i], &alens[i])) break;
    if (i < count || rupx_reader_remaining(&r)) {
        rupx_node_misbehave(n, p, 20);
        return;
    }
    {
        size_t kept;
        int err = rupx_cs_accept_headers(&n->cs, hdrs, auxs, alens, (size_t)count, &kept, &e);
        if (err && getenv("RUPXD_DEBUG")) fprintf(stderr, "headers from %s: %zu kept, %s\n", p->addr, kept, rupx_err_name(err));
        sync_progress(n);
        if (err == RUPX_ERR_BAD_PREV) { /* we are on a different branch: ask again from our tip */
            rupx_sync_send_getheaders(n, p, rupx_cs_tip(&n->cs));
            return;
        }
        if (err && err != RUPX_ERR_TIME_TOO_NEW) { /* TIME_TOO_NEW: our clock may lag; no penalty */
            rupx_node_misbehave(n, p, RUPX_BAN_SCORE);
            return;
        }
        if (err) e = NULL; /* stopped early: ask again later rather than racing ahead */
    }
    if (count == MAX_HEADERS && e) rupx_sync_send_getheaders(n, p, e);
    rupx_sync_request_blocks(n, p);
}

void rupx_sync_on_block(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len) {
    rupx_node_entry *e, *old_tip = rupx_cs_tip(&n->cs);
    int err = rupx_cs_accept_block(&n->cs, pl, len, &e);
    if (getenv("RUPXD_DEBUG")) fprintf(stderr, "block from %s: %s (tip %u)\n", p->addr, rupx_err_name(err), n->cs.tip_height);
    if (err == RUPX_OK) {
        if (rupx_cs_tip(&n->cs) != old_tip) rupx_node_relay_inv(n, p, 2, rupx_cs_tip(&n->cs)->ce.hash);
        rupx_sync_request_blocks(n, p);
        return;
    }
    if (err == RUPX_ERR_BAD_PREV) {
        rupx_sync_send_getheaders(n, p, rupx_cs_tip(&n->cs));
    } else if (err != RUPX_ERR_TIME_TOO_NEW && err != RUPX_ERR_IO) {
        rupx_node_misbehave(n, p, RUPX_BAN_SCORE);
    }
}
