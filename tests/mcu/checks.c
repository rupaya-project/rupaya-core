/* T106: run the published vectors with nothing but the freestanding core: no stdio, no malloc, no
 * file system. The same file runs on the host (test_mcu_harness) and on ARM, RISC-V and Xtensa
 * microcontrollers, where its only output is puts_fn (semihosting). */
#include <string.h>

#include "mcu_vectors.h"
#include "rupx/block.h"
#include "rupx/error.h"
#include "rupx/hash.h"
#include "rupx/schnorr.h"
#include "rupx/slhdsa.h"
#include "rupx/tx.h"
#include "rupx/tx_validate.h"
#include "rupx/vm.h"

#define MAXIO 64 /* largest vector transaction; RUPX_MAX_TX_IO-sized tables do not fit small RAM */

static void (*out)(const char *);
static unsigned failures, checked;
static rupx_vm_workspace ws;
static rupx_txin ins[MAXIO];
static rupx_txout outs[MAXIO], spent[MAXIO];
static rupx_coin coin_buf[MAXIO];

static void fmt_uint(char *p, unsigned v) {
    char tmp[12];
    int n = 0;
    do tmp[n++] = (char)('0' + v % 10); while ((v /= 10) && n < 11);
    while (n) *p++ = tmp[--n];
    *p = '\0';
}

static void report(const char *suite, const rupx_mcu_vector *v, const char *why) {
    char line[200];
    size_t n = 0;
    const char *parts[6];
    int i;
    parts[0] = "FAIL ";
    parts[1] = suite;
    parts[2] = "/";
    parts[3] = v->name;
    parts[4] = ": ";
    parts[5] = why;
    for (i = 0; i < 6; i++) {
        size_t l = strlen(parts[i]);
        if (n + l >= sizeof line) l = sizeof line - 1 - n;
        memcpy(line + n, parts[i], l);
        n += l;
    }
    line[n] = '\0';
    out(line);
    failures++;
}

/* Compare an error code with the vector's expectation ("01"/fee etc. handled by callers). */
static int expect_err(const char *suite, const rupx_mcu_vector *v, int err) {
    if (v->error ? strcmp(rupx_err_name(err), v->error) != 0 : err != RUPX_OK) {
        report(suite, v, rupx_err_name(err));
        return 0;
    }
    return 1;
}

static void check_hash(const char *s, const rupx_mcu_vector *v) {
    uint8_t d[32];
    const char *colon = strchr(v->name, ':');
    if (!colon) { report(s, v, "bad name"); return; }
    if (strncmp(v->name, "sha256d:", 8) == 0) {
        rupx_sha256d(v->input, v->input_len, d);
    } else if (strncmp(v->name, "sha256:", 7) == 0) {
        rupx_sha256(v->input, v->input_len, d);
    } else { /* tagged:<tag>:<case> */
        char tag[64];
        const char *end = colon + 1;
        size_t tl;
        while (*end && *end != ':') end++;
        tl = (size_t)(end - colon - 1);
        if (tl >= sizeof tag) { report(s, v, "tag"); return; }
        memcpy(tag, colon + 1, tl);
        tag[tl] = '\0';
        rupx_tagged_hash(tag, v->input, v->input_len, d);
    }
    if (memcmp(d, v->expected, 32) != 0) report(s, v, "digest");
}

static void check_bip340(const char *s, const rupx_mcu_vector *v) {
    size_t nl = strlen(v->name);
    if (nl > 5 && strcmp(v->name + nl - 5, "_sign") == 0) return; /* signing is not in the device core */
    if (v->input_len != 128) { report(s, v, "framing"); checked++; return; }
    expect_err(s, v, rupx_schnorr_verify(v->input + 64, v->input + 32, v->input));
    checked++;
}

/* Verify vectors only: keygen and sign take minutes on a device (and sign needs more RAM). */
static void check_slhdsa(const char *s, const rupx_mcu_vector *v) {
    rupx_reader r;
    const uint8_t *msg;
    size_t len = 0;
    if (strncmp(v->name, "slh_verify", 10) != 0) return;
    rupx_reader_init(&r, v->input + RUPX_SLHDSA_PK_LEN, v->input_len - RUPX_SLHDSA_PK_LEN);
    rupx_read_bytes(&r, v->input_len, &msg, &len); /* varint(len) msg */
    if (r.err || rupx_reader_remaining(&r) != RUPX_SLHDSA_SIG_LEN) { report(s, v, "framing"); checked++; return; }
    expect_err(s, v, rupx_slhdsa_verify(v->input, msg, len, r.data + r.pos));
    checked++;
}

