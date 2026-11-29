/* SPEC.md §3: the Rupaya script VM. Mirrors tests/vectors/gen/rupx_ref.py vm_run step for step,
 * so error names match the vectors. No heap, no loops in scripts, bounded work per byte. */
#include "rupx/vm.h"

#include <string.h>

#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/hash.h"
#include "rupx/schnorr.h"

#define NUM_MAX INT64_MAX /* valid numbers are −NUM_MAX … NUM_MAX (§3.4) */

enum {
    OP_0 = 0x00, OP_PUSHDATA1 = 0x4c, OP_PUSHDATA2 = 0x4d, OP_1NEGATE = 0x4f, OP_1 = 0x51,
    OP_16 = 0x60, OP_IF = 0x63, OP_NOTIF = 0x64, OP_ELSE = 0x67, OP_ENDIF = 0x68,
    OP_VERIFY = 0x69, OP_RETURN = 0x6a, OP_TOALTSTACK = 0x6b, OP_FROMALTSTACK = 0x6c,
    OP_DEPTH = 0x74, OP_DROP = 0x75, OP_DUP = 0x76, OP_NIP = 0x77, OP_OVER = 0x78, OP_PICK = 0x79,
    OP_ROT = 0x7b, OP_SWAP = 0x7c, OP_SIZE = 0x82, OP_EQUAL = 0x87, OP_EQUALVERIFY = 0x88,
    OP_NOT = 0x91, OP_0NOTEQUAL = 0x92, OP_ADD = 0x93, OP_SUB = 0x94, OP_BOOLAND = 0x9a,
    OP_BOOLOR = 0x9b, OP_NUMEQUAL = 0x9c, OP_NUMEQUALVERIFY = 0x9d, OP_LESSTHAN = 0x9f,
    OP_GREATERTHAN = 0xa0, OP_MIN = 0xa3, OP_MAX = 0xa4, OP_WITHIN = 0xa5, OP_SHA256 = 0xa8,
    OP_HASH256 = 0xaa, OP_CHECKSIG = 0xac, OP_CHECKSIGVERIFY = 0xad, OP_CHECKSIGADD = 0xba,
    OP_CHECKLOCKTIMEVERIFY = 0xb1, OP_CHECKSEQUENCEVERIFY = 0xb2
};

static int is_defined(uint8_t op) {
    if (op <= OP_PUSHDATA2 || op == OP_1NEGATE || (op >= OP_1 && op <= OP_16)) return 1;
    switch (op) {
    case OP_IF: case OP_NOTIF: case OP_ELSE: case OP_ENDIF: case OP_VERIFY: case OP_RETURN:
    case OP_TOALTSTACK: case OP_FROMALTSTACK: case OP_DEPTH: case OP_DROP: case OP_DUP:
    case OP_NIP: case OP_OVER: case OP_PICK: case OP_ROT: case OP_SWAP: case OP_SIZE:
    case OP_EQUAL: case OP_EQUALVERIFY: case OP_NOT: case OP_0NOTEQUAL: case OP_ADD: case OP_SUB:
    case OP_BOOLAND: case OP_BOOLOR: case OP_NUMEQUAL: case OP_NUMEQUALVERIFY: case OP_LESSTHAN:
    case OP_GREATERTHAN: case OP_MIN: case OP_MAX: case OP_WITHIN: case OP_SHA256: case OP_HASH256:
    case OP_CHECKSIG: case OP_CHECKSIGVERIFY: case OP_CHECKSIGADD: case OP_CHECKLOCKTIMEVERIFY:
    case OP_CHECKSEQUENCEVERIFY:
        return 1;
    default:
        return 0;
    }
}

