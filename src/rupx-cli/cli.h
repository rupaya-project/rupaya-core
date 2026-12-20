/* Helpers shared by the rupx-cli command files (defined in wallet_cmd.c). Output is JSON lines. */
#ifndef RUPX_CLI_H
#define RUPX_CLI_H

#include <stddef.h>
#include <stdint.h>

#include "send.h"
#include "wallet.h"

int rupx_cli_fail(int err);                                            /* prints {"error":...}, returns 1 */
/* Not a library error: the wallet is watch-only (desktop), so it cannot sign. rupx_cli_fail prints WATCH_ONLY. */
#define RUPX_CLI_WATCH_ONLY (-1000)
int rupx_cli_load(rupx_wallet *w, const char *path, char *pass, size_t cap);
int rupx_cli_amount(const char *s, uint64_t *out);                      /* "12.5" RUPX -> paisa */
void rupx_cli_print_rupx(const char *key, uint64_t paisa, const char *sep);
int rupx_cli_broadcast(const uint8_t *raw, size_t len);                 /* 1 if the node accepted it */
/* Pay one recipient from the wallet's own coins and broadcast. */
int rupx_cli_pay(rupx_wallet *w, uint32_t tip, const rupx_recipient *to, uint8_t txid[32]);

#endif
