/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#include <mrX/kernel/mr_ref.h>
#if defined(MR_USE_TEST_PTHREAD)
#include <pthread.h>
#include <mrX/libc/mr_atomic.h>
#endif /* defined(MR_USE_TEST_PTHREAD) */

static void test_ref_stub_release(mr_ref_t *ref) {
    *ref = 0xdeadbeef;
}

MR_TEST(ref, static_init) {
    static mr_ref_t r = MR_REF_INIT();

    /* Check static init */
    MR_TEST_ASSERT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 1);
}

MR_TEST(ref, init) {
    mr_ref_t r;

    /* Init reference count */
    mr_ref_init(&r);
    MR_TEST_ASSERT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 1);
}

MR_TEST(ref, get) {
    mr_ref_t r;

    /* Init reference count */
    mr_ref_init(&r);
    MR_TEST_ASSERT_EQ_INT(mr_ref_get(&r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 2);
    MR_TEST_ASSERT_EQ_INT(mr_ref_get(&r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 3);
}

MR_TEST(ref, put) {
    mr_ref_t r;

    /* Init reference count */
    mr_ref_init(&r);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, test_ref_stub_release), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(r & 0xffffffff, 0xdeadbeef);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, test_ref_stub_release), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(r & 0xffffffff, 0xdeadbeef - 1);
}

MR_TEST(ref, get_fail) {
    mr_ref_t r;

    /* Init reference count */
    mr_ref_init(&r);
    mr_ref_put(&r, test_ref_stub_release);
    MR_TEST_ASSERT_EQ_INT(mr_ref_get(&r), MR_FALSE);
}

MR_TEST(ref, put_not_last) {
    mr_ref_t r;

    /* Init reference count */
    mr_ref_init(&r);
    MR_TEST_ASSERT_EQ_INT(mr_ref_get(&r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 2);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, test_ref_stub_release), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 1);
    MR_TEST_ASSERT_EQ_INT(mr_ref_get(&r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, MR_NULL), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, test_ref_stub_release), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_IS_INITED(r), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_ref_get(&r), MR_FALSE);
}

#if defined(MR_USE_TEST_PTHREAD)
#define REF_MT_THREADS                  (4)
#define REF_MT_ITERS                    (20000)

static void *ref_mt_worker(void *arg) {
    mr_ref_t *ref;
    int i;

    ref = arg;

    for (i = 0; i < REF_MT_ITERS; i++) {
        if (mr_ref_get(ref) == MR_TRUE) {
            mr_ref_put(ref, MR_NULL);
        }
    }
    return MR_NULL;
}

MR_TEST(ref, concurrent_get_put) {
    pthread_t threads[REF_MT_THREADS];
    int created;
    mr_ref_t r;
    int ret;
    int i;

    /* Init reference count */
    mr_ref_init(&r);
    for (created = i = 0; i < REF_MT_THREADS; i++) {
        ret = pthread_create(&threads[i], MR_NULL, ref_mt_worker, (void *)&r);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        created++;
    }
    for (i = 0; i < created; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(threads[i], MR_NULL), 0);
    }
    if (created != REF_MT_THREADS) {
        return;
    }
    MR_TEST_ASSERT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 1);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, test_ref_stub_release), MR_TRUE);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */

/* Helpers */
static int test_ref_deep_release_calls;
static int test_ref_deep_release_inited;
static int test_ref_deep_release_count;

static void test_ref_deep_release_reinit(mr_ref_t *ref) {
    test_ref_deep_release_calls++;
    test_ref_deep_release_inited = MR_REF_IS_INITED(*ref);
    test_ref_deep_release_count = (int)MR_REF_COUNT(*ref);
    mr_ref_init(ref);
}

static void test_ref_deep_release_marker(mr_ref_t *ref) {
    test_ref_deep_release_calls++;
    *ref = 0xdeadbeef;
}

/* Tests */
#if defined(MR_USE_REF_LONG_COUNT)
MR_TEST(ref, long_count_layout) {
    mr_ref_t r;

    /* Init reference count */
    MR_TEST_ASSERT_EQ_UINT(MR_REF_MAGIC, 0x6d720000U);
    MR_TEST_ASSERT_EQ_UINT(MR_REF_MAGIC_MASK, 0xffff0000U);
    MR_TEST_ASSERT_EQ_UINT(MR_REF_COUNT_MAX, 0xffffU);
    mr_ref_init(&r);
    MR_TEST_EXPECT_EQ_UINT((mr_uint64_t)r, 0x6d720001U);
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(MR_REF_COUNT(r), 1);
}
#else
MR_TEST(ref, short_count_layout) {
    MR_TEST_ASSERT_EQ_UINT(MR_REF_MAGIC, 0x6d725800U);
    MR_TEST_ASSERT_EQ_UINT(MR_REF_MAGIC_MASK, 0xffffff00U);
    MR_TEST_ASSERT_EQ_UINT(MR_REF_COUNT_MAX, 0xffU);
}
#endif /* defined(MR_USE_REF_LONG_COUNT) */

