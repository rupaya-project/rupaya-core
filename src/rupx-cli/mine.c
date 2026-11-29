/* Single-thread miner over RPC (T058). Multi-threaded fast-mode mining comes with T076. */
#include "mine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "miner.h"

int rupx_cli_generate(int n, const char *payout_hex) {
    static uint8_t block[RUPX_MAX_BLOCK_SIZE];
    static char hex[2 * RUPX_MAX_BLOCK_SIZE + 1];
    int i;
    for (i = 0; i < n; i++) {
        const char *tmpl_args[2], *submit_args[2];
        char *reply, *bhex, *shex, *sub;
        uint8_t seed[32];
        long len;
        tmpl_args[0] = "getblocktemplate";
        tmpl_args[1] = payout_hex;
        if (!(reply = rupx_cli_call(2, tmpl_args))) {
            fprintf(stderr, "rupx-cli: cannot reach rupxd\n");
            return 1;
        }
        bhex = rupx_json_str(reply, "block", NULL);
        shex = rupx_json_str(reply, "seed", NULL);
        if (!bhex || !shex || (len = rupx_unhex(bhex, block, sizeof block)) < 0 || rupx_unhex(shex, seed, 32) != 32) {
            fprintf(stderr, "rupx-cli: bad template: %s", reply);
            free(reply); free(bhex); free(shex);
            return 1;
        }
        free(reply); free(bhex); free(shex);
        if (rupx_template_grind(seed, block, UINT64_MAX) != RUPX_OK) {
            fprintf(stderr, "rupx-cli: mining failed\n");
            return 1;
        }
        rupx_tohex(block, (size_t)len, hex);
        submit_args[0] = "submitblock";
        submit_args[1] = hex;
        if (!(sub = rupx_cli_call(2, submit_args))) return 1;
        fputs(sub, stdout);
        if (strstr(sub, "\"error\"")) {
            free(sub);
            return 1;
        }
        free(sub);
    }
    return 0;
}
