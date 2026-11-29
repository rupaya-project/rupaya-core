#include "templates.h"

#include <string.h>

#include "rupx/error.h"
#include "rupx/vm.h"

enum {
    OP_IF = 0x63, OP_ELSE = 0x67, OP_ENDIF = 0x68, OP_DROP = 0x75, OP_SIZE = 0x82, OP_EQUALVERIFY = 0x88,
    OP_NUMEQUAL = 0x9c, OP_SHA256 = 0xa8, OP_CHECKSIG = 0xac, OP_CHECKSIGADD = 0xba, OP_CLTV = 0xb1, OP_CSV = 0xb2
};

static void push(rupx_writer *w, const uint8_t *d, size_t n) { /* n <= 75 everywhere here */
    rupx_write_u8(w, (uint8_t)n);
    rupx_write_raw(w, d, n);
}

static void push_num(rupx_writer *w, int64_t v) {
    uint8_t b[9];
    push(w, b, rupx_num_encode(v, b));
}

static void multi(rupx_writer *w, uint8_t k, uint8_t n, const uint8_t (*keys)[32]) {
    uint8_t i;
    for (i = 0; i < n; i++) {
        push(w, keys[i], 32);
        rupx_write_u8(w, i ? OP_CHECKSIGADD : OP_CHECKSIG);
    }
    rupx_write_u8(w, (uint8_t)(0x50 + k)); /* OP_k */
    rupx_write_u8(w, OP_NUMEQUAL);
}

size_t rupx_tpl_script(const rupx_tpl *t, uint8_t *out, size_t cap) {
    rupx_writer w;
    rupx_writer_init(&w, out, cap);
    switch (t->kind) {
    case RUPX_TPL_JOINT:
    case RUPX_TPL_INHERIT:
        if (t->n < 1 || t->n > RUPX_TPL_MAX_KEYS || t->k < 1 || t->k > t->n) return 0;
        if (t->kind == RUPX_TPL_JOINT) {
            multi(&w, t->k, t->n, (const uint8_t(*)[32])t->keys);
            break;
        }
        if (t->csv == 0 || t->csv & ~((1u << 22) | 0xffffu)) return 0; /* a real lock, §2.4 bits only */
        rupx_write_u8(&w, OP_IF);
        push(&w, t->owner, 32);
        rupx_write_u8(&w, OP_CHECKSIG);
        rupx_write_u8(&w, OP_ELSE);
        push_num(&w, t->csv);
        rupx_write_u8(&w, OP_CSV);
        rupx_write_u8(&w, OP_DROP);
        multi(&w, t->k, t->n, (const uint8_t(*)[32])t->keys);
        rupx_write_u8(&w, OP_ENDIF);
        break;
    case RUPX_TPL_HTLC:
        if (t->locktime == 0) return 0;
        rupx_write_u8(&w, OP_IF);
        rupx_write_u8(&w, OP_SIZE);
        push_num(&w, 32); /* the preimage is exactly 32 bytes, as Bitcoin-family HTLCs require */
        rupx_write_u8(&w, OP_EQUALVERIFY);
        rupx_write_u8(&w, OP_SHA256);
        push(&w, t->hash, 32);
        rupx_write_u8(&w, OP_EQUALVERIFY);
        push(&w, t->recipient, 32);
        rupx_write_u8(&w, OP_CHECKSIG);
        rupx_write_u8(&w, OP_ELSE);
        push_num(&w, t->locktime);
        rupx_write_u8(&w, OP_CLTV);
        rupx_write_u8(&w, OP_DROP);
        push(&w, t->refund, 32);
        rupx_write_u8(&w, OP_CHECKSIG);
        rupx_write_u8(&w, OP_ENDIF);
        break;
    default:
        return 0;
    }
    return w.err ? 0 : w.len;
}

/* Tokens: a push (data) or a bare opcode. */
typedef struct { int op; const uint8_t *d; size_t n; } tok;

static size_t tokenize(const uint8_t *s, size_t len, tok *t, size_t cap) {
    size_t i = 0, n = 0;
    while (i < len) {
        uint8_t op = s[i++];
        if (n == cap) return 0;
        if (op >= 1 && op <= 75) {
            if (len - i < op) return 0;
            t[n].op = -1;
            t[n].d = s + i;
            t[n].n = op;
            i += op;
        } else {
            t[n].op = op;
        }
        n++;
    }
    return n;
}

