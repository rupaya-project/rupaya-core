/* T099, T102, T103: arrangement templates against the reference vectors (every spend path runs in
 * the VM, every script is recognised and rebuilt byte for byte, every valid witness is rebuilt by
 * rupx_tpl_witness), the arrangement key and v1/v2 addresses, and partially-signed transactions. */
#include "keys.h"
#include "pst.h"
#include "rupx/error.h"
#include "rupx/hash.h"
#include "rupx/schnorr.h"
#include "rupx/vm.h"
#include "rupx_test.h"
#include "templates.h"
#include "vectors.h"

#include <stdlib.h>

static rupx_vm_workspace ws;

typedef struct {
    int total, ok, rebuilt;
} counts;

typedef struct {
    const uint8_t *keys[RUPX_TPL_MAX_KEYS];
    const uint8_t *sigs[RUPX_TPL_MAX_KEYS];
    size_t n;
} sigmap;

static const uint8_t *map_lookup(void *ctx, const uint8_t pk[32]) {
    sigmap *m = ctx;
    size_t i;
    for (i = 0; i < m->n; i++)
        if (memcmp(m->keys[i], pk, 32) == 0) return m->sigs[i];
    return NULL;
}

/* Read the witness items of a §2.1 witness. */
static size_t items_of(const uint8_t *w, size_t len, const uint8_t **item, size_t *ilen, size_t cap) {
    rupx_reader r;
    uint64_t n, i;
    rupx_reader_init(&r, w, len);
    if (rupx_read_varint(&r, &n) || n > cap) return 0;
    for (i = 0; i < n; i++)
        if (rupx_read_bytes(&r, 10000, &item[i], &ilen[i])) return 0;
    return (size_t)n;
}

static int check_arrangement(const rupx_vector *v, void *p) {
    counts *c = p;
    rupx_reader r;
    rupx_vm_ctx ctx;
    uint64_t locktime, sequence;
    uint8_t sighash[32], again[RUPX_TPL_MAX_SCRIPT], wbuf[4096];
    const uint8_t *item[32], *script;
    size_t ilen[32], n, slen, i;
    rupx_tpl t;
    int err, path;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_varint(&r, &locktime);
    rupx_read_varint(&r, &sequence);
    rupx_read_raw(&r, sighash, 32);
    ctx.sighash = sighash;
    ctx.locktime = locktime;
    ctx.sequence = (uint32_t)sequence;
    err = rupx_vm_run(&ws, &ctx, v->input + r.pos, rupx_reader_remaining(&r));
    c->total++;
    if (v->error ? strcmp(rupx_err_name(err), v->error) != 0 : err != RUPX_OK) {
        fprintf(stderr, "%s: expected %s got %s\n", v->name, v->error ? v->error : "OK", rupx_err_name(err));
        rupx_test_failures++;
    }
    rupx_test_checks++;
    if (!v->error) c->ok++;

    /* The script is recognised, and rebuilding it from its fields gives the same bytes. */
    n = items_of(v->input + r.pos, rupx_reader_remaining(&r), item, ilen, 32);
    RUPX_CHECK(n > 0);
    if (n == 0) return 0;
    script = item[n - 1];
    slen = ilen[n - 1];
    RUPX_CHECK_EQ_INT(rupx_tpl_parse(script, slen, &t), RUPX_OK);
    RUPX_CHECK_EQ_INT((long)rupx_tpl_script(&t, again, sizeof again), (long)slen);
    RUPX_CHECK(memcmp(again, script, slen) == 0);
    if (v->error) return 0;

    /* A valid witness is exactly what rupx_tpl_witness builds from its signatures. */
    {
        sigmap m;
        const uint8_t(*keys)[32];
        size_t needed, nk;
        const uint8_t *top = item[n - 2];
        rupx_writer w;
        if (t.kind == RUPX_TPL_JOINT) path = RUPX_PATH_JOINT;
        else if (t.kind == RUPX_TPL_INHERIT) path = ilen[n - 2] ? RUPX_PATH_OWNER : RUPX_PATH_HEIRS;
        else path = ilen[n - 2] ? RUPX_PATH_CLAIM : RUPX_PATH_REFUND;
        (void)top;
        nk = rupx_tpl_signers(&t, path, &keys, &needed);
        m.n = nk;
        for (i = 0; i < nk; i++) { /* slots are last key first */
            m.keys[i] = keys[i];
            m.sigs[i] = ilen[nk - 1 - i] == 64 ? item[nk - 1 - i] : NULL;
        }
        RUPX_CHECK_EQ_INT((long)rupx_tpl_sequence(&t, path), path == RUPX_PATH_HEIRS ? (long)sequence : 0L);
        RUPX_CHECK_EQ_INT((long)rupx_tpl_locktime(&t, path), path == RUPX_PATH_REFUND ? (long)t.locktime : 0L);
        rupx_writer_init(&w, wbuf, sizeof wbuf);
        RUPX_CHECK_EQ_INT(rupx_tpl_witness(&t, path, script, slen, map_lookup, &m, path == RUPX_PATH_CLAIM ? item[1] : NULL, &w),
                          RUPX_OK);
        RUPX_CHECK_EQ_INT((long)w.len, (long)rupx_reader_remaining(&r));
        RUPX_CHECK(w.len == rupx_reader_remaining(&r) && memcmp(wbuf, v->input + r.pos, w.len) == 0);
        RUPX_CHECK(w.len <= rupx_tpl_witness_bound(&t, path, slen));
        c->rebuilt++;
    }
    return 0;
}

