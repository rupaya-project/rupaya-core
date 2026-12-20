#include "utxodb.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/tx.h"
#include "rupx/os.h"

int rupx_db_open(rupx_db *db, const char *dir) {
    MDB_txn *txn;
    /* Sparse map: 64 GiB on 64-bit; 1 GiB keeps 32-bit devices (e.g. old Raspberry Pi) working. */
    size_t map = sizeof(void *) == 8 ? (size_t)64 << 30 : (size_t)1 << 30;
#ifdef _WIN32
    /* shortcut: LMDB 0.9 on Windows makes the file as large as the map, so 2 GiB there (years of testnet);
     * grow the map on MDB_MAP_FULL, or move to LMDB's sparse Windows maps, before mainnet. */
    map = (size_t)2 << 30;
#endif
    memset(db, 0, sizeof *db);
    mkdir(dir, 0700);
    if (mdb_env_create(&db->env) || mdb_env_set_maxdbs(db->env, 5) || mdb_env_set_mapsize(db->env, map) ||
        mdb_env_open(db->env, dir, 0, 0600))
        return RUPX_ERR_IO;
    if (mdb_txn_begin(db->env, NULL, 0, &txn)) return RUPX_ERR_IO;
    if (mdb_dbi_open(txn, "utxo", MDB_CREATE, &db->utxo) || mdb_dbi_open(txn, "index", MDB_CREATE, &db->index) ||
        mdb_dbi_open(txn, "undo", MDB_CREATE, &db->undo) || mdb_dbi_open(txn, "meta", MDB_CREATE, &db->meta) ||
        mdb_dbi_open(txn, "tweaks", MDB_CREATE, &db->tweaks)) {
        mdb_txn_abort(txn);
        return RUPX_ERR_IO;
    }
    return mdb_txn_commit(txn) ? RUPX_ERR_IO : RUPX_OK;
}

void rupx_db_close(rupx_db *db) {
    if (db->env) mdb_env_close(db->env);
    db->env = NULL;
}

int rupx_db_begin(rupx_db *db, int write, MDB_txn **txn) {
    return mdb_txn_begin(db->env, NULL, write ? 0 : MDB_RDONLY, txn) ? RUPX_ERR_IO : RUPX_OK;
}

int rupx_db_commit(MDB_txn *txn) {
    return mdb_txn_commit(txn) ? RUPX_ERR_IO : RUPX_OK;
}

void rupx_db_abort(MDB_txn *txn) {
    mdb_txn_abort(txn);
}

static void coin_key(uint8_t key[36], const uint8_t txid[32], uint32_t index) {
    memcpy(key, txid, 32);
    key[32] = (uint8_t)(index >> 24); key[33] = (uint8_t)(index >> 16);
    key[34] = (uint8_t)(index >> 8); key[35] = (uint8_t)index;
}

size_t rupx_coin_serialize(const rupx_coin *c, uint8_t *out, size_t cap) {
    rupx_writer w;
    rupx_writer_init(&w, out, cap);
    rupx_write_varint(&w, c->amount);
    rupx_write_u8(&w, c->type);
    rupx_write_raw(&w, c->payload, c->payload_len);
    rupx_write_varint(&w, c->height);
    rupx_write_u8(&w, (uint8_t)(c->is_coinbase != 0));
    return w.err ? 0 : w.len;
}

int rupx_coin_deserialize(const uint8_t *in, size_t len, rupx_coin *c) {
    rupx_reader r;
    uint64_t h;
    uint8_t cb;
    rupx_reader_init(&r, in, len);
    rupx_read_varint(&r, &c->amount);
    rupx_read_u8(&r, &c->type);
    c->payload_len = 32; /* PAY_KEY, PAY_SCRIPT and PAY_PQ coins all have 32-byte payloads */
    rupx_read_raw(&r, c->payload, 32);
    rupx_read_varint(&r, &h);
    rupx_read_u8(&r, &cb);
    c->height = (uint32_t)h;
    c->is_coinbase = cb;
    return r.err;
}

int rupx_db_get_coin(rupx_db *db, MDB_txn *txn, const uint8_t txid[32], uint32_t index, rupx_coin *out) {
    uint8_t key[36];
    MDB_val k, v;
    coin_key(key, txid, index);
    k.mv_size = 36; k.mv_data = key;
    if (mdb_get(txn, db->utxo, &k, &v)) return 0;
    return rupx_coin_deserialize(v.mv_data, v.mv_size, out) == RUPX_OK;
}

int rupx_db_put_coin(rupx_db *db, MDB_txn *txn, const uint8_t txid[32], uint32_t index, const rupx_coin *c) {
    uint8_t key[36], val[64];
    MDB_val k, v;
    coin_key(key, txid, index);
    k.mv_size = 36; k.mv_data = key;
    v.mv_size = rupx_coin_serialize(c, val, sizeof val); v.mv_data = val;
    return v.mv_size && !mdb_put(txn, db->utxo, &k, &v, 0) ? RUPX_OK : RUPX_ERR_IO;
}

int rupx_db_del_coin(rupx_db *db, MDB_txn *txn, const uint8_t txid[32], uint32_t index) {
    uint8_t key[36];
    MDB_val k;
    coin_key(key, txid, index);
    k.mv_size = 36; k.mv_data = key;
    return mdb_del(txn, db->utxo, &k, NULL) ? RUPX_ERR_IO : RUPX_OK;
}

uint64_t rupx_db_coin_count(rupx_db *db, MDB_txn *txn) {
    MDB_stat st;
    return mdb_stat(txn, db->utxo, &st) ? 0 : (uint64_t)st.ms_entries;
}

int rupx_db_put(rupx_db *db, MDB_txn *txn, MDB_dbi dbi, const uint8_t key[32], const void *val, size_t len) {
    MDB_val k, v;
    (void)db;
    k.mv_size = 32; k.mv_data = (void *)key;
    v.mv_size = len; v.mv_data = (void *)val;
    return mdb_put(txn, dbi, &k, &v, 0) ? RUPX_ERR_IO : RUPX_OK;
}

int rupx_db_get(rupx_db *db, MDB_txn *txn, MDB_dbi dbi, const uint8_t key[32], const void **val, size_t *len) {
    MDB_val k, v;
    (void)db;
    k.mv_size = 32; k.mv_data = (void *)key;
    if (mdb_get(txn, dbi, &k, &v)) return 0;
    *val = v.mv_data;
    *len = v.mv_size;
    return 1;
}

int rupx_db_del(rupx_db *db, MDB_txn *txn, MDB_dbi dbi, const uint8_t key[32]) {
    MDB_val k;
    (void)db;
    k.mv_size = 32; k.mv_data = (void *)key;
    return mdb_del(txn, dbi, &k, NULL) ? RUPX_ERR_IO : RUPX_OK;
}
