/* SPEC.md §8: version-bits soft-fork deployments. */
#include "rupx/versionbits.h"

int rupx_vb_signals(uint32_t version, unsigned bit) {
    return bit <= 28 && version >> 29 == 1 && (version >> bit & 1) == 1;
}

rupx_vb_state rupx_vb_next(const rupx_deployment *d, rupx_vb_state prev, uint32_t p, uint32_t signals) {
    switch (prev) {
    case RUPX_VB_DEFINED:
        return p >= d->timeout ? RUPX_VB_FAILED : p >= d->start ? RUPX_VB_STARTED : RUPX_VB_DEFINED;
    case RUPX_VB_STARTED: /* reaching the threshold wins over the timeout */
        return signals >= RUPX_VB_THRESHOLD ? RUPX_VB_LOCKED_IN : p >= d->timeout ? RUPX_VB_FAILED : RUPX_VB_STARTED;
    case RUPX_VB_LOCKED_IN:
        return RUPX_VB_ACTIVE;
    default:
        return prev; /* ACTIVE and FAILED are final */
    }
}

rupx_vb_state rupx_vb_state_at(const rupx_deployment *d, uint32_t h, rupx_version_at version_at, void *ctx) {
    rupx_vb_state s = RUPX_VB_DEFINED;
    uint32_t p, x, n;
    for (p = RUPX_VB_WINDOW; p <= h; p += RUPX_VB_WINDOW) {
        n = 0;
        if (s == RUPX_VB_STARTED) /* only a STARTED period's signals matter */
            for (x = p - RUPX_VB_WINDOW; x < p; x++) n += (uint32_t)rupx_vb_signals(version_at(ctx, x), d->bit);
        s = rupx_vb_next(d, s, p, n);
        if (s == RUPX_VB_ACTIVE || s == RUPX_VB_FAILED) break;
    }
    return s;
}