MR_TEST(ref, count_max_roundtrip) {
    mr_uint32_t i;
    mr_ref_t r;

    /* Init reference count */
    test_ref_deep_release_calls = 0;
    mr_ref_init(&r);

    /* Increment up to the configured maximum count without crossing it */
    for (i = 0; i < (MR_REF_COUNT_MAX - 1U); i++) {
        if (mr_ref_get(&r) != MR_TRUE) {
            break;
        }
    }
    MR_TEST_EXPECT_EQ_UINT(i, MR_REF_COUNT_MAX - 1U);
    MR_TEST_EXPECT_EQ_UINT((mr_uint64_t)MR_REF_COUNT(r), MR_REF_COUNT_MAX);
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);

    /* Decrement back to one reference without releasing */
    for (i = 0; i < (MR_REF_COUNT_MAX - 1U); i++) {
        if (mr_ref_put(&r, MR_NULL) != MR_FALSE) {
            break;
        }
    }
    MR_TEST_EXPECT_EQ_UINT(i, MR_REF_COUNT_MAX - 1U);
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(MR_REF_COUNT(r), 1);
    MR_TEST_EXPECT_EQ_INT(mr_ref_put(&r, test_ref_deep_release_reinit),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ref_deep_release_calls, 1);
}

MR_TEST(ref, get_at_max_count) {
    mr_ref_t r;

    mr_atomic_init(&r, MR_REF_MAGIC | MR_REF_COUNT_MAX);
#if (!defined(MR_USE_ASSERT) && !defined(MR_USE_ASSERT_STD)                    \
     && !defined(MR_USE_ASSERT_3RD))                                           \
    || (defined(MR_USE_ASSERT_STD) && defined(NDEBUG))
    /* Repeated attempts must leave the ref intact */
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(MR_REF_COUNT(r), MR_REF_COUNT_MAX);
#endif

    /* Putting one ref makes room for another get */
    MR_TEST_EXPECT_EQ_INT(mr_ref_put(&r, MR_NULL), MR_FALSE);
    MR_TEST_EXPECT_EQ_UINT(MR_REF_COUNT(r), MR_REF_COUNT_MAX - 1U);
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(MR_REF_COUNT(r), MR_REF_COUNT_MAX);
}

MR_TEST(ref, put_null_last_lifecycle) {
    mr_ref_t r;

    /* Init reference count */
    mr_ref_init(&r);
    /* A null release drains the count without ending the marked lifecycle */
    MR_TEST_EXPECT_EQ_INT(mr_ref_put(&r, MR_NULL), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(r), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(MR_REF_COUNT(r), 0);
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_FALSE);
}

MR_TEST(ref, put_below_zero_magic_underflow) {
    mr_ref_t r;

    /* Init reference count */
    mr_ref_init(&r);
    mr_ref_put(&r, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 0);

    /* Putting a zero count underflows and invalidates the magic field */
    MR_TEST_EXPECT_EQ_INT(mr_ref_put(&r, MR_NULL), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(r), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_FALSE);
}

MR_TEST(ref, release_callback_and_reuse) {
    mr_ref_t r;

    /* Init reference count */
    test_ref_deep_release_calls = 0;
    mr_ref_init(&r);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, test_ref_deep_release_reinit),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ref_deep_release_calls, 1);
    /* The callback must observe the cleared magic and a zero count */
    MR_TEST_EXPECT_EQ_INT(test_ref_deep_release_inited, MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(test_ref_deep_release_count, 0);

    /* The ref re-initialized by the callback must be reusable */
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(MR_REF_COUNT(r), 2);
    MR_TEST_EXPECT_EQ_INT(mr_ref_put(&r, MR_NULL), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_ref_put(&r, test_ref_deep_release_reinit),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ref_deep_release_calls, 2);
}

MR_TEST(ref, release_not_recalled_after_death) {
    mr_ref_t r;
    int i;

    /* Init reference count */
    test_ref_deep_release_calls = 0;
    mr_ref_init(&r);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, test_ref_deep_release_marker),
                          MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(test_ref_deep_release_calls, 1);

    /* Further puts on the dead ref must not invoke the release again */
    for (i = 0; i < 3; i++) {
        MR_TEST_EXPECT_EQ_INT(mr_ref_put(&r, test_ref_deep_release_marker),
                              MR_FALSE);
    }
    MR_TEST_EXPECT_EQ_INT(test_ref_deep_release_calls, 1);
}

