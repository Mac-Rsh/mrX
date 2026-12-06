/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_ATOMIC) || defined(MR_USE_ATOMIC_3RD)
#include <mrX/libc/mr_atomic.h>

#if defined(MR_USE_ATOMIC)

MR_TEST(atomic, fetch_add) {
    mr_atomic_t v;

    /* Init atomic value */
    mr_atomic_init(&v, 10);
    MR_TEST_ASSERT_EQ_INT(mr_atomic_fetch_add(&v, 5), 10);
    MR_TEST_ASSERT_EQ_INT(v, 15);
}

MR_TEST(atomic, fetch_sub) {
    mr_atomic_t v;

    /* Init atomic value */
    mr_atomic_init(&v, 20);
    MR_TEST_ASSERT_EQ_INT(mr_atomic_fetch_sub(&v, 8), 20);
    MR_TEST_ASSERT_EQ_INT(v, 12);
}

MR_TEST(atomic, bitwise) {
    mr_atomic_t v;

    /* Init atomic value */
    mr_atomic_init(&v, 0x0F);
    MR_TEST_ASSERT_EQ_INT(mr_atomic_fetch_and(&v, 0x07), 0x0F);
    MR_TEST_ASSERT_EQ_INT(v, 0x07);

    /* Check atomic OR */
    MR_TEST_ASSERT_EQ_INT(mr_atomic_fetch_or(&v, 0x08), 0x07);
    MR_TEST_ASSERT_EQ_INT(v, 0x0F);

    /* Check atomic XOR */
    MR_TEST_ASSERT_EQ_INT(mr_atomic_fetch_xor(&v, 0x0F), 0x0F);
    MR_TEST_ASSERT_EQ_INT(v, 0x00);
}

MR_TEST(atomic, boundary_values) {
    mr_atomic_t old;
    mr_atomic_t v;

    /* Init atomic value */
    mr_atomic_init(&v, 0);
    MR_TEST_ASSERT_EQ_INT(mr_atomic_fetch_sub(&v, 1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_atomic_load(&v), -1);

    /* Exchange atomic value */
    old = mr_atomic_exchange(&v, 0x55AA);
    MR_TEST_ASSERT_EQ_INT(old, -1);
    MR_TEST_ASSERT_EQ_INT(mr_atomic_load(&v), 0x55AA);

    /* Check atomic addition */
    MR_TEST_ASSERT_EQ_INT(mr_atomic_fetch_add(&v, -0xAA), 0x55AA);
    MR_TEST_ASSERT_EQ_INT(mr_atomic_load(&v), 0x5500);
}

#if defined(MR_USE_TEST_PTHREAD)
#include <pthread.h>

#define ATOMIC_MT_THREADS               (4)
#define ATOMIC_MT_ITERS                 (20000)

typedef struct atomic_mt_ctx {
    mr_atomic_t *value;
    int iters;
} atomic_mt_ctx_t;

static void *atomic_mt_worker(void *arg) {
    atomic_mt_ctx_t *ctx;
    int i;

    ctx = arg;

    for (i = 0; i < ctx->iters; i++) {
        mr_atomic_fetch_add(ctx->value, 1);
    }
    return MR_NULL;
}

MR_TEST(atomic, concurrent_fetch_add) {
    pthread_t threads[ATOMIC_MT_THREADS];
    atomic_mt_ctx_t ctx;
    mr_atomic_t value;
    int ret;
    int i;

    /* Init atomic value */
    mr_atomic_init(&value, 0);
    ctx.value = &value;
    ctx.iters = ATOMIC_MT_ITERS;

    /* Start worker threads */
    for (i = 0; i < ATOMIC_MT_THREADS; i++) {
        ret = pthread_create(&threads[i], MR_NULL, atomic_mt_worker, &ctx);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }
    for (i = 0; i < ATOMIC_MT_THREADS; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(threads[i], MR_NULL), 0);
    }
    MR_TEST_ASSERT_EQ_INT(mr_atomic_load(&value),
                          ATOMIC_MT_THREADS * ATOMIC_MT_ITERS);
}

static void *atomic_mt_cas_worker(void *arg) {
    atomic_mt_ctx_t *ctx;
    mr_atomic_t expect;
    int i;

    ctx = arg;

    for (i = 0; i < ctx->iters; i++) {
        expect = mr_atomic_load(ctx->value);
        while (mr_atomic_compare_exchange(ctx->value, &expect, expect + 1)
               == MR_FALSE) {
        }
    }
    return MR_NULL;
}

