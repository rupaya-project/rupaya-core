/* SPEC.md §2.6: sighash_i = H_"RUPX/sig"(0x00 || base || spent outputs || varint(i)). Streaming, no heap. */
#include "rupx/hash.h"
#include "rupx/tx.h"

static void write_varint(rupx_sha256_ctx *h, uint64_t v) {
    uint8_t buf[RUPX_VARINT_MAX_LEN];
    rupx_writer w;
    rupx_writer_init(&w, buf, sizeof buf);
    rupx_write_varint(&w, v);
    rupx_sha256_write(h, buf, w.len);
}

/* Everything before varint(i) is the same for every input of tx: hash it once, then finish per
 * input. This keeps validating a transaction linear in its size, not size × inputs. */
void rupx_sighash_prefix(const rupx_tx *tx, const rupx_txout *spent, rupx_sha256_ctx *h) {
    static const uint8_t sighash_all = 0x00;
    size_t i;
    rupx_sha256_init_tagged(h, "RUPX/sig");
    rupx_sha256_write(h, &sighash_all, 1);
    rupx_sha256_write(h, tx->raw, tx->base_len);
    for (i = 0; i < tx->n_in; i++) {
        uint8_t type = spent[i].type;
        write_varint(h, spent[i].amount);
        rupx_sha256_write(h, &type, 1);
        if (type == RUPX_NULL_DATA) write_varint(h, spent[i].payload_len);
        rupx_sha256_write(h, spent[i].payload, spent[i].payload_len);
    }
}

void rupx_sighash_finish(const rupx_sha256_ctx *prefix, size_t index, uint8_t out[32]) {
    rupx_sha256_ctx h = *prefix;
    write_varint(&h, index);
    rupx_sha256_final(&h, out);
}

void rupx_sighash(const rupx_tx *tx, const rupx_txout *spent, size_t index, uint8_t out[32]) {
    rupx_sha256_ctx h;
    rupx_sighash_prefix(tx, spent, &h);
    rupx_sighash_finish(&h, index, out);
}