/* §3.3 step 1 decoder. *data is NULL for non-push opcodes. */
static int next_op(const uint8_t *s, size_t len, size_t *pos, uint8_t *op, const uint8_t **data,
                   size_t *dlen) {
    size_t i = *pos, n;
    *op = s[i++];
    *data = NULL;
    *dlen = 0;
    if (*op >= 0x01 && *op <= 0x4b) {
        n = *op;
    } else if (*op == OP_PUSHDATA1) {
        if (i + 1 > len) return RUPX_ERR_TRUNCATED;
        n = s[i++];
    } else if (*op == OP_PUSHDATA2) {
        if (i + 2 > len) return RUPX_ERR_TRUNCATED;
        n = (size_t)s[i] | (size_t)s[i + 1] << 8;
        i += 2;
    } else {
        *pos = i;
        return RUPX_OK;
    }
    if (n > len - i) return RUPX_ERR_TRUNCATED;
    if (n > RUPX_VM_MAX_PUSH) return RUPX_ERR_PUSH_SIZE;
    *data = s + i;
    *dlen = n;
    *pos = i + n;
    return RUPX_OK;
}

/* ---- stack helpers ---- */

static const uint8_t *item_data(const rupx_vm_item *it) {
    return it->ptr ? it->ptr : it->buf;
}

static int push_ref(rupx_vm_workspace *ws, const uint8_t *p, size_t n) {
    rupx_vm_item *it;
    if (ws->n_main + ws->n_alt >= RUPX_VM_MAX_STACK) return RUPX_ERR_STACK_SIZE;
    it = &ws->slot[ws->n_main++];
    it->ptr = p;
    it->len = (uint16_t)n;
    return RUPX_OK;
}

static int push_val(rupx_vm_workspace *ws, const uint8_t *p, size_t n) {
    rupx_vm_item *it;
    if (ws->n_main + ws->n_alt >= RUPX_VM_MAX_STACK) return RUPX_ERR_STACK_SIZE;
    it = &ws->slot[ws->n_main++];
    it->ptr = NULL;
    it->len = (uint16_t)n;
    if (n) memcpy(it->buf, p, n);
    return RUPX_OK;
}

static int push_item(rupx_vm_workspace *ws, const rupx_vm_item *src) {
    if (ws->n_main + ws->n_alt >= RUPX_VM_MAX_STACK) return RUPX_ERR_STACK_SIZE;
    ws->slot[ws->n_main++] = *src;
    return RUPX_OK;
}

static int push_num(rupx_vm_workspace *ws, int64_t v) {
    uint8_t enc[9];
    return push_val(ws, enc, rupx_num_encode(v, enc));
}

static int push_bool(rupx_vm_workspace *ws, int b) {
    static const uint8_t one = 1;
    return push_val(ws, &one, b ? 1 : 0);
}

static int pop(rupx_vm_workspace *ws, rupx_vm_item *out) {
    if (ws->n_main == 0) return RUPX_ERR_STACK_UNDERFLOW;
    *out = ws->slot[--ws->n_main];
    return RUPX_OK;
}

static int pop_num(rupx_vm_workspace *ws, int64_t *out) {
    rupx_vm_item it;
    int err = pop(ws, &it);
    return err ? err : rupx_num_decode(item_data(&it), it.len, out);
}

static int cast_bool(const rupx_vm_item *it) {
    const uint8_t *p = item_data(it);
    size_t i;
    for (i = 0; i < it->len; i++)
        if (p[i] != 0) return !(i == (size_t)it->len - 1 && p[i] == 0x80);
    return 0;
}

static int in_range(int64_t v) {
    return v >= -NUM_MAX; /* v ≤ NUM_MAX always holds for int64 */
}

/* §3.5 signature checks: 1 = signed, 0 = empty signature, else an error. */
static int check_sig(const rupx_vm_ctx *ctx, const rupx_vm_item *sig, const rupx_vm_item *pk,
                     int *signed_out) {
    if (pk->len != 32) return RUPX_ERR_BAD_PUBKEY;
    if (sig->len == 0) {
        *signed_out = 0;
        return RUPX_OK;
    }
    if (sig->len != 64 || rupx_schnorr_verify(item_data(sig), ctx->sighash, item_data(pk)) != RUPX_OK)
        return RUPX_ERR_INVALID_SIG;
    *signed_out = 1;
    return RUPX_OK;
}