RUPX_TEST(test_arrangement_vectors) {
    counts c = {0, 0, 0};
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/scripts_arrangements.hex", check_arrangement, &c), 31);
    printf("arrangement vectors: %d total, %d valid (all rebuilt: %d)\n", c.total, c.ok, c.rebuilt);
    RUPX_CHECK_EQ_INT(c.total, 31);
    RUPX_CHECK_EQ_INT(c.rebuilt, c.ok);
}

static int check_addr(const rupx_vector *v, void *p) {
    rupx_wallet_keys k;
    rupx_tpl t;
    rupx_dest d;
    uint8_t script[RUPX_TPL_MAX_SCRIPT], h[32];
    char ka[RUPX_ADDRESS_MAX], sa[RUPX_ADDRESS_MAX];
    size_t kl, slen;
    int *n = p;
    if (strcmp(v->name, "pq_key") == 0) { /* §7.4 version 3: input = SLH-DSA key, expected = key || address */
        char pa[RUPX_ADDRESS_MAX];
        RUPX_CHECK_EQ_INT(rupx_pqaddr_encode(RUPX_NET_REGTEST, v->input, pa, sizeof pa), RUPX_OK);
        RUPX_CHECK(strlen(pa) == v->expected_len - 32 && memcmp(pa, v->expected + 32, strlen(pa)) == 0);
        RUPX_CHECK(rupx_dest_decode(RUPX_NET_REGTEST, pa, &d) == RUPX_OK && d.kind == RUPX_DEST_PQ &&
                   memcmp(d.payload, v->input, 32) == 0);
        RUPX_CHECK(rupx_dest_decode(RUPX_NET_TESTNET, pa, &d) == RUPX_ERR_BAD_ADDRESS);
        RUPX_CHECK_EQ_INT(rupx_dest_output_type(RUPX_DEST_PQ), RUPX_PAY_PQ);
        (*n)++;
        return 0;
    }
    if (strncmp(v->name, "deposit_", 8) == 0) { /* §7.5 deposit key: input = entropy || u32 LE index */
        uint8_t sk[32], x[32], sx[32];
        uint32_t i = (uint32_t)v->input[32] | (uint32_t)v->input[33] << 8 | (uint32_t)v->input[34] << 16 |
                     (uint32_t)v->input[35] << 24;
        RUPX_CHECK_EQ_INT(rupx_keys_from_entropy(v->input, &k), RUPX_OK);
        RUPX_CHECK_EQ_INT(rupx_keys_deposit(&k, i, sk, x), RUPX_OK);
        RUPX_CHECK_EQ_BYTES(sk, v->expected, 32);
        RUPX_CHECK_EQ_BYTES(x, v->expected + 32, 32);
        RUPX_CHECK_EQ_INT(rupx_keyaddr_encode(RUPX_NET_REGTEST, x, ka, sizeof ka), RUPX_OK);
        RUPX_CHECK(strlen(ka) == v->expected_len - 64 && memcmp(ka, v->expected + 64, strlen(ka)) == 0);
        RUPX_CHECK(rupx_dest_decode(RUPX_NET_REGTEST, ka, &d) == RUPX_OK && d.kind == RUPX_DEST_KEY &&
                   memcmp(d.payload, x, 32) == 0);
        RUPX_CHECK_EQ_INT(rupx_keys_swap(&k, i, sk, sx), RUPX_OK);
        RUPX_CHECK(memcmp(sx, x, 32) != 0);
        rupx_keys_wipe(&k);
        (*n)++;
        return 0;
    }
    if (strncmp(v->name, "swap_", 5) == 0) { /* §7.2 swap key: input = entropy || u32 LE index */
        uint8_t sk[32], x[32];
        uint32_t i = (uint32_t)v->input[32] | (uint32_t)v->input[33] << 8 | (uint32_t)v->input[34] << 16 |
                     (uint32_t)v->input[35] << 24;
        RUPX_CHECK_EQ_INT(rupx_keys_from_entropy(v->input, &k), RUPX_OK);
        RUPX_CHECK_EQ_INT(rupx_keys_swap(&k, i, sk, x), RUPX_OK);
        RUPX_CHECK_EQ_BYTES(sk, v->expected, 32);
        RUPX_CHECK_EQ_BYTES(x, v->expected + 32, 32);
        RUPX_CHECK(memcmp(x, k.arrange_x, 32) != 0);
        rupx_keys_wipe(&k);
        (*n)++;
        return 0;
    }
    kl = strlen((const char *)v->expected + 64);
    RUPX_CHECK_EQ_INT(rupx_keys_from_entropy(v->input, &k), RUPX_OK);
    RUPX_CHECK_EQ_BYTES(k.arrange, v->expected, 32);
    RUPX_CHECK_EQ_BYTES(k.arrange_x, v->expected + 32, 32);
    RUPX_CHECK_EQ_INT(rupx_keyaddr_encode(RUPX_NET_REGTEST, k.arrange_x, ka, sizeof ka), RUPX_OK);
    RUPX_CHECK(strlen(ka) == kl && memcmp(ka, v->expected + 64, kl) == 0);
    memset(&t, 0, sizeof t);
    t.kind = RUPX_TPL_JOINT;
    t.k = t.n = 1;
    memcpy(t.keys[0], k.arrange_x, 32);
    slen = rupx_tpl_script(&t, script, sizeof script);
    rupx_script_hash(script, slen, h);
    RUPX_CHECK_EQ_INT(rupx_scriptaddr_encode(RUPX_NET_REGTEST, h, sa, sizeof sa), RUPX_OK);
    RUPX_CHECK(strlen(sa) == v->expected_len - 64 - kl - 1 && memcmp(sa, v->expected + 64 + kl + 1, strlen(sa)) == 0);
    /* Both decode back to what they pay; the wrong network does not. */
    RUPX_CHECK(rupx_dest_decode(RUPX_NET_REGTEST, ka, &d) == RUPX_OK && d.kind == RUPX_DEST_KEY &&
               memcmp(d.payload, k.arrange_x, 32) == 0);
    RUPX_CHECK(rupx_dest_decode(RUPX_NET_REGTEST, sa, &d) == RUPX_OK && d.kind == RUPX_DEST_SCRIPT &&
               memcmp(d.payload, h, 32) == 0);
    RUPX_CHECK(rupx_dest_decode(RUPX_NET_TESTNET, ka, &d) == RUPX_ERR_BAD_ADDRESS);
    rupx_keys_wipe(&k);
    (*n)++;
    return 0;
}

