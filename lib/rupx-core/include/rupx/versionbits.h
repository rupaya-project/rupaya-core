/* SPEC.md §8: version-bits soft-fork deployments. Allocation-free (MCU-safe). */
#ifndef RUPX_VERSIONBITS_H
#define RUPX_VERSIONBITS_H

#include <stdint.h>

#define RUPX_VB_WINDOW 5040u
#define RUPX_VB_THRESHOLD 4536u

typedef enum { RUPX_VB_DEFINED, RUPX_VB_STARTED, RUPX_VB_LOCKED_IN, RUPX_VB_ACTIVE, RUPX_VB_FAILED } rupx_vb_state;

typedef struct {
    uint8_t bit;      /* 0-28 */
    uint32_t start;   /* heights, start < timeout */
    uint32_t timeout;
} rupx_deployment;

/* 1 when a header with this version signals for `bit`. */
int rupx_vb_signals(uint32_t version, unsigned bit);

/* The state of the period starting at height p (a multiple of 5,040, >= 5,040), given the
 * previous period's state and how many of its blocks signalled. Nodes cache one state per period. */
rupx_vb_state rupx_vb_next(const rupx_deployment *d, rupx_vb_state prev, uint32_t p, uint32_t signals);

/* The state for the block at height h, recomputed from period 0; version_at(ctx, x) returns the
 * header version of block x < h. */
typedef uint32_t (*rupx_version_at)(void *ctx, uint32_t height);
rupx_vb_state rupx_vb_state_at(const rupx_deployment *d, uint32_t h, rupx_version_at version_at, void *ctx);

#endif