MR_TEST(atomic, concurrent_compare_exchange) {
    pthread_t threads[ATOMIC_MT_THREADS];
    atomic_mt_ctx_t ctx;
    mr_atomic_t value;
    int ret;
    int i;

    /* Init atomic value */
    mr_atomic_init(&value, 0);
    ctx.value = &value;
    ctx.iters = ATOMIC_MT_ITERS;

    /* Start worker threads */
    for (i = 0; i < ATOMIC_MT_THREADS; i++) {
        ret = pthread_create(&threads[i], MR_NULL, atomic_mt_cas_worker, &ctx);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }
    for (i = 0; i < ATOMIC_MT_THREADS; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(threads[i], MR_NULL), 0);
    }
    MR_TEST_ASSERT_EQ_INT(mr_atomic_load(&value),
                          ATOMIC_MT_THREADS * ATOMIC_MT_ITERS);
}

static void *atomic_mt_xor_worker(void *arg) {
    atomic_mt_ctx_t *ctx;
    int i;

    ctx = arg;

    for (i = 0; i < ctx->iters; i++) {
        mr_atomic_fetch_xor(ctx->value, 1);
    }
    return MR_NULL;
}

MR_TEST(atomic, concurrent_fetch_xor) {
    pthread_t threads[ATOMIC_MT_THREADS];
    atomic_mt_ctx_t ctx;
    mr_atomic_t value;
    int ret;
    int i;

    /* Init atomic value */
    mr_atomic_init(&value, 0);
    ctx.value = &value;
    ctx.iters = ATOMIC_MT_ITERS;

    /* Start worker threads */
    for (i = 0; i < ATOMIC_MT_THREADS; i++) {
        ret = pthread_create(&threads[i], MR_NULL, atomic_mt_xor_worker, &ctx);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }
    for (i = 0; i < ATOMIC_MT_THREADS; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(threads[i], MR_NULL), 0);
    }
    MR_TEST_ASSERT_EQ_INT(mr_atomic_load(&value), 0);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */

#endif /* defined(MR_USE_ATOMIC) */

/* Both native atomic backends use the configured pointer width. */
#if defined(MR_USE_ARCH_64B)
#define ATOMIC_TEST_MIN                 MR_INT64_MIN
#define ATOMIC_TEST_MAX                 MR_INT64_MAX
#define ATOMIC_TEST_PATTERN             (0x5A5A5A5A5A5A5A5ALL)
#else
#define ATOMIC_TEST_MIN                 MR_INT32_MIN
#define ATOMIC_TEST_MAX                 MR_INT32_MAX
#define ATOMIC_TEST_PATTERN             (0x5A5A5A5A)
#endif /* defined(MR_USE_ARCH_64B) */

MR_TEST(atomic, min_max_store_load) {
    mr_atomic_t v;

    /* Init atomic value */
    mr_atomic_init(&v, 0);
    mr_atomic_store(&v, ATOMIC_TEST_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_MAX);
    mr_atomic_store(&v, ATOMIC_TEST_MIN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_MIN);
    mr_atomic_store(&v, 0);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 0);
}

MR_TEST(atomic, init_macro_values) {
    mr_atomic_t a;
    mr_atomic_t b;
    mr_atomic_t c;

    /* Check init macro values */
    a = MR_ATOMIC_INIT(-1);
    b = MR_ATOMIC_INIT(0);
    c = MR_ATOMIC_INIT(ATOMIC_TEST_MAX);

    /* Load atomic value */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&a), -1);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&b), 0);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&c), ATOMIC_TEST_MAX);
}

MR_TEST(atomic, exchange_extremes) {
    mr_atomic_t v, old;

    /* Init atomic value */
    mr_atomic_init(&v, ATOMIC_TEST_MAX);
    old = mr_atomic_exchange(&v, ATOMIC_TEST_MIN);
    MR_TEST_EXPECT_EQ_INT(old, ATOMIC_TEST_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_MIN);

    /* Exchange atomic value */
    old = mr_atomic_exchange(&v, 0);
    MR_TEST_EXPECT_EQ_INT(old, ATOMIC_TEST_MIN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 0);
}

MR_TEST(atomic, cas_success_keeps_expect) {
    mr_atomic_t v, expect;

    /* Init atomic value */
    mr_atomic_init(&v, 5);
    expect = 5;
    MR_TEST_EXPECT_EQ_INT(mr_atomic_compare_exchange(&v, &expect, 6), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 6);
    /* The expected value must not be modified on success */
    MR_TEST_EXPECT_EQ_INT(expect, 5);
}

MR_TEST(atomic, cas_failure_refreshes_expect) {
    mr_atomic_t v, expect;

    /* Init atomic value */
    mr_atomic_init(&v, 7);
    expect = 8;
    MR_TEST_EXPECT_EQ_INT(mr_atomic_compare_exchange(&v, &expect, 9), MR_FALSE);
    /* The atomic must keep its value on failure */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 7);
    /* The expected value must be refreshed with the current value */
    MR_TEST_EXPECT_EQ_INT(expect, 7);

    /* The refreshed expected value makes the next attempt succeed */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_compare_exchange(&v, &expect, 9), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 9);
}