RUPX_TEST(test_addresses) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/wallet_addrs.hex", check_addr, &n), 11);
    RUPX_CHECK_EQ_INT(n, 11);
}

RUPX_TEST(test_parse_rejects) {
    rupx_tpl t;
    uint8_t s[RUPX_TPL_MAX_SCRIPT];
    size_t n;
    memset(&t, 0, sizeof t);
    t.kind = RUPX_TPL_JOINT;
    t.k = 3;
    t.n = 2;
    RUPX_CHECK_EQ_INT((long)rupx_tpl_script(&t, s, sizeof s), 0L); /* k > n */
    t.k = 2;
    n = rupx_tpl_script(&t, s, sizeof s);
    RUPX_CHECK(n > 0);
    RUPX_CHECK_EQ_INT(rupx_tpl_parse(s, n - 1, &t), RUPX_ERR_SCRIPT_HASH); /* truncated */
    s[n - 2] = 0x60;                                                       /* k = 16 > n */
    RUPX_CHECK_EQ_INT(rupx_tpl_parse(s, n, &t), RUPX_ERR_SCRIPT_HASH);
    memset(&t, 0, sizeof t);
    t.kind = RUPX_TPL_INHERIT;
    t.k = t.n = 1;
    t.csv = 1u << 23; /* not a §2.4 bit */
    RUPX_CHECK_EQ_INT((long)rupx_tpl_script(&t, s, sizeof s), 0L);
}

