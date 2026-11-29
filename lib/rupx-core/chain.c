/* SPEC.md §5.6: most cumulative work wins; equal work keeps the first seen; no checkpoints. */
#include "rupx/chain.h"

#include "rupx/consensus.h"
#include "rupx/error.h"

void rupx_chain_add_work(rupx_chain_entry *e) {
    rupx_u256 target, w;
    rupx_compact_decode(e->target, &target);
    rupx_work(&target, &w);
    if (e->prev)
        rupx_u256_add(&e->chain_work, &e->prev->chain_work, &w);
    else
        e->chain_work = w;
}

int rupx_chain_better(const rupx_chain_entry *candidate, const rupx_chain_entry *current) {
    return rupx_u256_cmp(&candidate->chain_work, &current->chain_work) > 0;
}

const rupx_chain_entry *rupx_chain_fork_point(const rupx_chain_entry *a, const rupx_chain_entry *b) {
    while (a && b && a != b) {
        if (a->height > b->height)
            a = a->prev;
        else if (b->height > a->height)
            b = b->prev;
        else {
            a = a->prev;
            b = b->prev;
        }
    }
    return a == b ? a : NULL;
}

int rupx_chain_reorg_plan(const rupx_chain_entry *old_tip, const rupx_chain_entry *new_tip,
                          const rupx_chain_entry **dis, size_t dis_cap, size_t *nd,
                          const rupx_chain_entry **con, size_t con_cap, size_t *nc) {
    const rupx_chain_entry *fork = rupx_chain_fork_point(old_tip, new_tip), *e;
    size_t i, n;
    *nd = *nc = 0;
    if (!fork) return RUPX_ERR_BAD_PREV;
    if (old_tip->height - fork->height > dis_cap || new_tip->height - fork->height > con_cap)
        return RUPX_ERR_CAPACITY;
    for (e = old_tip; e != fork; e = e->prev) dis[(*nd)++] = e;
    n = new_tip->height - fork->height;
    for (e = new_tip, i = n; e != fork; e = e->prev) con[--i] = e; /* lowest first */
    *nc = n;
    return RUPX_OK;
}
