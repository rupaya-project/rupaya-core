#ifndef RUPX_CLI_MINE_H
#define RUPX_CLI_MINE_H

char *rupx_cli_call(int argc, const char *const *argv);
/* Mine n blocks via getblocktemplate / submitblock. Returns 0 on success. */
int rupx_cli_generate(int n, const char *payout_hex);
/* wallet_cmd.c */
#include "rupx/envelope.h"
int rupx_cli_wallet(rupx_net net, const char *path, int argc, char **argv);
int rupx_cli_send(rupx_net net, const char *path, int argc, char **argv);

#endif
