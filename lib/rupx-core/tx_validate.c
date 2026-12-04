/* SPEC.md §2.8, steps 1–6 in order (mirrors rupx_ref.validate_tx). No I/O, no heap. */
#include "rupx/tx_validate.h"

#include <string.h>

#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "rupx/slhdsa.h"

/* MTP(h − 1), treating heights below 0 as 0 (no spendable coin exists at height 0). */
static uint64_t mtp_before(const rupx_utxo_view *view, uint32_t h) {
    return view->mtp(view->ctx, h ? h - 1 : 0);
}

/* §2.4 */
static int relative_lock_ok(uint32_t sequence, uint32_t height, const rupx_coin *coin,
                            const rupx_utxo_view *view) {
    uint32_t v = sequence & 0xffff;
    if (sequence & (1u << 31)) return 1;
    if (sequence & (1u << 22)) {
        uint64_t now = mtp_before(view, height), then = mtp_before(view, coin->height);
        return now >= then && now - then >= (uint64_t)v * 512;
    }
    return height >= coin->height && height - coin->height >= v;
}

/* §2.5 */
static int absolute_lock_ok(uint64_t locktime, uint32_t height, const rupx_utxo_view *view) {
    if (locktime == 0) return 1;
    if (locktime < RUPX_LOCKTIME_THRESHOLD) return height >= locktime;
    return mtp_before(view, height) >= locktime;
}

int rupx_tx_check_input(const rupx_tx *tx, size_t i, const rupx_txout *spent, const uint8_t sighash[32],
                        rupx_vm_workspace *ws) {
    const rupx_txin *in = &tx->in[i];
    if (spent[i].type == RUPX_PAY_KEY) {
        const uint8_t *sig;
        size_t sig_len;
        if (in->n_items != 1 || rupx_tx_witness_item(tx, i, 0, &sig, &sig_len) != RUPX_OK || sig_len != 64 ||
            rupx_schnorr_verify(sig, sighash, spent[i].payload) != RUPX_OK)
            return RUPX_ERR_INVALID_SIG;
    } else if (spent[i].type == RUPX_PAY_PQ) {
        const uint8_t *sig;
        size_t sig_len;
        if (in->n_items != 1 || rupx_tx_witness_item(tx, i, 0, &sig, &sig_len) != RUPX_OK ||
            sig_len != RUPX_SLHDSA_SIG_LEN || rupx_slhdsa_verify(spent[i].payload, sighash, 32, sig) != RUPX_OK)
            return RUPX_ERR_INVALID_SIG;
    } else {
        const uint8_t *script;
        size_t script_len;
        uint8_t h[32];
        rupx_vm_ctx ctx;
        if (in->n_items == 0 || rupx_tx_witness_item(tx, i, in->n_items - 1, &script, &script_len) != RUPX_OK)
            return RUPX_ERR_SCRIPT_HASH;
        rupx_script_hash(script, script_len, h);
        if (memcmp(h, spent[i].payload, 32) != 0) return RUPX_ERR_SCRIPT_HASH;
        ctx.sighash = sighash;
        ctx.locktime = tx->locktime;
        ctx.sequence = in->sequence;
        return rupx_vm_run(ws, &ctx, in->witness, in->witness_len);
    }
    return RUPX_OK;
}

/* Steps 1-5, and step 6's relative locks when `locks` is set; fills coins, spent and the fee. */
static int context_checks(const rupx_tx *tx, const rupx_utxo_view *view, uint32_t height, rupx_coin *coins,
                          rupx_txout *spent, uint64_t *fee_out, int locks) {
    uint64_t total_in = 0, total_out = 0;
    size_t i, j;

    if (tx->is_coinbase) return RUPX_ERR_COINBASE_FORM;

    /* 1. No output spent twice (n_in ≤ 2,500, so the quadratic scan is bounded). */
    for (i = 0; i < tx->n_in; i++)
        for (j = i + 1; j < tx->n_in; j++)
            if (tx->in[i].prev_index == tx->in[j].prev_index &&
                memcmp(tx->in[i].prev_txid, tx->in[j].prev_txid, 32) == 0)
                return RUPX_ERR_DUPLICATE_INPUT;

    /* 2. Every spent output exists and is spendable. */
    for (i = 0; i < tx->n_in; i++) {
        if (!view->get_coin(view->ctx, tx->in[i].prev_txid, tx->in[i].prev_index, &coins[i]) ||
            (coins[i].is_coinbase && coins[i].height == 0)) /* genesis outputs are never spendable */
            return RUPX_ERR_MISSING_INPUT;
        if (coins[i].type != RUPX_PAY_KEY && coins[i].type != RUPX_PAY_SCRIPT && coins[i].type != RUPX_PAY_PQ)
            return RUPX_ERR_OUTPUT_TYPE;
    }

    /* 3. Coinbase maturity. */
    for (i = 0; i < tx->n_in; i++)
        if (coins[i].is_coinbase && (uint64_t)height < (uint64_t)coins[i].height + RUPX_COINBASE_MATURITY)
            return RUPX_ERR_IMMATURE;

    /* 4. Sums, each bounded by the supply; every addend is ≤ 10^16 so no step can overflow
     * uint64 before the bound check fires. */
    for (i = 0; i < tx->n_in; i++) {
        total_in += coins[i].amount;
        if (total_in > RUPX_MAX_SUPPLY) return RUPX_ERR_AMOUNT_RANGE;
    }
    for (i = 0; i < tx->n_out; i++) {
        total_out += tx->out[i].amount;
        if (total_out > RUPX_MAX_SUPPLY) return RUPX_ERR_AMOUNT_RANGE;
    }
    if (total_out > total_in) return RUPX_ERR_OUTPUTS_EXCEED_INPUTS;

    /* 5. Absolute lock. */
    if (!absolute_lock_ok(tx->locktime, height, view)) return RUPX_ERR_LOCKED;

    for (i = 0; i < tx->n_in; i++) {
        spent[i].amount = coins[i].amount;
        spent[i].type = coins[i].type;
        spent[i].payload = coins[i].payload;
        spent[i].payload_len = coins[i].payload_len;
        if (locks && !relative_lock_ok(tx->in[i].sequence, height, &coins[i], view)) return RUPX_ERR_LOCKED;
    }
    *fee_out = total_in - total_out;
    return RUPX_OK;
}

int rupx_tx_validate_context(const rupx_tx *tx, const rupx_utxo_view *view, uint32_t height, rupx_coin *coins,
                             rupx_txout *spent, uint64_t *fee_out) {
    return context_checks(tx, view, height, coins, spent, fee_out, 1);
}

int rupx_tx_validate(const rupx_tx *tx, const rupx_utxo_view *view, uint32_t height,
                     rupx_coin *coins, rupx_txout *spent, rupx_vm_workspace *ws,
                     uint64_t *fee_out) {
    rupx_sha256_ctx prefix;
    uint64_t fee;
    size_t i;
    int err;
    if ((err = context_checks(tx, view, height, coins, spent, &fee, 0))) return err;
    rupx_sighash_prefix(tx, spent, &prefix);
    /* 6. Per input, in order: relative lock, then spending rule (the order §2.8 names errors in). */
    for (i = 0; i < tx->n_in; i++) {
        uint8_t sighash[32];
        if (!relative_lock_ok(tx->in[i].sequence, height, &coins[i], view)) return RUPX_ERR_LOCKED;
        rupx_sighash_finish(&prefix, i, sighash);
        if ((err = rupx_tx_check_input(tx, i, spent, sighash, ws))) return err;
    }
    *fee_out = fee;
    return RUPX_OK;
}