/* A 2-of-3 joint account spent by PST: one signature is not enough, two are; tampering is caught. */
RUPX_TEST(test_pst_joint) {
    uint8_t sk[4][32], pk[4][32], script[RUPX_TPL_MAX_SCRIPT], msg[32] = {0}, sig[64], *ser, *raw;
    size_t slen, len, rlen, n_signed, i;
    uint64_t fee;
    rupx_tpl t;
    static rupx_pst a, b, c;
    rupx_pst_coin coin[2];
    rupx_pst_out out;
    for (i = 0; i < 4; i++) {
        memset(sk[i], (int)(0x31 + i), 32);
        rupx_schnorr_sign(sig, pk[i], msg, sk[i], NULL);
    }
    memset(&t, 0, sizeof t);
    t.kind = RUPX_TPL_JOINT;
    t.k = 2;
    t.n = 3;
    memcpy(t.keys, pk, 3 * 32);
    slen = rupx_tpl_script(&t, script, sizeof script);
    memset(coin, 0, sizeof coin);
    coin[0].txid[0] = 1;
    coin[0].amount = 50000000;
    coin[1].txid[0] = 2;
    coin[1].index = 3;
    coin[1].amount = 25000000;
    out.amount = 60000000;
    out.type = RUPX_PAY_KEY;
    memcpy(out.payload, pk[3], 32);
    RUPX_CHECK_EQ_INT(rupx_pst_build(&a, script, slen, RUPX_PATH_JOINT, NULL, coin, 2, &out, 1, NULL, 20, 1000, &fee), RUPX_OK);
    RUPX_CHECK(fee > 0 && fee < 15000000);
    RUPX_CHECK_EQ_INT((long)rupx_pst_missing(&a), 4L); /* 2 per input */
    RUPX_CHECK_EQ_INT(rupx_pst_build(&c, script, slen, RUPX_PATH_OWNER, NULL, coin, 2, &out, 1, NULL, 20, 1000, &fee),
                      RUPX_ERR_RANGE); /* no such path on a joint account */

    /* An outsider's key signs nothing. */
    RUPX_CHECK_EQ_INT(rupx_pst_sign(&a, sk[3], &n_signed), RUPX_OK);
    RUPX_CHECK_EQ_INT((long)n_signed, 0L);
    /* Signer 1 signs; the PST travels as bytes; signer 3 signs their own copy. */
    RUPX_CHECK_EQ_INT(rupx_pst_sign(&a, sk[0], &n_signed), RUPX_OK);
    RUPX_CHECK_EQ_INT((long)n_signed, 2L);
    RUPX_CHECK_EQ_INT(rupx_pst_finalize(&a, &raw, &rlen), RUPX_ERR_INVALID_SIG); /* one is not enough */
    RUPX_CHECK_EQ_INT(rupx_pst_serialize(&a, &ser, &len), RUPX_OK);
    if (getenv("RUPX_DUMP_PST")) { /* a real PST to seed tests/fuzz/corpus/fuzz_pst */
        FILE *f = fopen(getenv("RUPX_DUMP_PST"), "wb");
        if (f) { fwrite(ser, 1, len, f); fclose(f); }
    }
    RUPX_CHECK_EQ_INT(rupx_pst_parse(&b, ser, len), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_pst_sign(&b, sk[2], &n_signed), RUPX_OK);
    RUPX_CHECK_EQ_INT((long)rupx_pst_missing(&b), 0L);
    /* A forged signature in transit is refused on parse. */
    ser[len - 1] ^= 1;
    RUPX_CHECK_EQ_INT(rupx_pst_parse(&c, ser, len), RUPX_ERR_INVALID_SIG);
    free(ser);
    /* Combining signer 3's copy into signer 1's gives the full set; finalize; every input runs clean. */
    RUPX_CHECK_EQ_INT(rupx_pst_combine(&a, &b), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_pst_finalize(&a, &raw, &rlen), RUPX_OK);
    {
        static rupx_txin in[4];
        static rupx_txout o[4];
        rupx_txout spent[2];
        rupx_tx tx;
        RUPX_CHECK_EQ_INT(rupx_tx_parse(&tx, raw, rlen, in, 4, o, 4), RUPX_OK);
        RUPX_CHECK_EQ_INT((long)tx.n_out, 2L); /* payment + change back to the joint account */
        RUPX_CHECK(o[1].type == RUPX_PAY_SCRIPT && memcmp(o[1].payload, a.in[0].payload, 32) == 0);
        RUPX_CHECK(o[0].amount + o[1].amount + fee == 75000000);
        for (i = 0; i < 2; i++) {
            spent[i].amount = coin[i].amount;
            spent[i].type = RUPX_PAY_SCRIPT;
            spent[i].payload = a.in[0].payload;
            spent[i].payload_len = 32;
        }
        for (i = 0; i < 2; i++) {
            uint8_t sh[32];
            rupx_vm_ctx ctx;
            rupx_sighash(&tx, spent, i, sh);
            ctx.sighash = sh;
            ctx.locktime = tx.locktime;
            ctx.sequence = in[i].sequence;
            RUPX_CHECK_EQ_INT(rupx_vm_run(&ws, &ctx, in[i].witness, in[i].witness_len), RUPX_OK);
        }
        RUPX_CHECK(rlen - tx.base_len <= 2 * rupx_tpl_witness_bound(&t, RUPX_PATH_JOINT, slen));
    }
    free(raw);
    rupx_pst_free(&a);
    rupx_pst_free(&b);
}

