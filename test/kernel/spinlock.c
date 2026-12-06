/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#include <mrX/kernel/mr_spinlock.h>
#if defined(MR_USE_TEST_PTHREAD)
#include <pthread.h>
#endif /* defined(MR_USE_TEST_PTHREAD) */

MR_TEST(spinlock, static_init) {
    static mr_spinlock_t lock = MR_SPINLOCK_INIT();

    /* Check spinlock locked */
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
}

MR_TEST(spinlock, lock_unlock) {
    mr_spinlock_t lock;

    /* Init spinlock */
    mr_spinlock_init(&lock);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);

    /* Lock spinlock */
    mr_spinlock_lock(&lock);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock), 1);

    /* Unlock spinlock */
    mr_spinlock_unlock(&lock);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
}

MR_TEST(spinlock, try_lock) {
    mr_spinlock_t lock;

    /* Init spinlock */
    mr_spinlock_init(&lock);

    /* Try lock on a free lock must succeed */
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_try_lock(&lock), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 1);

    /* Try lock on a held lock must fail without spinning */
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_try_lock(&lock), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 1);

    /* The lock must be usable again after unlock */
    mr_spinlock_unlock(&lock);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_try_lock(&lock), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 1);
    mr_spinlock_unlock(&lock);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
}

MR_TEST(spinlock, irq_save_restore) {
    mr_spinlock_t lock;
    int mask;

    /* Init spinlock */
    mr_spinlock_init(&lock);
    mask = mr_spinlock_lock_irqsave(&lock);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock), 1);

    /* Unlock spinlock IRQ restore */
    mr_spinlock_unlock_irqrestore(&lock, mask);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
}

MR_TEST(spinlock, repeated_lock_unlock) {
    mr_spinlock_t lock;
    int i;

    /* Init spinlock */
    mr_spinlock_init(&lock);
    for (i = 0; i < 32; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
        mr_spinlock_lock(&lock);
        MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 1);
        mr_spinlock_unlock(&lock);
    }
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
}

#if defined(MR_USE_TEST_PTHREAD)
#define SPINLOCK_MT_THREADS             (4)
#define SPINLOCK_MT_ITERS               (20000)

typedef struct spinlock_mt_ctx {
    mr_spinlock_t *lock;
    int *counter;
    int iters;
} spinlock_mt_ctx_t;

static void *spinlock_mt_worker(void *arg) {
    spinlock_mt_ctx_t *ctx;
    int i;

    ctx = arg;

    for (i = 0; i < ctx->iters; i++) {
        mr_spinlock_lock(ctx->lock);
        (*ctx->counter)++;
        mr_spinlock_unlock(ctx->lock);
    }
    return MR_NULL;
}

MR_TEST(spinlock, concurrent_inc) {
    pthread_t threads[SPINLOCK_MT_THREADS];
    spinlock_mt_ctx_t ctx;
    mr_spinlock_t lock;
    int counter;
    int created;
    int ret;
    int i;

    /* Prepare test data */
    counter = 0;

    /* Init spinlock */
    mr_spinlock_init(&lock);
    ctx.lock = &lock;
    ctx.counter = &counter;
    ctx.iters = SPINLOCK_MT_ITERS;

    /* Start worker threads */
    for (created = i = 0; i < SPINLOCK_MT_THREADS; i++) {
        ret = pthread_create(&threads[i], MR_NULL, spinlock_mt_worker, &ctx);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        created++;
    }
    for (i = 0; i < created; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(threads[i], MR_NULL), 0);
    }
    if (created != SPINLOCK_MT_THREADS) {
        return;
    }
    MR_TEST_ASSERT_EQ_INT(counter, SPINLOCK_MT_THREADS * SPINLOCK_MT_ITERS);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */

MR_TEST(spinlock, unlock_without_lock) {
    mr_spinlock_t lock;

    /* Init spinlock */
    mr_spinlock_init(&lock);
    mr_spinlock_unlock(&lock);
    mr_spinlock_unlock(&lock);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock), 0);

    /* The lock must still work after stray unlocks */
    mr_spinlock_lock(&lock);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock), 1);
    mr_spinlock_unlock(&lock);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
}

MR_TEST(spinlock, locked_value_is_one) {
    mr_spinlock_t lock;

    /* Init spinlock */
    mr_spinlock_init(&lock);
    mr_spinlock_lock(&lock);
    MR_TEST_EXPECT_EQ_INT((int)mr_atomic_load(&lock), 1);
    mr_spinlock_unlock(&lock);
    MR_TEST_EXPECT_EQ_INT((int)mr_atomic_load(&lock), 0);
}

MR_TEST(spinlock, macro_and_function_init) {
    static mr_spinlock_t static_lock = MR_SPINLOCK_INIT();
    mr_spinlock_t lock;

    /* Init spinlock */
    MR_TEST_EXPECT_EQ_INT((int)mr_atomic_load(&static_lock), 0);
    mr_spinlock_init(&lock);
    MR_TEST_EXPECT_EQ_INT((int)mr_atomic_load(&lock), 0);

    /* Both initialization forms must produce a working lock */
    mr_spinlock_lock(&static_lock);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&static_lock), 1);
    mr_spinlock_unlock(&static_lock);
    mr_spinlock_lock(&lock);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock), 1);
    mr_spinlock_unlock(&lock);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
}

MR_TEST(spinlock, reinit_while_locked) {
    mr_spinlock_t lock;

    /* Init spinlock */
    mr_spinlock_init(&lock);
    mr_spinlock_lock(&lock);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 1);

    /* Re-initialization must reset the lock to the unlocked state */
    mr_spinlock_init(&lock);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
    mr_spinlock_lock(&lock);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock), 1);
    mr_spinlock_unlock(&lock);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock), 0);
}

