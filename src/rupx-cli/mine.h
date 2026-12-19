#ifndef RUPX_CLI_MINE_H
#define RUPX_CLI_MINE_H

#include <stdio.h>

/* Where command output (JSON lines) goes: stdout for rupx-cli, a memory stream for the mobile
 * bridge (src/rupx-mobile). The passphrase, when set, is used instead of the environment/prompt. */
extern FILE *rupx_out;
extern const char *rupx_cli_passphrase;
#define RUPX_OUT (rupx_out ? rupx_out : stdout)
/* main.c: the whole command line, as rupx-cli runs it. Output goes to RUPX_OUT. */
int rupx_cli_main(int argc, char **argv);

char *rupx_cli_call(int argc, const char *const *argv);
/* The same, to a given RPC socket: safe to use from another thread than rupx_cli_main. */
char *rupx_rpc_call(const char *rpc_path, int argc, const char *const *argv);
/* Mine n blocks via getblocktemplate / submitblock. Returns 0 on success. */
int rupx_cli_generate(int n, const char *payout_hex);
/* threads 0 = all cores; fast = RandomX fast mode (2 GiB dataset) when memory allows. */
int rupx_cli_generate_mt(int n, const char *payout_hex, unsigned threads, int fast);
/* wallet_cmd.c */
#include "rupx/envelope.h"
int rupx_cli_wallet(rupx_net net, const char *path, int argc, char **argv);
int rupx_cli_send(rupx_net net, const char *path, int argc, char **argv);
int rupx_cli_import(rupx_net net, int argc, char **argv);
int rupx_cli_exportchain(rupx_net net, int argc, char **argv);
/* explore.c: a block explorer over this computer's own node */
int rupx_cli_explore(rupx_net net, int argc, char **argv);
/* arrange_cmd.c: `arrange ...`, `pst ...`, `swap ...` (US4) */
int rupx_cli_arrange(rupx_net net, const char *path, const char *group, int argc, char **argv);

#endif
