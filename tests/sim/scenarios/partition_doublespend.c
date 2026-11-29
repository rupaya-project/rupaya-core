/* T083 / SC-004: two halves cut off for 7 virtual days each spend the same coin and keep mining.
 * After reconnection all nodes converge on the most-work chain within 30 minutes, exactly one of
 * the double spends survives, and the losing side's other valid payment re-enters the mempool. */
#include "common.h"

int main(void) {
    uint8_t cb1[32], cb2[32], cb3[32], d1[256], d2[256], w[256], v[256], wid[32], d1id[32];
    size_t ld1, ld2, lw, lv, i;
    int failures = 0, b;
    long t;
    setup(4);
    base_chain(183);
    sim_coinbase_txid(&nodes[0], 1, cb1);
    sim_coinbase_txid(&nodes[0], 2, cb2);
    sim_coinbase_txid(&nodes[0], 3, cb3);

    /* Cut {0,1} from {2,3}. */
    for (i = 0; i < 2; i++) { sim_link((int)i, 2, 0); sim_link((int)i, 3, 0); }
    ld1 = sim_spend(sk, pk, cb1, 0, REWARD, 5000, d1);  /* side A spends coin 1 ... */
    ld2 = sim_spend(sk, pk, cb1, 0, REWARD, 9000, d2);  /* ... and so does side B, differently */
    lw = sim_spend(sk, pk, cb2, 0, REWARD, 5000, w);    /* side A: unrelated valid payment */
    lv = sim_spend(sk, pk, cb3, 0, REWARD, 5000, v);    /* side B: unrelated valid payment */
    sim_txid(w, lw, wid);
    sim_txid(d1, ld1, d1id);
    CHECK(rupx_mempool_accept(&nodes[0].mp, d1, ld1, d1id) == RUPX_OK);
    CHECK(rupx_mempool_accept(&nodes[0].mp, w, lw, wid) == RUPX_OK);
    {
        uint8_t id[32];
        CHECK(rupx_mempool_accept(&nodes[2].mp, d2, ld2, id) == RUPX_OK);
        CHECK(rupx_mempool_accept(&nodes[2].mp, v, lv, id) == RUPX_OK);
    }
    /* Seven days apart: side A mines 3 blocks, side B mines 5 (more work). */
    for (b = 0; b < 5; b++) {
        sim_now += 7 * 86400 / 5;
        if (b < 3) CHECK(sim_mine(&nodes[0], pk) == RUPX_OK);
        CHECK(sim_mine(&nodes[2], pk) == RUPX_OK);
        sim_run(ptrs, n_nodes, 60, NULL, NULL, NULL, NULL);
    }
    CHECK(coin_exists(&nodes[1], d1, ld1));      /* each side saw its own spend confirmed */
    CHECK(coin_exists(&nodes[3], d2, ld2));

    /* Reconnect and re-handshake across the cut. */
    for (i = 0; i < 2; i++) {
        sim_link((int)i, 2, 1);
        sim_link((int)i, 3, 1);
        sim_reconnect(&nodes[i], (int)i, &nodes[2], 2);
        sim_reconnect(&nodes[i], (int)i, &nodes[3], 3);
    }
    t = sim_run(ptrs, n_nodes, 3600, all_synced, NULL, NULL, NULL);
    printf("converged %ld virtual seconds after reconnection at height %u\n", t, nodes[0].cs.tip_height);
    CHECK(t >= 0 && t <= 1800);                                 /* SC-004: within 30 minutes */
    for (i = 0; i < n_nodes; i++) {
        CHECK(coin_exists(&nodes[i], d2, ld2));                 /* the most-work side's spend survives */
        CHECK(!coin_exists(&nodes[i], d1, ld1));                /* exactly one of the two */
        CHECK(coin_exists(&nodes[i], v, lv));
    }
    CHECK(rupx_mempool_find(&nodes[0].mp, wid) != NULL);        /* losing side's valid tx is back */
    CHECK(rupx_mempool_find(&nodes[0].mp, d1id) == NULL);       /* the losing double spend is not */
    teardown();
    printf("%s\n", failures ? "FAILED" : "partition scenario OK");
    return failures != 0;
}