/* Executes one opcode that is in an executing branch and is not IF/NOTIF/ELSE/ENDIF. */
static int exec_op(rupx_vm_workspace *ws, const rupx_vm_ctx *ctx, uint8_t op, const uint8_t *data,
                   size_t dlen) {
    rupx_vm_item a, b, c;
    int64_t x, y, z;
    int err, ok;

    if (data) return push_ref(ws, data, dlen);
    if (op == OP_0) return push_val(ws, NULL, 0);
    if (op == OP_1NEGATE) return push_num(ws, -1);
    if (op >= OP_1 && op <= OP_16) return push_num(ws, op - 0x50);

    switch (op) {
    case OP_VERIFY:
        if ((err = pop(ws, &a))) return err;
        return cast_bool(&a) ? RUPX_OK : RUPX_ERR_VERIFY;
    case OP_RETURN:
        return RUPX_ERR_RETURN;
    case OP_TOALTSTACK:
        if ((err = pop(ws, &a))) return err;
        ws->slot[RUPX_VM_MAX_STACK - 1 - ws->n_alt++] = a; /* slot freed by the pop */
        return RUPX_OK;
    case OP_FROMALTSTACK:
        if (ws->n_alt == 0) return RUPX_ERR_STACK_UNDERFLOW;
        a = ws->slot[RUPX_VM_MAX_STACK - ws->n_alt--];
        return push_item(ws, &a);
    case OP_DEPTH:
        return push_num(ws, (int64_t)ws->n_main);
    case OP_DROP:
        return pop(ws, &a);
    case OP_DUP:
        if ((err = pop(ws, &a))) return err;
        push_item(ws, &a);
        return push_item(ws, &a);
    case OP_NIP:
        if ((err = pop(ws, &b)) || (err = pop(ws, &a))) return err;
        return push_item(ws, &b);
    case OP_OVER:
        if ((err = pop(ws, &b)) || (err = pop(ws, &a))) return err;
        push_item(ws, &a);
        push_item(ws, &b);
        return push_item(ws, &a);
    case OP_PICK:
        if ((err = pop_num(ws, &x))) return err;
        if (x < 0 || (uint64_t)x >= ws->n_main) return RUPX_ERR_STACK_UNDERFLOW;
        a = ws->slot[ws->n_main - 1 - (size_t)x];
        return push_item(ws, &a);
    case OP_ROT:
        if ((err = pop(ws, &c)) || (err = pop(ws, &b)) || (err = pop(ws, &a))) return err;
        push_item(ws, &b);
        push_item(ws, &c);
        return push_item(ws, &a);
    case OP_SWAP:
        if ((err = pop(ws, &b)) || (err = pop(ws, &a))) return err;
        push_item(ws, &b);
        return push_item(ws, &a);
    case OP_SIZE:
        if ((err = pop(ws, &a))) return err;
        push_item(ws, &a);
        return push_num(ws, a.len);
    case OP_EQUAL:
    case OP_EQUALVERIFY:
        if ((err = pop(ws, &b)) || (err = pop(ws, &a))) return err;
        ok = a.len == b.len && memcmp(item_data(&a), item_data(&b), a.len) == 0;
        if (op == OP_EQUALVERIFY) return ok ? RUPX_OK : RUPX_ERR_EQUALVERIFY;
        return push_bool(ws, ok);
    case OP_NOT:
    case OP_0NOTEQUAL:
        if ((err = pop_num(ws, &x))) return err;
        return push_num(ws, op == OP_NOT ? x == 0 : x != 0);
    case OP_ADD: case OP_SUB: case OP_BOOLAND: case OP_BOOLOR: case OP_NUMEQUAL:
    case OP_NUMEQUALVERIFY: case OP_LESSTHAN: case OP_GREATERTHAN: case OP_MIN: case OP_MAX:
        if ((err = pop_num(ws, &y)) || (err = pop_num(ws, &x))) return err;
        switch (op) {
        case OP_ADD:
            if ((y > 0 && x > NUM_MAX - y) || (y < 0 && x < -NUM_MAX - y)) return RUPX_ERR_NUM_OVERFLOW;
            z = x + y;
            break;
        case OP_SUB:
            if ((y < 0 && x > NUM_MAX + y) || (y > 0 && x < -NUM_MAX + y)) return RUPX_ERR_NUM_OVERFLOW;
            z = x - y;
            break;
        case OP_BOOLAND: z = x != 0 && y != 0; break;
        case OP_BOOLOR: z = x != 0 || y != 0; break;
        case OP_NUMEQUAL: z = x == y; break;
        case OP_NUMEQUALVERIFY: return x == y ? RUPX_OK : RUPX_ERR_NUMEQUALVERIFY;
        case OP_LESSTHAN: z = x < y; break;
        case OP_GREATERTHAN: z = x > y; break;
        case OP_MIN: z = x < y ? x : y; break;
        default: z = x > y ? x : y; break; /* OP_MAX */
        }
        if (!in_range(z)) return RUPX_ERR_NUM_OVERFLOW;
        return push_num(ws, z);
    case OP_WITHIN:
        if ((err = pop_num(ws, &z)) || (err = pop_num(ws, &y)) || (err = pop_num(ws, &x))) return err;
        return push_num(ws, y <= x && x < z);
    case OP_SHA256:
    case OP_HASH256: {
        uint8_t digest[32];
        if ((err = pop(ws, &a))) return err;
        if (op == OP_SHA256)
            rupx_sha256(item_data(&a), a.len, digest);
        else
            rupx_sha256d(item_data(&a), a.len, digest);
        return push_val(ws, digest, 32);
    }
    case OP_CHECKSIG:
    case OP_CHECKSIGVERIFY:
        if ((err = pop(ws, &b)) || (err = pop(ws, &a))) return err; /* b = pk, a = sig */
        if ((err = check_sig(ctx, &a, &b, &ok))) return err;
        if (op == OP_CHECKSIGVERIFY) return ok ? RUPX_OK : RUPX_ERR_CHECKSIGVERIFY;
        return push_bool(ws, ok);
    case OP_CHECKSIGADD:
        if ((err = pop(ws, &b)) || (err = pop_num(ws, &x)) || (err = pop(ws, &a))) return err;
        if ((err = check_sig(ctx, &a, &b, &ok))) return err;
        if (ok && x == NUM_MAX) return RUPX_ERR_NUM_OVERFLOW;
        return push_num(ws, x + ok);
    case OP_CHECKLOCKTIMEVERIFY:
        if (ws->n_main == 0) return RUPX_ERR_STACK_UNDERFLOW;
        a = ws->slot[ws->n_main - 1];
        if ((err = rupx_num_decode(item_data(&a), a.len, &x))) return err;
        if (x < 0 || ((uint64_t)x < RUPX_LOCKTIME_THRESHOLD) != (ctx->locktime < RUPX_LOCKTIME_THRESHOLD) ||
            (uint64_t)x > ctx->locktime)
            return RUPX_ERR_LOCKTIME;
        return RUPX_OK;
    case OP_CHECKSEQUENCEVERIFY:
        if (ws->n_main == 0) return RUPX_ERR_STACK_UNDERFLOW;
        a = ws->slot[ws->n_main - 1];
        if ((err = rupx_num_decode(item_data(&a), a.len, &x))) return err;
        if (x < 0) return RUPX_ERR_SEQUENCE;
        if (!(x & ((int64_t)1 << 31))) {
            uint32_t seq = ctx->sequence;
            if ((seq & (1u << 31)) || (((uint64_t)x ^ seq) & (1u << 22)) || (seq & 0xffff) < (x & 0xffff))
                return RUPX_ERR_SEQUENCE;
        }
        return RUPX_OK;
    default:
        return RUPX_ERR_BAD_OPCODE; /* unreachable: pre-scan rejected undefined opcodes */
    }
}