static void check_tx(const char *s, const rupx_mcu_vector *v) {
    rupx_tx tx;
    uint8_t id[32], wid[32];
    int err = rupx_tx_parse(&tx, v->input, v->input_len, ins, MAXIO, outs, MAXIO); /* TOO_MANY precedes CAPACITY */
    if (!expect_err(s, v, err) || v->error) return;
    rupx_txid(&tx, id);
    rupx_wtxid(&tx, wid);
    if (v->expected_len != 64 || memcmp(id, v->expected, 32) != 0 || memcmp(wid, v->expected + 32, 32) != 0)
        report(s, v, "txid/wtxid");
}

static void check_sighash(const char *s, const rupx_mcu_vector *v) {
    rupx_reader r;
    rupx_tx tx;
    const uint8_t *raw;
    size_t raw_len, i;
    uint64_t index;
    uint8_t got[32];
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_bytes(&r, RUPX_MAX_TX_SIZE, &raw, &raw_len);
    if (r.err || rupx_tx_parse(&tx, raw, raw_len, ins, MAXIO, outs, MAXIO) != RUPX_OK) { report(s, v, "framing"); return; }
    for (i = 0; i < tx.n_in; i++) rupx_read_txout(&r, &spent[i]);
    rupx_read_varint(&r, &index);
    if (r.err || rupx_reader_remaining(&r)) { report(s, v, "framing"); return; }
    rupx_sighash(&tx, spent, (size_t)index, got);
    if (memcmp(got, v->expected, 32) != 0) report(s, v, "sighash");
}

static void check_script(const char *s, const rupx_mcu_vector *v) {
    rupx_reader r;
    rupx_vm_ctx ctx;
    uint64_t locktime, sequence;
    uint8_t sighash[32];
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_varint(&r, &locktime);
    rupx_read_varint(&r, &sequence);
    rupx_read_raw(&r, sighash, 32);
    if (r.err) { report(s, v, "framing"); return; }
    ctx.sighash = sighash;
    ctx.locktime = locktime;
    ctx.sequence = (uint32_t)sequence;
    expect_err(s, v, rupx_vm_run(&ws, &ctx, v->input + r.pos, rupx_reader_remaining(&r)));
}

/* tx_validate: coins come from the vector; MTP(h) = 1,700,000,000 + 120·h, as the generator uses. */
typedef struct {
    rupx_tx *tx;
    rupx_coin coins[MAXIO];
    uint8_t present[MAXIO];
} view_ctx;

static view_ctx vc;

static int get_coin(void *p, const uint8_t txid[32], uint32_t index, rupx_coin *o) {
    view_ctx *c = p;
    size_t i;
    for (i = 0; i < c->tx->n_in; i++)
        if (c->tx->in[i].prev_index == index && memcmp(c->tx->in[i].prev_txid, txid, 32) == 0) {
            if (!c->present[i]) return 0;
            *o = c->coins[i];
            return 1;
        }
    return 0;
}

static uint64_t mtp(void *p, uint32_t h) {
    (void)p;
    return 1700000000u + 120u * (uint64_t)h;
}

