/* T072 (required CI check, constitution Principle III): the issuance schedule creates exactly
 * 100,000,000.00000000 RUPX and nothing after block 525,600. Any change that breaks this fails CI. */
#include "rupx/consensus.h"
#include "rupx/tx.h"
#include "rupx_test.h"

RUPX_TEST(test_total_supply) {
    uint64_t total = 0, h;
    for (h = 0; h <= 600000; h++) {
        uint64_t s = rupx_subsidy(h);
        RUPX_CHECK(total <= RUPX_MAX_SUPPLY - s); /* never overflows past the cap on the way */
        total += s;
    }
    RUPX_CHECK(total == 10000000000000000ULL);
    RUPX_CHECK(total == RUPX_MAX_SUPPLY);
}

RUPX_TEST(test_schedule_edges) {
    RUPX_CHECK(rupx_subsidy(0) == 0);
    RUPX_CHECK(rupx_subsidy(1) == 19025875190ULL);
    RUPX_CHECK(rupx_subsidy(525599) == 19025875190ULL);
    RUPX_CHECK(rupx_subsidy(525600) == 19025875190ULL + 136000ULL);
    RUPX_CHECK(rupx_subsidy(525601) == 0);
    RUPX_CHECK(rupx_subsidy(UINT64_MAX) == 0);
}

int main(void) {
    RUPX_RUN(test_total_supply);
    RUPX_RUN(test_schedule_edges);
    return RUPX_TEST_RESULT();
}