MR_TEST(ref, zero_inited_ref) {
    mr_ref_t r;

    /* Init atomic value */
    mr_atomic_init(&r, 0);
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(r), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_ref_put(&r, test_ref_deep_release_reinit),
                          MR_FALSE);

    /* The dead ref must stay dead after rejected operations */
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(r), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_FALSE);
}

MR_TEST(ref, interleaved_balance) {
    mr_ref_t r;

    /* Init reference count */
    test_ref_deep_release_calls = 0;
    mr_ref_init(&r);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 1);
    MR_TEST_ASSERT_EQ_INT(mr_ref_get(&r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_ref_get(&r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 3);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, MR_NULL), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 2);
    MR_TEST_ASSERT_EQ_INT(mr_ref_get(&r), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 3);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, MR_NULL), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, test_ref_deep_release_marker),
                          MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(MR_REF_COUNT(r), 1);
    MR_TEST_EXPECT_EQ_INT(mr_ref_put(&r, test_ref_deep_release_marker),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ref_deep_release_calls, 1);
}

MR_TEST(ref, get_on_dead_marker_ref) {
    mr_ref_t r;

    /* Init reference count */
    test_ref_deep_release_calls = 0;
    mr_ref_init(&r);
    MR_TEST_ASSERT_EQ_INT(mr_ref_put(&r, test_ref_deep_release_marker),
                          MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(test_ref_deep_release_calls, 1);

    /* Repeated gets on the dead marker value must keep failing */
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&r), MR_FALSE);
}

#if defined(MR_USE_TEST_PTHREAD)
typedef struct mt_ref_ctx {
    mr_ref_t ref;
    mr_atomic_t releases;
    mr_atomic_t start;
} mt_ref_ctx_t;

static void mt_ref_release(mr_ref_t *ref) {
    mt_ref_ctx_t *ctx;
    mr_ref_t *target;

    target = ref;

    /* MR_CONTAINER_OF returns void*, assign to a typed pointer first */
    ctx = (mt_ref_ctx_t *)MR_CONTAINER_OF(target, mt_ref_ctx_t, ref);
    mr_atomic_fetch_add(&ctx->releases, 1);
}

static void *mt_ref_put_worker(void *argument) {
    mt_ref_ctx_t *ctx;

    ctx = argument;

    while (mr_atomic_load(&ctx->start) == 0) {
    }
    mr_ref_put(&ctx->ref, mt_ref_release);
    return MR_NULL;
}

static void mt_ref_run_putters(volatile mr_uint32_t *__test_status,
                               mt_ref_ctx_t *ctx, int count) {
    pthread_t threads[REF_MT_THREADS];
    int created;
    int ret;
    int i;

    created = 0;

    mr_atomic_init(&ctx->start, 0);
    for (i = 0; i < count; i++) {
        ret = pthread_create(&threads[i], MR_NULL, mt_ref_put_worker, ctx);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        created++;
    }
    mr_atomic_store(&ctx->start, 1);
    for (i = 0; i < created; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(threads[i], MR_NULL), 0);
    }
}

MR_TEST(ref, mt_release_race_to_zero) {
    mt_ref_ctx_t ctx;

    /* Init reference count */
    mr_ref_init(&ctx.ref);
    mr_atomic_init(&ctx.releases, 0);

    /* Take one extra reference so the count is two before the race */
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&ctx.ref), MR_TRUE);
    mt_ref_run_putters(__test_status, &ctx, 2);

    /* Exactly one put must observe the last reference and release it */
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.releases), 1);
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)MR_REF_COUNT(ctx.ref), 0);
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)MR_REF_IS_INITED(ctx.ref), MR_FALSE);
}

MR_TEST(ref, mt_put_below_zero) {
    mt_ref_ctx_t ctx;

    /* Init reference count */
    mr_ref_init(&ctx.ref);
    mr_atomic_init(&ctx.releases, 0);

    /* The count is one, so all puts after the releasing put are API misuse */
    mt_ref_run_putters(__test_status, &ctx, REF_MT_THREADS);

    /* Exactly one release fires and the underflowed ref can not be revived */
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.releases), 1);
    MR_TEST_EXPECT_EQ_INT(MR_REF_IS_INITED(ctx.ref), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_ref_get(&ctx.ref), MR_FALSE);
    /* Safe drain: the release callback owns no memory, reinit is harmless */
    mr_ref_init(&ctx.ref);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */
#endif /* defined(MR_USE_TEST) */
