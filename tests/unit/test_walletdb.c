/* T066: encrypted wallet file round trip, wrong passphrase, tampering, no plaintext on disk. */
#define _POSIX_C_SOURCE 200809L
#include "rupx/block.h"
#include "rupx/error.h"
#include "scan.h"
#include "rupx_test.h"
#include "send.h"
#include "wallet.h"

#include <stdlib.h>
#include <unistd.h>

static char path[300];

RUPX_TEST(test_round_trip_and_tamper) {
    rupx_wallet w, r;
    uint8_t ent[32], file[8192];
    rupx_wcoin *c;
    rupx_whist *h;
    FILE *f;
    size_t n, i;
    memset(ent, 0x5a, 32);
    RUPX_CHECK_EQ_INT(rupx_wallet_init(&w, RUPX_NET_REGTEST, ent, 7), RUPX_OK);
    c = rupx_wallet_add_coin(&w);
    memset(c->txid, 0x11, 32);
    c->index = 3; c->amount = 123456789; c->height = 9; c->state = RUPX_COIN_UNSPENT;
    h = rupx_wallet_add_hist(&w);
    memset(h->txid, 0x22, 32);
    h->state = RUPX_PAY_SEEN; h->delta = -5000; h->raw = malloc(4); memcpy(h->raw, "abcd", 4); h->raw_len = 4;
    RUPX_CHECK_EQ_INT(rupx_wallet_save(&w, path, "correct horse"), RUPX_OK);

    RUPX_CHECK_EQ_INT(rupx_wallet_load(&r, path, "correct horse"), RUPX_OK);
    RUPX_CHECK(memcmp(r.keys.spend, w.keys.spend, 32) == 0 && r.birth_height == 7);
    RUPX_CHECK(r.n_coins == 1 && r.coins[0].amount == 123456789 && r.coins[0].index == 3);
    RUPX_CHECK(r.n_hist == 1 && r.hist[0].delta == -5000 && r.hist[0].raw_len == 4 && memcmp(r.hist[0].raw, "abcd", 4) == 0);
    /* No savings: saved in the old format, loads with none. */
    RUPX_CHECK(r.pq_next == 0 && r.pq_used == 0 && r.n_pq == 0 && r.pq_pk == NULL);
    rupx_wallet_free(&r);

    RUPX_CHECK_EQ_INT(rupx_wallet_load(&r, path, "wrong"), RUPX_ERR_BAD_PASSPHRASE);

    /* The entropy never appears in the file. */
    f = fopen(path, "rb");
    n = fread(file, 1, sizeof file, f);
    fclose(f);
    for (i = 0; i + 32 <= n; i++) RUPX_CHECK(memcmp(file + i, w.keys.entropy, 32) != 0);
    /* Flip one ciphertext byte, then one header byte (authenticated data): both rejected. */
    file[60] ^= 1;
    f = fopen(path, "wb"); fwrite(file, 1, n, f); fclose(f);
    RUPX_CHECK_EQ_INT(rupx_wallet_load(&r, path, "correct horse"), RUPX_ERR_BAD_PASSPHRASE);
    file[60] ^= 1;
    file[8] ^= 2; /* network byte */
    f = fopen(path, "wb"); fwrite(file, 1, n, f); fclose(f);
    RUPX_CHECK(rupx_wallet_load(&r, path, "correct horse") != RUPX_OK);
    rupx_wallet_free(&w);
}

