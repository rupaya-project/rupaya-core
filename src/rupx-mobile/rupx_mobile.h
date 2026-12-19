/* The mobile bridge (Android wallet design, 2026-12-01, section 1): the app is an interface over
 * the same commands and JSON as rupx-cli, plus the node running on a thread in the app process. */
#ifndef RUPX_MOBILE_H
#define RUPX_MOBILE_H

/* Run one rupx-cli command line, without the program name, for example
 * {"-regtest", "-datadir=/data/.../regtest", "wallet", "balance"}. Returns what rupx-cli prints
 * (one JSON object per line), malloc'd: the caller frees it. A command that prints nothing and
 * fails returns {"error":"FAILED","exit":N}. NULL only when out of memory. `passphrase` (may be
 * NULL) unlocks the wallet in place of RUPX_WALLET_PASSPHRASE or a prompt. One call at a time. */
char *rupx_call(int argc, const char *const *argv, const char *passphrase);

/* Start the node with rupxd's command line (without the program name) on a background thread.
 * Returns 0 when the thread started, -1 if it is already running or cannot start. It stops on
 * the `stop` command (rupx_call with {"-datadir=...", "stop"}). */
int rupx_node_start(int argc, const char *const *argv);

/* 1 while the node thread runs, 0 once it has returned (its exit code in *code if not NULL). */
int rupx_node_running(int *code);

#include <stdint.h>

/* Mining for the app (test networks): getblocktemplate -> RandomX on `threads` threads ->
 * submitblock, paying `payout_hex` (the wallet's mining key), on its own thread until stopped.
 * Talks to the node at `rpc_path`. Returns 0 when started, -1 if already running or bad input. */
int rupx_mine_start(const char *rpc_path, const char *payout_hex, unsigned threads);

/* Ask the miner to stop and wait until it has. */
void rupx_mine_stop(void);

/* out[0] 1 while mining, out[1] hashes since start, out[2] threads, out[3] blocks the node
 * accepted, out[4] why it is stuck or ended: 0 fine, 1 no node, 2 no block template (syncing),
 * 3 RandomX could not start (memory). */
void rupx_mine_status(uint64_t out[5]);

#endif
