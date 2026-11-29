/* T085 / FR-024: a brand-new transport (mock 256-byte broadcast-only link) carries headers and
 * transactions between two nodes with rupx-core and rupx-vm untouched; blocks, which do not fit,
 * are not sent; nothing is ever sent on the receive-only side. */
#include "common.h"
#include "rupx/envelope.h"

int main(void) {
    rupx_transport tiny_tx, tiny_rx;
    uint8_t cb1[32], pay[256], id[32];
    size_t len, i;
    int failures = 0, idx_tx, idx_rx;
    rupx_peer *bcast = NULL;
    setup(2);
    base_chain(183);
    tiny_tx.ops = &sim_tiny_ops;
    tiny_rx.ops = &sim_tiny_ops;
    tiny_tx.ops->open(&tiny_tx, "dir=tx");
    tiny_rx.ops->open(&tiny_rx, "dir=rx");
    idx_tx = rupx_node_add_transport(&nodes[0], &tiny_tx);
    idx_rx = rupx_node_add_transport(&nodes[1], &tiny_rx);
    CHECK(idx_tx > 0 && idx_rx > 0);
    sim_link(0, 1, 0); /* from now on the only link is the tiny broadcast */

    sim_coinbase_txid(&nodes[0], 1, cb1);
    len = sim_spend(sk, pk, cb1, 0, REWARD, 5000, pay);
    CHECK(rupx_mempool_accept(&nodes[0].mp, pay, len, id) == RUPX_OK);
    rupx_node_relay_inv(&nodes[0], NULL, 1, id);  /* pushed as TX over the tiny link */
    sim_now += 120;
    CHECK(sim_mine(&nodes[0], pk) == RUPX_OK);    /* pushed as a 1-header HEADERS message */
    sim_run(ptrs, n_nodes, 30, NULL, NULL, NULL, NULL);

    CHECK(rupx_mempool_find(&nodes[1].mp, id) != NULL);                                         /* tx arrived */
    CHECK(memcmp(nodes[1].cs.best_header->ce.hash, rupx_cs_tip(&nodes[0].cs)->ce.hash, 32) == 0); /* header */
    CHECK(nodes[1].cs.tip_height == 183);                                                       /* no block */

    /* The scheduler splits HEADERS to fit, refuses a BLOCK, and never transmits on the rx side. */
    for (i = 0; i < nodes[0].n_peers; i++)
        if (nodes[0].peers[i].transport == (size_t)idx_tx) bcast = &nodes[0].peers[i];
    CHECK(bcast != NULL);
    if (bcast) {
        uint8_t hdrs[1 + 10 * RUPX_HEADER_LEN], blk[RUPX_MAX_BLOCK_SIZE];
        unsigned before = sim_tiny_sent;
        size_t blen;
        hdrs[0] = 10;
        for (i = 0; i < 10; i++) memcpy(hdrs + 1 + i * RUPX_HEADER_LEN, rupx_cs_at(&nodes[0].cs, (uint32_t)(i + 1))->header, RUPX_HEADER_LEN);
        CHECK(rupx_sched_send(&nodes[0], bcast, RUPX_MSG_HEADERS, hdrs, sizeof hdrs) == RUPX_OK);
        printf("10 headers went out as %u tiny frames\n", sim_tiny_sent - before);
        CHECK(sim_tiny_sent - before == 5); /* (256 - 13 - 1) / 89 = 2 headers per frame */
        rupx_cs_read_block(&nodes[0].cs, rupx_cs_tip(&nodes[0].cs), blk, sizeof blk, &blen);
        CHECK(rupx_sched_send(&nodes[0], bcast, RUPX_MSG_BLOCK, blk, blen) == RUPX_ERR_TOO_LONG);
    }
    for (i = 0; i < nodes[1].n_peers; i++)
        if (nodes[1].peers[i].transport == (size_t)idx_rx)
            CHECK(rupx_sched_send(&nodes[1], &nodes[1].peers[i], RUPX_MSG_PING, pay, 8) == RUPX_ERR_IO);
    teardown();
    printf("%s\n", failures ? "FAILED" : "new transport scenario OK");
    return failures != 0;
}
