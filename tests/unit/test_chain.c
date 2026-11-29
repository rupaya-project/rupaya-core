/* T044: SPEC.md §5.6 cumulative work, first-seen tie-break, fork point and reorg plan. */
#include "rupx/chain.h"
#include "rupx/error.h"
#include "rupx_test.h"

static rupx_chain_entry e[16];

static void link(int i, int prev, uint32_t target) {
    e[i].prev = prev < 0 ? NULL : &e[prev];
    e[i].height = prev < 0 ? 0 : e[prev].height + 1;
    memset(e[i].hash, i, 32);
    e[i].target = target;
    rupx_chain_add_work(&e[i]);
}

/* Genesis 0 -> 1 -> 2 -> 3 (easy)  and fork 1 -> 4 -> 5 (harder, more work in 2 blocks). */
static void build(void) {
    memset(e, 0, sizeof e);
    link(0, -1, 0x207fffff);
    link(1, 0, 0x207fffff);
    link(2, 1, 0x207fffff);
    link(3, 2, 0x207fffff);
    link(4, 1, 0x1f00ffff);
    link(5, 4, 0x1f00ffff);
}

RUPX_TEST(test_cumulative_work) {
    build();
    /* work(0x207fffff target ≈ 2^255) = 2 */
    RUPX_CHECK(e[0].chain_work.w[0] == 2 && e[3].chain_work.w[0] == 8);
    RUPX_CHECK(rupx_chain_better(&e[5], &e[3]));
    RUPX_CHECK(!rupx_chain_better(&e[3], &e[5]));
}

RUPX_TEST(test_tie_keeps_first_seen) {
    build();
    link(6, 2, 0x207fffff); /* same work as 3 */
    RUPX_CHECK(!rupx_chain_better(&e[6], &e[3]));
    RUPX_CHECK(!rupx_chain_better(&e[3], &e[6]));
}

RUPX_TEST(test_reorg_plan) {
    const rupx_chain_entry *dis[8], *con[8];
    size_t nd = 0, nc = 0;
    build();
    RUPX_CHECK(rupx_chain_fork_point(&e[3], &e[5]) == &e[1]);
    RUPX_CHECK_EQ_INT(rupx_chain_reorg_plan(&e[3], &e[5], dis, 8, &nd, con, 8, &nc), RUPX_OK);
    RUPX_CHECK_EQ_INT(nd, 2);
    RUPX_CHECK(dis[0] == &e[3] && dis[1] == &e[2]); /* tip first */
    RUPX_CHECK_EQ_INT(nc, 2);
    RUPX_CHECK(con[0] == &e[4] && con[1] == &e[5]); /* fork-side first */
    RUPX_CHECK_EQ_INT(rupx_chain_reorg_plan(&e[3], &e[5], dis, 1, &nd, con, 8, &nc), RUPX_ERR_CAPACITY);
    /* Extending the tip is a reorg with nothing to disconnect. */
    RUPX_CHECK_EQ_INT(rupx_chain_reorg_plan(&e[2], &e[3], dis, 8, &nd, con, 8, &nc), RUPX_OK);
    RUPX_CHECK(nd == 0 && nc == 1 && con[0] == &e[3]);
}

int main(void) {
    RUPX_RUN(test_cumulative_work);
    RUPX_RUN(test_tie_keeps_first_seen);
    RUPX_RUN(test_reorg_plan);
    return RUPX_TEST_RESULT();
}
