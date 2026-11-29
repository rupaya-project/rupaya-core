/* LMDB-backed chain state: UTXO set, block index, undo data, metadata. Every block connection
 * is one LMDB write transaction, so a crash leaves the state at a block boundary. */
#ifndef RUPXD_UTXODB_H
#define RUPXD_UTXODB_H

#include <stddef.h>
#include <stdint.h>

#include "lmdb.h"
#include "rupx/utxo_view.h"

typedef struct {
    MDB_env *env;
    MDB_dbi utxo, index, undo, meta, tweaks; /* tweaks: block hash -> {txid, tweak[33]}* (SPEC §9.4) */
} rupx_db;

int rupx_db_open(rupx_db *db, const char *dir);
void rupx_db_close(rupx_db *db);
int rupx_db_begin(rupx_db *db, int write, MDB_txn **txn);
int rupx_db_commit(MDB_txn *txn);
void rupx_db_abort(MDB_txn *txn);

/* Coins, keyed by txid || index (big-endian). get returns 1 if present. */
int rupx_db_get_coin(rupx_db *db, MDB_txn *txn, const uint8_t txid[32], uint32_t index, rupx_coin *out);
int rupx_db_put_coin(rupx_db *db, MDB_txn *txn, const uint8_t txid[32], uint32_t index, const rupx_coin *c);
int rupx_db_del_coin(rupx_db *db, MDB_txn *txn, const uint8_t txid[32], uint32_t index);
uint64_t rupx_db_coin_count(rupx_db *db, MDB_txn *txn);

/* Opaque values under a 32-byte key in the named table. get returns 1 if present. */
int rupx_db_put(rupx_db *db, MDB_txn *txn, MDB_dbi dbi, const uint8_t key[32], const void *val, size_t len);
int rupx_db_get(rupx_db *db, MDB_txn *txn, MDB_dbi dbi, const uint8_t key[32], const void **val, size_t *len);
int rupx_db_del(rupx_db *db, MDB_txn *txn, MDB_dbi dbi, const uint8_t key[32]);

/* Coin (de)serialization: amount varint | type | payload | varint height | u8 coinbase. */
size_t rupx_coin_serialize(const rupx_coin *c, uint8_t *out, size_t cap);
int rupx_coin_deserialize(const uint8_t *in, size_t len, rupx_coin *c);

#endif