/* HTLC: the claim carries the preimage and needs no lock; the refund sets the locktime. */
RUPX_TEST(test_pst_htlc) {
    uint8_t sk[2][32], pk[2][32], msg[32] = {0}, sig[64], pre[32], script[RUPX_TPL_MAX_SCRIPT], *raw;
    size_t slen, rlen, n_signed;
    uint64_t fee;
    rupx_tpl t;
    static rupx_pst p;
    rupx_pst_coin coin;
    rupx_pst_out out;
    static rupx_txin in[2];
    static rupx_txout o[2];
    rupx_tx tx;
    memset(sk[0], 0x51, 32);
    memset(sk[1], 0x52, 32);
    rupx_schnorr_sign(sig, pk[0], msg, sk[0], NULL);
    rupx_schnorr_sign(sig, pk[1], msg, sk[1], NULL);
    memset(pre, 0x77, 32);
    memset(&t, 0, sizeof t);
    t.kind = RUPX_TPL_HTLC;
    rupx_sha256(pre, 32, t.hash);
    memcpy(t.recipient, pk[0], 32);
    memcpy(t.refund, pk[1], 32);
    t.locktime = 500;
    slen = rupx_tpl_script(&t, script, sizeof script);
    memset(&coin, 0, sizeof coin);
    coin.txid[0] = 9; /* all-zero would be a coinbase reference */
    coin.amount = 10000000;
    out.amount = 0;
    out.type = RUPX_PAY_KEY;
    memcpy(out.payload, pk[0], 32);
    RUPX_CHECK_EQ_INT(rupx_pst_build(&p, script, slen, RUPX_PATH_CLAIM, NULL, &coin, 1, NULL, 0, &out, 20, 1000, &fee),
                      RUPX_ERR_RANGE); /* a claim needs the preimage */
    RUPX_CHECK_EQ_INT(rupx_pst_build(&p, script, slen, RUPX_PATH_CLAIM, pre, &coin, 1, NULL, 0, &out, 20, 1000, &fee), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_pst_sign(&p, sk[1], &n_signed), RUPX_OK); /* the refund key cannot claim */
    RUPX_CHECK_EQ_INT((long)n_signed, 0L);
    RUPX_CHECK_EQ_INT(rupx_pst_sign(&p, sk[0], &n_signed), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_pst_finalize(&p, &raw, &rlen), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_tx_parse(&tx, raw, rlen, in, 2, o, 2), RUPX_OK);
    RUPX_CHECK(tx.locktime == 0 && in[0].n_items == 4);
    RUPX_CHECK(tx.n_out == 1 && o[0].type == RUPX_PAY_KEY && o[0].amount + fee == 10000000); /* swept to the key */
    free(raw);
    rupx_pst_free(&p);
    RUPX_CHECK_EQ_INT(rupx_pst_build(&p, script, slen, RUPX_PATH_REFUND, NULL, &coin, 1, NULL, 0, &out, 20, 1000, &fee), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_pst_sign(&p, sk[1], &n_signed), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_pst_finalize(&p, &raw, &rlen), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_tx_parse(&tx, raw, rlen, in, 2, o, 2), RUPX_OK);
    RUPX_CHECK(tx.locktime == 500 && in[0].n_items == 3);
    free(raw);
    rupx_pst_free(&p);
}

int main(void) {
    RUPX_RUN(test_arrangement_vectors);
    RUPX_RUN(test_addresses);
    RUPX_RUN(test_parse_rejects);
    RUPX_RUN(test_pst_joint);
    RUPX_RUN(test_pst_htlc);
    return RUPX_TEST_RESULT();
}