static int num_tok(const tok *t, int64_t *v) {
    return t->op == -1 && rupx_num_decode(t->d, t->n, v) == RUPX_OK;
}

/* Parse a multi fragment starting at t[i]; on success *end is the index after NUMEQUAL. */
static int parse_multi(const tok *t, size_t nt, size_t i, rupx_tpl *out, size_t *end) {
    uint8_t n = 0;
    while (i + 1 < nt && t[i].op == -1 && t[i].n == 32 && t[i + 1].op == (n ? OP_CHECKSIGADD : OP_CHECKSIG)) {
        if (n == RUPX_TPL_MAX_KEYS) return 0;
        memcpy(out->keys[n++], t[i].d, 32);
        i += 2;
    }
    if (n == 0 || i + 1 >= nt || t[i].op < 0x51 || t[i].op > 0x60 || t[i + 1].op != OP_NUMEQUAL) return 0;
    out->n = n;
    out->k = (uint8_t)(t[i].op - 0x50);
    *end = i + 2;
    return 1;
}

int rupx_tpl_parse(const uint8_t *script, size_t len, rupx_tpl *out) {
    tok t[64];
    size_t nt = tokenize(script, len, t, 64), end;
    uint8_t again[RUPX_TPL_MAX_SCRIPT];
    int64_t v;
    memset(out, 0, sizeof *out);
    if (nt == 0) return RUPX_ERR_SCRIPT_HASH;
    if (parse_multi(t, nt, 0, out, &end) && end == nt) {
        out->kind = RUPX_TPL_JOINT;
    } else if (nt >= 9 && t[0].op == OP_IF && t[1].op == -1 && t[1].n == 32 && t[2].op == OP_CHECKSIG &&
               t[3].op == OP_ELSE && num_tok(&t[4], &v) && v > 0 && v <= 0xffffffff && t[5].op == OP_CSV &&
               t[6].op == OP_DROP && parse_multi(t, nt, 7, out, &end) && end + 1 == nt && t[end].op == OP_ENDIF) {
        out->kind = RUPX_TPL_INHERIT;
        memcpy(out->owner, t[1].d, 32);
        out->csv = (uint32_t)v;
    } else if (nt == 16 && t[0].op == OP_IF && t[1].op == OP_SIZE && num_tok(&t[2], &v) && v == 32 &&
               t[3].op == OP_EQUALVERIFY && t[4].op == OP_SHA256 && t[5].op == -1 && t[5].n == 32 &&
               t[6].op == OP_EQUALVERIFY && t[7].op == -1 && t[7].n == 32 && t[8].op == OP_CHECKSIG &&
               t[9].op == OP_ELSE && num_tok(&t[10], &v) && v > 0 && v < 0xffffffffLL && t[11].op == OP_CLTV &&
               t[12].op == OP_DROP && t[13].op == -1 && t[13].n == 32 && t[14].op == OP_CHECKSIG && t[15].op == OP_ENDIF) {
        out->kind = RUPX_TPL_HTLC;
        memcpy(out->hash, t[5].d, 32);
        memcpy(out->recipient, t[7].d, 32);
        memcpy(out->refund, t[13].d, 32);
        out->locktime = (uint32_t)v;
    } else {
        return RUPX_ERR_SCRIPT_HASH;
    }
    /* Only the canonical encoding counts (rejects non-minimal pushes and stray bits). */
    if (rupx_tpl_script(out, again, sizeof again) != len || memcmp(again, script, len) != 0) return RUPX_ERR_SCRIPT_HASH;
    return RUPX_OK;
}

int rupx_tpl_path_valid(const rupx_tpl *t, int path) {
    switch (t->kind) {
    case RUPX_TPL_JOINT: return path == RUPX_PATH_JOINT;
    case RUPX_TPL_INHERIT: return path == RUPX_PATH_OWNER || path == RUPX_PATH_HEIRS;
    case RUPX_TPL_HTLC: return path == RUPX_PATH_CLAIM || path == RUPX_PATH_REFUND;
    default: return 0;
    }
}

