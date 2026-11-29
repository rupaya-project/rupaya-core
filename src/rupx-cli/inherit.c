#include "inherit.h"

#include <string.h>

#include "json.h"
#include "templates.h"

static int64_t period_blocks(uint32_t csv) {
    if (csv & (1u << 22)) /* 512-second units: shown as blocks at the 2-minute target */
        return ((int64_t)(csv & 0xffff) * 512 + RUPX_BLOCK_SECONDS - 1) / RUPX_BLOCK_SECONDS;
    return csv & 0xffff;
}

size_t rupx_inherit_status(const rupx_wallet *w, uint32_t tip, rupx_inherit_item *out, size_t cap) {
    size_t i, n = 0;
    for (i = 0; i < w->n_coins && n < cap; i++) {
        const rupx_wcoin *c = &w->coins[i];
        const rupx_warr *a = NULL;
        rupx_tpl t;
        size_t k;
        if (c->kind != RUPX_COIN_SCRIPT || c->state == RUPX_COIN_SPENT) continue;
        for (k = 0; k < w->n_arr; k++)
            if (memcmp(w->arr[k].id, c->x, 32) == 0) a = &w->arr[k];
        if (!a || rupx_tpl_parse(a->script, a->script_len, &t) || t.kind != RUPX_TPL_INHERIT) continue;
        out[n].arr = a;
        out[n].coin = c;
        out[n].owner = memcmp(t.owner, w->keys.arrange_x, 32) == 0;
        out[n].period = period_blocks(t.csv);
        out[n].blocks_left = out[n].period - ((int64_t)tip + 1 - (int64_t)c->height);
        out[n].due = out[n].owner && out[n].blocks_left <= out[n].period / 4;
        n++;
    }
    return n;
}

size_t rupx_inherit_warn(const rupx_wallet *w, uint32_t tip, FILE *f) {
    rupx_inherit_item items[64];
    size_t n = rupx_inherit_status(w, tip, items, 64), i, warned = 0;
    for (i = 0; i < n; i++) {
        char id[65];
        int64_t days;
        if (!items[i].due) continue;
        rupx_tohex(items[i].arr->id, 32, id);
        days = items[i].blocks_left * RUPX_BLOCK_SECONDS / 86400;
        if (items[i].blocks_left <= 0)
            fprintf(f, "WARNING: your heirs can now take %llu.%08llu RUPX from inheritance arrangement %.16s, because "
                       "you have not refreshed it in time. If you are still in charge of these coins, refresh now: "
                       "rupx-cli arrange refresh %s\n",
                    (unsigned long long)(items[i].coin->amount / 100000000u),
                    (unsigned long long)(items[i].coin->amount % 100000000u), id, id);
        else {
            char when[48];
            if (days < 1) snprintf(when, sizeof when, "less than a day");
            else snprintf(when, sizeof when, "about %lld day%s", (long long)days, days == 1 ? "" : "s");
            fprintf(f, "WARNING: in %s (%lld blocks) your heirs will be able to take %llu.%08llu RUPX from "
                       "inheritance arrangement %.16s. To keep control, refresh it before then: rupx-cli arrange refresh %s\n",
                    when, (long long)items[i].blocks_left, (unsigned long long)(items[i].coin->amount / 100000000u),
                    (unsigned long long)(items[i].coin->amount % 100000000u), id, id);
        }
        warned++;
    }
    return warned;
}