static void check_validate(const char *s, const rupx_mcu_vector *v) {
    rupx_reader r;
    rupx_tx tx;
    rupx_utxo_view view;
    const uint8_t *raw;
    size_t raw_len, i;
    uint64_t height, fee = 0, want = 0;
    int err;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_bytes(&r, RUPX_MAX_TX_SIZE, &raw, &raw_len);
    if (r.err || rupx_tx_parse(&tx, raw, raw_len, ins, MAXIO, outs, MAXIO) != RUPX_OK) { report(s, v, "framing"); return; }
    memset(&vc, 0, sizeof vc);
    vc.tx = &tx;
    for (i = 0; i < tx.n_in; i++) {
        rupx_read_u8(&r, &vc.present[i]);
        if (vc.present[i]) {
            rupx_txout o;
            uint64_t ch;
            rupx_read_txout(&r, &o);
            uint8_t cb;
            rupx_read_varint(&r, &ch);
            rupx_read_u8(&r, &cb);
            vc.coins[i].is_coinbase = cb;
            vc.coins[i].amount = o.amount;
            vc.coins[i].type = o.type;
            memcpy(vc.coins[i].payload, o.payload, o.payload_len);
            vc.coins[i].payload_len = o.payload_len;
            vc.coins[i].height = (uint32_t)ch;
        }
    }
    rupx_read_varint(&r, &height);
    if (r.err || rupx_reader_remaining(&r)) { report(s, v, "framing"); return; }
    view.get_coin = get_coin;
    view.mtp = mtp;
    view.ctx = &vc;
    err = rupx_tx_validate(&tx, &view, (uint32_t)height, coin_buf, spent, &ws, &fee);
    if (!expect_err(s, v, err) || v->error) return;
    for (i = 8; i-- > 0;) want = want << 8 | v->expected[i];
    if (fee != want) report(s, v, "fee");
}

/* §4.2 proofs (what a light client checks): the expected path must verify against the root of the
 * vector's leaves, and fail for a neighbouring position. */
static const uint8_t *proof_leaves;

static void proof_leaf(void *ctx, size_t i, uint8_t out[32]) {
    (void)ctx;
    memcpy(out, proof_leaves + 32 * i, 32);
}

static void check_proof(const char *s, const rupx_mcu_vector *v) {
    rupx_reader r;
    uint64_t n, m;
    uint8_t root[32];
    size_t len = v->expected_len / 32;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_varint(&r, &n);
    rupx_read_varint(&r, &m);
    if (r.err || rupx_reader_remaining(&r) != 32 * n || len > RUPX_MERKLE_MAX_PATH) { report(s, v, "framing"); return; }
    proof_leaves = v->input + r.pos;
    rupx_merkle_root(proof_leaf, NULL, (size_t)n, root);
    if (!rupx_merkle_verify(proof_leaves + 32 * m, (size_t)m, (size_t)n, (const uint8_t(*)[32])v->expected, len, root))
        report(s, v, "proof does not verify");
    else if (len && rupx_merkle_verify(proof_leaves + 32 * m, ((size_t)m + 1) % (size_t)n, (size_t)n,
                                       (const uint8_t(*)[32])v->expected, len, root))
        report(s, v, "proof verifies at the wrong position");
}

unsigned rupx_mcu_run(void (*puts_fn)(const char *line)) {
    unsigned si, i;
    char line[96];
    out = puts_fn;
    failures = checked = 0;
    for (si = 0; si < rupx_mcu_n_suites; si++) {
        const rupx_mcu_suite *su = &rupx_mcu_suites[si];
        unsigned before = failures;
        void (*fn)(const char *, const rupx_mcu_vector *) =
            strcmp(su->name, "hash") == 0          ? check_hash
            : strcmp(su->name, "bip340") == 0      ? check_bip340
            : strcmp(su->name, "slhdsa") == 0      ? check_slhdsa
            : strcmp(su->name, "tx") == 0          ? check_tx
            : strcmp(su->name, "sighash") == 0     ? check_sighash
            : strcmp(su->name, "tx_validate") == 0 ? check_validate
            : strcmp(su->name, "merkle_proof") == 0 ? check_proof
                                                   : check_script; /* script_* and scripts_arrangements */
        for (i = 0; i < su->n; i++) {
            fn(su->name, &su->v[i]);
            if (fn != check_bip340 && fn != check_slhdsa) checked++; /* bip340, slhdsa count only the verify vectors it runs */
        }
        memcpy(line, "ok   ", 5);
        if (failures != before) memcpy(line, "FAIL ", 5);
        {
            size_t l = strlen(su->name);
            if (l > 60) l = 60;
            memcpy(line + 5, su->name, l);
            line[5 + l] = ' ';
            fmt_uint(line + 6 + l, su->n);
        }
        out(line);
    }
    if (failures == 0) {
        memcpy(line, "ALL VECTORS PASS (", 18);
        fmt_uint(line + 18, checked);
        memcpy(line + strlen(line), ")", 2);
    } else {
        memcpy(line, "FAILED: ", 8);
        fmt_uint(line + 8, failures);
    }
    out(line);
    return failures;
}