int rupx_vm_run(rupx_vm_workspace *ws, const rupx_vm_ctx *ctx, const uint8_t *witness,
                size_t witness_len) {
    rupx_reader r;
    uint64_t n_items, k;
    const uint8_t *script = NULL, *item;
    size_t script_len = 0, item_len, pos, dlen;
    const uint8_t *data;
    uint8_t op;
    int any_success = 0, err;
    int64_t budget = RUPX_VM_BASE_BUDGET + (int64_t)witness_len;
    uint8_t cond[RUPX_VM_MAX_IF_DEPTH + 1];
    size_t n_cond = 0, n_false = 0;

    /* Locate the script (last witness item). */
    rupx_reader_init(&r, witness, witness_len);
    if ((err = rupx_read_varint(&r, &n_items))) return err;
    for (k = 0; k < n_items; k++)
        if ((err = rupx_read_bytes(&r, (size_t)-1, &script, &script_len))) return err;
    if (rupx_reader_remaining(&r)) return RUPX_ERR_TRAILING_DATA;
    if (n_items == 0) return RUPX_ERR_SCRIPT_SIZE;
    if (script_len > RUPX_VM_MAX_SCRIPT) return RUPX_ERR_SCRIPT_SIZE;

    /* §3.3 pre-scan: decode all, then OP_SUCCESSx, then undefined opcodes. */
    for (pos = 0; pos < script_len;) {
        if ((err = next_op(script, script_len, &pos, &op, &data, &dlen))) return err;
        if (op >= 0xc0 && op <= 0xfe) any_success = 1;
    }
    if (any_success) return RUPX_OK;
    for (pos = 0; pos < script_len;) {
        next_op(script, script_len, &pos, &op, &data, &dlen);
        if (!is_defined(op)) return RUPX_ERR_BAD_OPCODE;
    }

    /* Initial stack: every item except the script; sizes first, then count (§3.3 step 4). */
    ws->n_main = 0;
    ws->n_alt = 0;
    rupx_reader_init(&r, witness, witness_len);
    rupx_read_varint(&r, &n_items);
    for (k = 0; k + 1 < n_items; k++) {
        rupx_read_bytes(&r, (size_t)-1, &item, &item_len);
        if (item_len > RUPX_VM_MAX_PUSH) return RUPX_ERR_PUSH_SIZE;
    }
    if (n_items - 1 > RUPX_VM_MAX_STACK) return RUPX_ERR_STACK_SIZE;
    rupx_reader_init(&r, witness, witness_len);
    rupx_read_varint(&r, &n_items);
    for (k = 0; k + 1 < n_items; k++) {
        rupx_read_bytes(&r, (size_t)-1, &item, &item_len);
        push_ref(ws, item, item_len);
    }

    /* Execute. */
    for (pos = 0; pos < script_len;) {
        int executing = n_false == 0;
        next_op(script, script_len, &pos, &op, &data, &dlen);
        if (!executing && op != OP_IF && op != OP_NOTIF && op != OP_ELSE && op != OP_ENDIF) continue;
        if (executing) {
            int64_t cost = 1;
            if (op == OP_CHECKSIG || op == OP_CHECKSIGVERIFY || op == OP_CHECKSIGADD) {
                size_t depth = op == OP_CHECKSIGADD ? 3 : 2; /* signature sits below pk (and n) */
                cost = (ws->n_main >= depth && ws->slot[ws->n_main - depth].len) ? 50 : 1;
            }
            budget -= cost;
            if (budget < 0) return RUPX_ERR_BUDGET;
        }
        if (op == OP_IF || op == OP_NOTIF) {
            uint8_t branch = 0;
            if (executing) {
                rupx_vm_item v;
                if ((err = pop(ws, &v))) return err;
                if (!(v.len == 0 || (v.len == 1 && item_data(&v)[0] == 1))) return RUPX_ERR_MINIMALIF;
                branch = (uint8_t)((v.len == 1) == (op == OP_IF));
            }
            if (n_cond == RUPX_VM_MAX_IF_DEPTH) return RUPX_ERR_IF_DEPTH;
            cond[n_cond++] = branch;
            n_false += !branch;
            continue;
        }
        if (op == OP_ELSE) {
            if (n_cond == 0) return RUPX_ERR_UNBALANCED_IF;
            /* Toggle only when every outer branch is executing. */
            if (n_false - !cond[n_cond - 1] == 0) {
                n_false += cond[n_cond - 1] ? 1 : (size_t)-1;
                cond[n_cond - 1] = !cond[n_cond - 1];
            }
            continue;
        }
        if (op == OP_ENDIF) {
            if (n_cond == 0) return RUPX_ERR_UNBALANCED_IF;
            n_false -= !cond[--n_cond];
            continue;
        }
        if ((err = exec_op(ws, ctx, op, data, dlen))) return err;
    }

    if (n_cond) return RUPX_ERR_UNBALANCED_IF;
    if (ws->n_main != 1) return RUPX_ERR_CLEANSTACK;
    return cast_bool(&ws->slot[0]) ? RUPX_OK : RUPX_ERR_EVAL_FALSE;
}
