/* T084 / SC-003: with every node cut off, a payment is signed and handed to the payee (as a QR code
 * or file would). When the payee reconnects to one miner, the payment confirms within 10 minutes. */
#include "common.h"

static int confirmed(void *ctx) {
    const uint8_t *raw = ((const uint8_t *const *)ctx)[0];
    size_t len = *((const size_t *const *)ctx)[1];
    return coin_exists(&nodes[2], raw, len);
}

static void miner_tick(void *ctx) { /* node 0 finds a block every 2 virtual minutes */
    (void)ctx;
    if (sim_now % 120 == 0) sim_mine(&nodes[0], pk);
}

int main(void) {
    uint8_t cb1[32], pay[256], id[32];
    size_t len;
    const void *ctx[2];
    int failures = 0;
    long t;
    setup(3); /* 0 = miner, 1 = payer, 2 = payee */
    base_chain(183);
    sim_coinbase_txid(&nodes[0], 1, cb1);
    mesh(0, 3, 0); /* everyone offline */
    len = sim_spend(sk, pk, cb1, 0, REWARD, 5000, pay);           /* signed on the payer's device */
    CHECK(rupx_mempool_accept(&nodes[2].mp, pay, len, id) == RUPX_OK); /* imported by the payee, offline */
    sim_now += 6 * 3600;                                           /* hours later ... */
    sim_link(2, 0, 1);                                             /* ... the payee reaches the miner */
    sim_reconnect(&nodes[2], 2, &nodes[0], 0);
    ctx[0] = pay;
    ctx[1] = &len;
    t = sim_run(ptrs, n_nodes, 3600, confirmed, (void *)ctx, miner_tick, NULL);
    printf("confirmed %ld virtual seconds after reconnecting\n", t);
    CHECK(t >= 0 && t <= 600); /* SC-003 */
    teardown();
    printf("%s\n", failures ? "FAILED" : "offline settle scenario OK");
    return failures != 0;
}
