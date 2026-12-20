/* T066: encrypted wallet file round trip, wrong passphrase, tampering, no plaintext on disk. */
#define _POSIX_C_SOURCE 200809L
#include "rupx/error.h"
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

int main(void) {
    snprintf(path, sizeof path, "%s/rupx_wallet_%d.dat", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    RUPX_RUN(test_round_trip_and_tamper);
    RUPX_RUN(test_walletdb_savings_roundtrip);
    RUPX_RUN(test_watch_holds_no_secret);
    RUPX_RUN(test_swap_keys);
    unlink(path);
    return RUPX_TEST_RESULT();
}
