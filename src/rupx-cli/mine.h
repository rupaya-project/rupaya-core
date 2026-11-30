#ifndef RUPX_CLI_MINE_H
#define RUPX_CLI_MINE_H

char *rupx_cli_call(int argc, const char *const *argv);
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
/* arrange_cmd.c: `arrange ...`, `pst ...`, `swap ...` (US4) */
int rupx_cli_arrange(rupx_net net, const char *path, const char *group, int argc, char **argv);

#endif
