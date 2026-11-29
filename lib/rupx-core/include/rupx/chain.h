/* SPEC.md §5.6: cumulative work, most-work selection and reorganisation planning.
 * The node owns the block index; these functions only read the entries it links together. */
#ifndef RUPX_CHAIN_H
#define RUPX_CHAIN_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/u256.h"

typedef struct rupx_chain_entry {
    const struct rupx_chain_entry *prev; /* NULL for genesis */
    uint32_t height;
    uint8_t hash[32];
    uint32_t target;                     /* compact; must already be valid */
    rupx_u256 chain_work;                /* set by rupx_chain_add_work */
} rupx_chain_entry;

/* chain_work = prev->chain_work + work(target). */
void rupx_chain_add_work(rupx_chain_entry *e);

/* 1 if candidate has strictly more work than current (equal work keeps the first seen). */
int rupx_chain_better(const rupx_chain_entry *candidate, const rupx_chain_entry *current);

/* Last common ancestor of a and b (NULL if they share no genesis). */
const rupx_chain_entry *rupx_chain_fork_point(const rupx_chain_entry *a, const rupx_chain_entry *b);

/* To move from old_tip to new_tip: disconnect dis[0 … nd) (old tip first), then connect
 * con[0 … nc) (lowest first). RUPX_ERR_CAPACITY if an array is too small. */
int rupx_chain_reorg_plan(const rupx_chain_entry *old_tip, const rupx_chain_entry *new_tip,
                          const rupx_chain_entry **dis, size_t dis_cap, size_t *nd,
                          const rupx_chain_entry **con, size_t con_cap, size_t *nc);

#endif