MR_TEST(spinlock, irq_nested_distinct_locks) {
    mr_spinlock_t lock_a;
    mr_spinlock_t lock_b;
    int mask_a;
    int mask_b;

    /* Init spinlock */
    mr_spinlock_init(&lock_a);
    mr_spinlock_init(&lock_b);

    /* Lock spinlock IRQ save */
    mask_a = mr_spinlock_lock_irqsave(&lock_a);
    mask_b = mr_spinlock_lock_irqsave(&lock_b);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock_a), 1);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock_b), 1);
    /* Nested irqsave calls must return distinct nesting masks */
    MR_TEST_EXPECT_NE_INT(mask_a, mask_b);

    /* Unlock spinlock IRQ restore */
    mr_spinlock_unlock_irqrestore(&lock_b, mask_b);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock_b), 0);
    MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock_a), 1);
    mr_spinlock_unlock_irqrestore(&lock_a, mask_a);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock_a), 0);
}

MR_TEST(spinlock, alternate_two_locks) {
    mr_spinlock_t lock_a;
    mr_spinlock_t lock_b;
    int i;

    /* Init spinlock */
    mr_spinlock_init(&lock_a);
    mr_spinlock_init(&lock_b);
    for (i = 0; i < 50; i++) {
        mr_spinlock_lock(&lock_a);
        MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock_a), 1);
        MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock_b), 0);
        mr_spinlock_lock(&lock_b);
        MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock_a), 1);
        MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock_b), 1);
        mr_spinlock_unlock(&lock_a);
        MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock_a), 0);
        MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&lock_b), 1);
        mr_spinlock_unlock(&lock_b);
    }
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock_a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_spinlock_is_locked(&lock_b), 0);
}

MR_TEST(spinlock, many_independent_locks) {
    mr_spinlock_t locks[8];
    int i;

    /* Check many independent locks */
    for (i = 0; i < 8; i++) {
        mr_spinlock_init(&locks[i]);
    }
    for (i = 0; i < 8; i++) {
        mr_spinlock_lock(&locks[i]);
        MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&locks[i]), 1);
    }
    for (i = 0; i < 8; i++) {
        /* Unlocking one lock must not affect its siblings */
        mr_spinlock_unlock(&locks[i]);
    }
    for (i = 0; i < 8; i++) {
        MR_TEST_EXPECT_EQ_INT(mr_spinlock_is_locked(&locks[i]), 0);
    }
}

#if defined(MR_USE_TEST_PTHREAD)
#define SPINLOCK_MT_NEST_ITERS          (500)

typedef struct mt_spin_ctx {
    mr_spinlock_t lock_a;
    mr_spinlock_t lock_b;
    mr_uint32_t counter;
} mt_spin_ctx_t;

static void *mt_spin_nest_worker(void *argument) {
    mt_spin_ctx_t *ctx;
    int mask;
    int i;

    ctx = argument;

    for (i = 0; i < SPINLOCK_MT_NEST_ITERS; i++) {
        mask = mr_spinlock_lock_irqsave(&ctx->lock_a);
        mr_spinlock_lock(&ctx->lock_b);
        ctx->counter++;
        mr_spinlock_unlock(&ctx->lock_b);
        mr_spinlock_unlock_irqrestore(&ctx->lock_a, mask);
    }
    return MR_NULL;
}

static void *mt_spin_ordered_worker(void *argument) {
    mt_spin_ctx_t *ctx;
    int i;

    ctx = argument;

    for (i = 0; i < SPINLOCK_MT_NEST_ITERS; i++) {
        /* Every thread uses the same a then b order, no inversion exists */
        mr_spinlock_lock(&ctx->lock_a);
        mr_spinlock_lock(&ctx->lock_b);
        ctx->counter++;
        mr_spinlock_unlock(&ctx->lock_b);
        mr_spinlock_unlock(&ctx->lock_a);
    }
    return MR_NULL;
}

static void mt_spin_check_nested(volatile mr_uint32_t *__test_status,
                                 void *(*worker)(void *)) {
    pthread_t threads[SPINLOCK_MT_THREADS];
    mt_spin_ctx_t ctx;
    int created;
    int ret;
    int i;

    ctx = (mt_spin_ctx_t){0};
    created = 0;

    mr_spinlock_init(&ctx.lock_a);
    mr_spinlock_init(&ctx.lock_b);

    for (i = 0; i < SPINLOCK_MT_THREADS; i++) {
        ret = pthread_create(&threads[i], MR_NULL, worker, &ctx);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        created++;
    }
    for (i = 0; i < created; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(threads[i], MR_NULL), 0);
    }

    MR_TEST_EXPECT_EQ_UINT(ctx.counter,
                           (mr_uint32_t)(created * SPINLOCK_MT_NEST_ITERS));
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_spinlock_is_locked(&ctx.lock_a),
                           MR_FALSE);
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_spinlock_is_locked(&ctx.lock_b),
                           MR_FALSE);
}

MR_TEST(spinlock, mt_irqsave_nesting) {
    /* Check concurrent spin nested */
    mt_spin_check_nested(__test_status, mt_spin_nest_worker);
}

MR_TEST(spinlock, mt_two_lock_fixed_order) {
    /* Check concurrent spin nested */
    mt_spin_check_nested(__test_status, mt_spin_ordered_worker);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */
#endif /* defined(MR_USE_TEST) */
