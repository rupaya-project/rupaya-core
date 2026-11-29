/* Minimal test runner. Each test file defines tests with RUPX_TEST and ends with RUPX_TEST_MAIN. */
#ifndef RUPX_TEST_H
#define RUPX_TEST_H

#include <stdio.h>
#include <string.h>

static int rupx_test_failures = 0;
static int rupx_test_checks = 0;

#define RUPX_CHECK(cond)                                                          \
    do {                                                                          \
        rupx_test_checks++;                                                       \
        if (!(cond)) {                                                            \
            rupx_test_failures++;                                                 \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                         \
    } while (0)

#define RUPX_CHECK_EQ_INT(a, b)                                                   \
    do {                                                                          \
        long long rupx_a_ = (long long)(a), rupx_b_ = (long long)(b);             \
        rupx_test_checks++;                                                       \
        if (rupx_a_ != rupx_b_) {                                                 \
            rupx_test_failures++;                                                 \
            fprintf(stderr, "%s:%d: %s == %s failed (%lld != %lld)\n", __FILE__,  \
                    __LINE__, #a, #b, rupx_a_, rupx_b_);                          \
        }                                                                         \
    } while (0)

#define RUPX_CHECK_EQ_BYTES(a, b, n)                                              \
    do {                                                                          \
        rupx_test_checks++;                                                       \
        if (memcmp((a), (b), (n)) != 0) {                                         \
            rupx_test_failures++;                                                 \
            fprintf(stderr, "%s:%d: bytes %s != %s (%zu bytes)\n", __FILE__,      \
                    __LINE__, #a, #b, (size_t)(n));                               \
        }                                                                         \
    } while (0)

#define RUPX_TEST(name) static void name(void)

#define RUPX_RUN(name)                                                            \
    do {                                                                          \
        int rupx_before_ = rupx_test_failures;                                    \
        name();                                                                   \
        printf("%s %s\n", rupx_test_failures == rupx_before_ ? "PASS" : "FAIL", #name); \
    } while (0)

#define RUPX_TEST_RESULT()                                                        \
    (printf("%d checks, %d failures\n", rupx_test_checks, rupx_test_failures),    \
     rupx_test_failures == 0 ? 0 : 1)

#endif