MR_TEST(atomic, cas_extreme_patterns) {
    mr_atomic_t v, expect;

    /* Init atomic value */
    mr_atomic_init(&v, ATOMIC_TEST_MIN);
    expect = ATOMIC_TEST_MIN;
    /* Only the desired value is stored, no arithmetic happens */
    MR_TEST_EXPECT_EQ_INT(
        mr_atomic_compare_exchange(&v, &expect, ATOMIC_TEST_MAX), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_MAX);

    /* Compare and exchange */
    expect = 0;
    MR_TEST_EXPECT_EQ_INT(mr_atomic_compare_exchange(&v, &expect, 1), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(expect, ATOMIC_TEST_MAX);
}

MR_TEST(atomic, fetch_add_zero_and_extremes) {
    mr_atomic_t v;

    /* Init atomic value */
    mr_atomic_init(&v, 42);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_add(&v, 0), 42);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 42);

    /* Store atomic value */
    mr_atomic_store(&v, ATOMIC_TEST_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_add(&v, 0), ATOMIC_TEST_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_MAX);
}

MR_TEST(atomic, add_sub_negative_equivalence) {
    mr_atomic_t v;

    /* Init atomic value */
    mr_atomic_init(&v, 100);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_add(&v, -30), 100);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 70);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_sub(&v, -30), 70);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 100);

    /* Sub of a positive value matches add of a negative value */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_sub(&v, 25), 100);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 75);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_add(&v, -25), 75);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 50);
}

MR_TEST(atomic, fetch_wrap_extremes) {
    mr_atomic_t v;

    /* Init atomic value */
    mr_atomic_init(&v, ATOMIC_TEST_MAX);
    /* Two's complement wrap is the expected behavior on this platform,
       adding 1 to the maximum wraps to the minimum */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_add(&v, 1), ATOMIC_TEST_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_MIN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_sub(&v, 1), ATOMIC_TEST_MIN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_MAX);
}

MR_TEST(atomic, bitwise_extremes) {
    mr_atomic_t v;

    /* AND with zero clears everything */
    mr_atomic_init(&v, ATOMIC_TEST_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_and(&v, 0), ATOMIC_TEST_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 0);

    /* OR with all ones sets everything */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_or(&v, -1), 0);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), -1);

    /* XOR with all ones inverts every bit */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_xor(&v, -1), -1);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 0);

    /* Identity operations keep the value and return the old value */
    mr_atomic_store(&v, ATOMIC_TEST_PATTERN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_and(&v, -1), ATOMIC_TEST_PATTERN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_or(&v, 0), ATOMIC_TEST_PATTERN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_xor(&v, 0), ATOMIC_TEST_PATTERN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_PATTERN);
}

MR_TEST(atomic, bitwise_sign_and_low_bit) {
    mr_atomic_t v;

    /* Set the sign bit on a zero value */
    mr_atomic_init(&v, 0);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_or(&v, ATOMIC_TEST_MIN), 0);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_MIN);

    /* AND keeps only the sign bit */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_and(&v, ATOMIC_TEST_MIN),
                          ATOMIC_TEST_MIN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), ATOMIC_TEST_MIN);

    /* XOR clears the sign bit again */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_xor(&v, ATOMIC_TEST_MIN),
                          ATOMIC_TEST_MIN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 0);

    /* Lowest bit toggle round trip */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_xor(&v, 1), 0);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 1);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_xor(&v, 1), 1);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 0);
}

MR_TEST(atomic, bit32_boundary_values) {
    mr_atomic_t v;

    /* Init atomic value */
    mr_atomic_init(&v, 0);
    mr_atomic_store(&v, MR_INT32_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), MR_INT32_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_add(&v, 1), MR_INT32_MAX);
#if defined(MR_USE_ARCH_64B)
    /* Crossing the 32-bit boundary does not wrap a 64-bit atomic. */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), (mr_int64_t)MR_INT32_MAX + 1);
    mr_atomic_store(&v, MR_UINT32_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), MR_UINT32_MAX);
#else
    /* Store atomic value */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), MR_INT32_MIN);
    mr_atomic_store(&v, -1);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), -1);
#endif /* defined(MR_USE_ARCH_64B) */

    mr_atomic_store(&v, MR_INT32_MIN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), MR_INT32_MIN);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_fetch_sub(&v, 1), MR_INT32_MIN);
#if defined(MR_USE_ARCH_64B)
    /* Load atomic value */
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), (mr_int64_t)MR_INT32_MIN - 1);
#else
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), MR_INT32_MAX);
#endif /* defined(MR_USE_ARCH_64B) */
}

MR_TEST(atomic, load_store_sequence) {
    mr_atomic_t v;
    int i;

    /* Init atomic value */
    mr_atomic_init(&v, 0);
    for (i = 0; i < 8; i++) {
        mr_atomic_store(&v, i * 3 - 7);
        MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), i * 3 - 7);
    }
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&v), 7 * 3 - 7);
}
#endif /* defined(MR_USE_ATOMIC) || defined(MR_USE_ATOMIC_3RD) */
#endif /* defined(MR_USE_TEST) */