RUPX_TEST(test_walletdb_savings_roundtrip) {
    rupx_wallet w, r;
    uint8_t ent[32];
    rupx_wcoin *c;
    uint32_t i;
    memset(ent, 7, 32);
    RUPX_CHECK_EQ_INT(rupx_wallet_init(&w, RUPX_NET_REGTEST, ent, 0), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_pq_extend(&w, 3), RUPX_OK);
    w.pq_next = 2;
    w.pq_used = 1;
    c = rupx_wallet_add_coin(&w);
    c->kind = RUPX_COIN_PQ; c->amount = 5000; c->tweak[0] = 1;
    memcpy(c->x, w.pq_pk[1], 32);
    RUPX_CHECK_EQ_INT(rupx_wallet_save(&w, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_load(&r, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(r.pq_next, 2);
    RUPX_CHECK_EQ_INT(r.pq_used, 1);
    RUPX_CHECK_EQ_INT(r.n_pq, 3);
    RUPX_CHECK(rupx_wallet_pq_find(&r, w.pq_pk[2], &i) && i == 2);
    RUPX_CHECK_EQ_INT(r.coins[0].kind, RUPX_COIN_PQ);
    {
        uint64_t sp, pe;
        RUPX_CHECK_EQ_INT(rupx_wallet_balance(&r, 1000, RUPX_POCKET_SAVINGS, &sp, &pe), 5000);
        RUPX_CHECK_EQ_INT(rupx_wallet_balance(&r, 1000, RUPX_POCKET_SPENDING, &sp, &pe), 0);
    }
    /* Gap limit: pq_next inside pq_used + 20, else the lowest unpaid key pq_used. */
    RUPX_CHECK_EQ_INT(rupx_wallet_pq_issue_index(&r), 2);
    r.pq_next = 1 + RUPX_PQ_GAP;
    RUPX_CHECK_EQ_INT(rupx_wallet_pq_issue_index(&r), 1);
    rupx_wallet_free(&r);
    /* Corrupt: more keys paid than handed out. */
    w.pq_used = 3;
    RUPX_CHECK_EQ_INT(rupx_wallet_save(&w, path, "pw"), RUPX_OK);
    RUPX_CHECK(rupx_wallet_load(&r, path, "pw") != RUPX_OK);
    rupx_wallet_free(&w);
    rupx_wallet_free(&r);
}

/* Desktop wallet: a watch-only wallet made from a real one keeps only public savings keys. The loader
 * refuses a watch file whose seed field is not all zero, so loading it back proves none was saved;
 * the normal loader (every signing command) refuses it outright. */
RUPX_TEST(test_watch_holds_no_secret) {
    rupx_wallet w, r;
    uint8_t ent[32], zero[sizeof r.keys];
    uint32_t i;
    memset(ent, 0x3c, 32);
    memset(zero, 0, sizeof zero);
    RUPX_CHECK_EQ_INT(rupx_wallet_init(&w, RUPX_NET_REGTEST, ent, 0), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_pq_extend(&w, 3), RUPX_OK);
    w.pq_next = 1;
    w.watch_only = 1; /* keys still set in memory: the save must not write them */
    RUPX_CHECK_EQ_INT(rupx_wallet_save(&w, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_load(&r, path, "pw"), RUPX_ERR_BAD_CONFIG);
    RUPX_CHECK_EQ_INT(rupx_wallet_load_watch(&r, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(r.watch_only, 1);
    /* Only the mining public key survives (so the desktop can mine for the phone); every secret is zero. */
    RUPX_CHECK(memcmp(r.keys.mining_x, w.keys.mining_x, 32) == 0);
    memset(r.keys.mining_x, 0, 32);
    RUPX_CHECK(memcmp(&r.keys, zero, sizeof zero) == 0);
    RUPX_CHECK_EQ_INT(r.n_pq, 3);
    RUPX_CHECK(rupx_wallet_pq_find(&r, w.pq_pk[2], &i) && i == 2);
    /* It cannot derive more keys: it has no seed. */
    RUPX_CHECK(rupx_wallet_pq_extend(&r, 4) != RUPX_OK);
    RUPX_CHECK_EQ_INT(r.n_pq, 3);
    rupx_wallet_free(&r);
    /* A normal wallet still loads with the normal loader and the watch loader alike. */
    w.watch_only = 0;
    RUPX_CHECK_EQ_INT(rupx_wallet_save(&w, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_load_watch(&r, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(r.watch_only, 0);
    RUPX_CHECK(memcmp(r.keys.entropy, ent, 32) == 0);
    rupx_wallet_free(&r);
    rupx_wallet_free(&w);
}

/* §7.2: swap keys are fresh, survive a save, and a restored wallet (index lost) finds them again. */
RUPX_TEST(test_swap_keys) {
    rupx_wallet w, r;
    uint8_t ent[32], x0[32], x1[32], x2[32], sk[32];
    uint32_t i;
    memset(ent, 0x33, 32);
    RUPX_CHECK_EQ_INT(rupx_wallet_init(&w, RUPX_NET_REGTEST, ent, 0), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_swap_issue(&w, &i, x0), RUPX_OK);
    RUPX_CHECK_EQ_INT(i, 0);
    RUPX_CHECK_EQ_INT(rupx_wallet_swap_issue(&w, &i, x1), RUPX_OK);
    RUPX_CHECK_EQ_INT(i, 1);
    RUPX_CHECK(memcmp(x0, x1, 32) != 0 && memcmp(x0, w.keys.arrange_x, 32) != 0);
    RUPX_CHECK(rupx_wallet_swap_find(&w, x1, &i) && i == 1);
    RUPX_CHECK(!rupx_wallet_swap_find(&w, w.keys.arrange_x, &i));
    RUPX_CHECK_EQ_INT(rupx_wallet_swap_secret(&w, 1, sk), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_save(&w, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_load(&r, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(r.swap_next, 2);
    RUPX_CHECK_EQ_INT(rupx_wallet_swap_issue(&r, &i, x2), RUPX_OK);
    RUPX_CHECK(i == 2 && memcmp(x2, x1, 32) != 0);
    rupx_wallet_free(&r);
    /* Restored from the words: the index is 0 again, the look-ahead finds key 1 and moves past it. */
    RUPX_CHECK_EQ_INT(rupx_wallet_init(&r, RUPX_NET_REGTEST, ent, 0), RUPX_OK);
    RUPX_CHECK(rupx_wallet_swap_find(&r, x1, &i) && i == 1 && r.swap_next == 2);
    RUPX_CHECK_EQ_INT(rupx_wallet_swap_issue(&r, &i, x2), RUPX_OK);
    RUPX_CHECK_EQ_INT(i, 2);
    rupx_wallet_free(&r);
    rupx_wallet_free(&w);
}

/* §7.5: deposit keys are handed out in order, found inside the look-ahead window and not past it,
 * survive a save, and a restore (counters lost) finds a paid key and never hands it out again. */
RUPX_TEST(test_deposit_keys) {
    rupx_wallet w, r;
    uint8_t ent[32], x[32], x2[32], k1002[32], k2003[32], sk[32], sx[32];
    uint32_t i;
    int beyond = 1;
    memset(ent, 0x44, 32);
    RUPX_CHECK_EQ_INT(rupx_wallet_init(&w, RUPX_NET_REGTEST, ent, 0), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_issue(&w, &i, x, &beyond), RUPX_OK);
    RUPX_CHECK(i == 0 && !beyond);
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_issue(&w, &i, x, &beyond), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_issue(&w, &i, x2, &beyond), RUPX_OK);
    RUPX_CHECK(i == 2 && memcmp(x, x2, 32) != 0 && memcmp(x2, w.keys.arrange_x, 32) != 0);
    RUPX_CHECK_EQ_INT(rupx_keys_deposit(&w.keys, 2, sk, sx), RUPX_OK);
    RUPX_CHECK(memcmp(sx, x2, 32) == 0);
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_secret(&w, 2, sk), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_keys_swap(&w.keys, 2, sk, sx), RUPX_OK);
    RUPX_CHECK(memcmp(sx, x2, 32) != 0); /* branch 5, not the swap branch */
    RUPX_CHECK(!rupx_wallet_deposit_find(&w, w.keys.arrange_x, &i));
    RUPX_CHECK(rupx_wallet_deposit_find(&w, x2, &i) && i == 2 && w.deposit_used == 3 && w.deposit_next == 3);
    /* The window is used + 1000: key 1002 is in it, and paying it widens the window to 2002. */
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_key(&w, 1002, k1002), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_key(&w, 2003, k2003), RUPX_OK);
    RUPX_CHECK(rupx_wallet_deposit_find(&w, k1002, &i) && i == 1002 && w.deposit_used == 1003 && w.deposit_next == 1003);
    RUPX_CHECK(!rupx_wallet_deposit_find(&w, k2003, &i)); /* 2003 >= 1003 + 1000 */
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_issue(&w, &i, x, &beyond), RUPX_OK);
    RUPX_CHECK(i == 1003 && !beyond); /* never a paid key */
    w.deposit_next = 2003;
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_issue(&w, &i, x, &beyond), RUPX_OK);
    RUPX_CHECK(i == 2003 && beyond); /* handed out anyway, flagged */
    RUPX_CHECK(rupx_wallet_deposit_find(&w, k2003, &i) && i == 2003); /* handed out keys are always watched */
    RUPX_CHECK_EQ_INT(rupx_wallet_save(&w, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_load(&r, path, "pw"), RUPX_OK);
    RUPX_CHECK(r.deposit_next == 2004 && r.deposit_used == 2004);
    rupx_wallet_free(&r);
    /* Restored from the words: counters are 0; the look-ahead finds key 2 and moves past it. */
    RUPX_CHECK_EQ_INT(rupx_wallet_init(&r, RUPX_NET_REGTEST, ent, 0), RUPX_OK);
    RUPX_CHECK(!rupx_wallet_deposit_find(&r, k2003, &i));
    RUPX_CHECK(rupx_wallet_deposit_find(&r, x2, &i) && i == 2 && r.deposit_next == 3);
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_issue(&r, &i, x, &beyond), RUPX_OK);
    RUPX_CHECK_EQ_INT(i, 3);
    rupx_wallet_free(&r);
    /* A watch-only wallet has no seed: no deposit keys. */
    w.watch_only = 1;
    RUPX_CHECK(!rupx_wallet_deposit_find(&w, x2, &i));
    w.watch_only = 0;
    rupx_wallet_free(&w);
}

/* §7.5: a block paying deposit key 1500 before key 600 credits both (the window widens first). */
RUPX_TEST(test_deposit_scan_order) {
    static uint8_t blk[4096];
    static const uint8_t prev[32] = {1};
    rupx_header_fields hf = {1, prev, 1800000000u, 0x207fffff, 0};
    rupx_wallet w;
    rupx_txout pay[2];
    uint8_t ent[32], k600[32], k1500[32];
    size_t len, n, i;
    uint64_t sum = 0;
    memset(ent, 0x55, 32);
    RUPX_CHECK_EQ_INT(rupx_wallet_init(&w, RUPX_NET_REGTEST, ent, 0), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_key(&w, 600, k600), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_deposit_key(&w, 1500, k1500), RUPX_OK);
    pay[0].amount = 7; pay[0].type = RUPX_PAY_KEY; pay[0].payload = k1500; pay[0].payload_len = 32;
    pay[1].amount = 5; pay[1].type = RUPX_PAY_KEY; pay[1].payload = k600; pay[1].payload_len = 32;
    RUPX_CHECK_EQ_INT(rupx_block_assemble(&hf, 1, pay, 2, NULL, NULL, 0, blk, sizeof blk, &len), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_scan_block(&w, blk, len, 1, NULL, 0), RUPX_OK);
    for (i = n = 0; i < w.n_coins; i++)
        if (w.coins[i].kind == RUPX_COIN_DEPOSIT) { n++; sum += w.coins[i].amount; }
    RUPX_CHECK(n == 2 && sum == 12 && w.deposit_used == 1501 && w.deposit_next == 1501);
    rupx_wallet_free(&w);
}

int main(void) {
    snprintf(path, sizeof path, "%s/rupx_wallet_%d.dat", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    RUPX_RUN(test_round_trip_and_tamper);
    RUPX_RUN(test_walletdb_savings_roundtrip);
    RUPX_RUN(test_watch_holds_no_secret);
    RUPX_RUN(test_swap_keys);
    RUPX_RUN(test_deposit_keys);
    RUPX_RUN(test_deposit_scan_order);
    unlink(path);
    return RUPX_TEST_RESULT();
}
