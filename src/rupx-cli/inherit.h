/* Inheritance timing and the owner's refresh (T104, research.md R-6). "Inactivity" is a relative
 * lock counted from when the coins entered the arrangement: the heirs may take them once that
 * period has passed. The owner proves they are alive by moving the coins back into the same
 * arrangement, which restarts the clock. The wallet warns in plain words when that is due. */
#ifndef RUPX_INHERIT_H
#define RUPX_INHERIT_H

#include <stdint.h>
#include <stdio.h>

#include "wallet.h"

#define RUPX_BLOCK_SECONDS 120

typedef struct {
    const rupx_warr *arr;
    const rupx_wcoin *coin;
    int owner;            /* 1 if this wallet is the owner, 0 if one of the heirs (or watching) */
    int64_t blocks_left;  /* until the heirs can claim; <= 0 means they can now */
    int64_t period;       /* the whole period, in blocks (estimated for time-based locks) */
    int due;              /* owner should refresh: a quarter of the period or less remains */
} rupx_inherit_item;

/* Every unspent inheritance coin the wallet watches, at the next block (tip + 1). */
size_t rupx_inherit_status(const rupx_wallet *w, uint32_t tip, rupx_inherit_item *out, size_t cap);
/* Write a plain-language warning for each coin the owner must refresh soon; returns how many. */
size_t rupx_inherit_warn(const rupx_wallet *w, uint32_t tip, FILE *f);

#endif