size_t rupx_tpl_signers(const rupx_tpl *t, int path, const uint8_t (**keys)[32], size_t *needed) {
    *needed = 1;
    switch (path) {
    case RUPX_PATH_JOINT: case RUPX_PATH_HEIRS: *keys = (const uint8_t(*)[32])t->keys; *needed = t->k; return t->n;
    case RUPX_PATH_OWNER: *keys = (const uint8_t(*)[32])&t->owner; return 1;
    case RUPX_PATH_CLAIM: *keys = (const uint8_t(*)[32])&t->recipient; return 1;
    case RUPX_PATH_REFUND: *keys = (const uint8_t(*)[32])&t->refund; return 1;
    default: *needed = 0; return 0;
    }
}

uint32_t rupx_tpl_sequence(const rupx_tpl *t, int path) {
    return path == RUPX_PATH_HEIRS ? t->csv : 0;
}

uint32_t rupx_tpl_locktime(const rupx_tpl *t, int path) {
    return path == RUPX_PATH_REFUND ? t->locktime : 0;
}

size_t rupx_tpl_witness_bound(const rupx_tpl *t, int path, size_t script_len) {
    const uint8_t(*keys)[32];
    size_t needed, n = rupx_tpl_signers(t, path, &keys, &needed);
    /* item count, one byte per empty slot, 65 per signature, selector/preimage, script with its length */
    return 1 + n + needed * 64 + 2 + 33 + 3 + script_len;
}

int rupx_tpl_witness(const rupx_tpl *t, int path, const uint8_t *script, size_t script_len, rupx_sig_lookup sig_for,
                     void *ctx, const uint8_t *preimage, rupx_writer *w) {
    const uint8_t(*keys)[32];
    const uint8_t *chosen[RUPX_TPL_MAX_KEYS];
    size_t needed, n, i, used = 0, extra;
    static const uint8_t one = 1;
    if (!rupx_tpl_path_valid(t, path)) return RUPX_ERR_RANGE;
    n = rupx_tpl_signers(t, path, &keys, &needed);
    for (i = 0; i < n; i++) { /* the first `needed` keys that have signed */
        chosen[i] = used < needed ? sig_for(ctx, keys[i]) : NULL;
        if (chosen[i]) used++;
    }
    if (used < needed) return RUPX_ERR_INVALID_SIG; /* not enough signatures yet */
    if (path == RUPX_PATH_CLAIM && !preimage) return RUPX_ERR_RANGE;
    extra = path == RUPX_PATH_JOINT ? 0 : path == RUPX_PATH_CLAIM ? 2 : 1;
    rupx_write_varint(w, n + extra + 1);
    for (i = n; i-- > 0;) rupx_write_bytes(w, chosen[i] ? chosen[i] : &one, chosen[i] ? 64 : 0); /* last key first */
    if (path == RUPX_PATH_CLAIM) rupx_write_bytes(w, preimage, 32);
    if (path == RUPX_PATH_OWNER || path == RUPX_PATH_CLAIM) rupx_write_bytes(w, &one, 1); /* IF branch */
    if (path == RUPX_PATH_HEIRS || path == RUPX_PATH_REFUND) rupx_write_bytes(w, &one, 0); /* ELSE branch */
    rupx_write_bytes(w, script, script_len);
    return w->err ? RUPX_ERR_BUFFER_FULL : RUPX_OK;
}

const char *rupx_tpl_kind_name(int kind) {
    return kind == RUPX_TPL_JOINT ? "joint" : kind == RUPX_TPL_INHERIT ? "inheritance" : kind == RUPX_TPL_HTLC ? "htlc" : "?";
}

static const char *const PATHS[] = {"joint", "owner", "heirs", "claim", "refund"};

const char *rupx_tpl_path_name(int path) {
    return path >= 0 && path <= 4 ? PATHS[path] : "?";
}

int rupx_tpl_path_from_name(const char *name) {
    int i;
    for (i = 0; i <= 4; i++)
        if (strcmp(name, PATHS[i]) == 0) return i;
    return -1;
}
