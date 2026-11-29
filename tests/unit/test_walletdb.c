/* T066: encrypted wallet file round trip, wrong passphrase, tampering, no plaintext on disk. */
#define _POSIX_C_SOURCE 200809L
#include "rupx/error.h"
#include "rupx_test.h"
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

int main(void) {
    snprintf(path, sizeof path, "%s/rupx_wallet_%d.dat", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    RUPX_RUN(test_round_trip_and_tamper);
    unlink(path);
    return RUPX_TEST_RESULT();
}
