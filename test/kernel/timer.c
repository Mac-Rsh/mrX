/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_TIMER)
#include <mrX/kernel/mr_timer.h>
#include <mrX/kernel/mr_clock.h>

typedef struct test_timer_ctx {
    mr_timer_t *last_timer;
} test_timer_ctx_t;

static const mr_clazz_t test_timer_clazz
    = MR_CLAZZ_INIT("test_timer", MR_NULL, MR_CLAZZES_STATIK(timer));

static void test_timer_entry(mr_timer_t *timer, void *param) {
    test_timer_ctx_t *ctx;

    ctx = param;

    if (ctx == MR_NULL) {
        return;
    }
    ctx->last_timer = timer;
}

static void test_timer_rearm_entry(mr_timer_t *timer, void *param) {
    int *count;

    count = param;

    (*count)++;
    if (*count == 1) {
        mr_timer_start(timer);
    }
}

static void test_timer_stop_entry(mr_timer_t *timer, void *param) {
    int *count;

    count = param;

    (*count)++;
    mr_timer_stop(timer);
}

MR_TEST(timer, derive_init) {
    static mr_timer_t timer = MR_TIMER_DERIVE_INIT(
        &timer, &test_timer_clazz, test_timer_entry, MR_NULL, 1);
    mr_timer_t runtime_timer;
    mr_err_t ret;

    /* Check derived initialization */
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&timer), &test_timer_clazz);

    /* Init derived timer */
    ret = mr_timer_derive_init(&runtime_timer, MR_CLAZZES_DYNAMIC(timer),
                               test_timer_entry, MR_NULL, 1);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
    ret = mr_timer_derive_init(&runtime_timer, &test_timer_clazz,
                               test_timer_entry, MR_NULL, 1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&runtime_timer), &test_timer_clazz);
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&runtime_timer), 0);
}

MR_TEST(timer, init_del) {
    mr_timer_t timer;
    mr_err_t ret;

    /* Init timer */
    ret = mr_timer_init(&timer, test_timer_entry, (void *)0x1234, 1000);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&timer), MR_TRUE);
    MR_TEST_ASSERT_EQ_UINT(timer.itick, 1000);

    /* Delete timer */
    ret = mr_timer_del(&timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&timer), MR_FALSE);
}

MR_TEST(timer, create_del) {
    mr_timer_t *timer;
    mr_err_t ret;

    /* Create timer */
    timer = mr_timer_create(test_timer_entry, (void *)0x5678, 2000);
    MR_TEST_ASSERT_NE_PTR(timer, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(timer), MR_TRUE);
    MR_TEST_ASSERT_EQ_UINT(timer->itick, 2000);

    /* Delete timer */
    ret = mr_timer_del(timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(timer, start_stop) {
    test_timer_ctx_t ctx;
    mr_timer_t timer1;
    int timer1_inited;
    mr_timer_t timer;
    int timer_inited;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_timer_ctx_t){0};

    /* Prepare test data */
    timer_inited = MR_FALSE;
    timer1_inited = MR_FALSE;

    /* Init timer */
    ret = mr_timer_init(&timer, test_timer_entry, &ctx, 2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    timer_inited = MR_TRUE;

    /* Start timer */
    ret = mr_timer_start(&timer);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Init timer */
    ret = mr_timer_init(&timer1, test_timer_entry, &ctx, 2);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    timer1_inited = MR_TRUE;
    ret = mr_timer_start(&timer1);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_timer_del(&timer1);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    timer1_inited = MR_FALSE;

    ret = mr_timer_init(&timer1, test_timer_entry, &ctx, 1);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    timer1_inited = MR_TRUE;
    ret = mr_timer_start(&timer1);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_timer_del(&timer1);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    timer1_inited = MR_FALSE;

    /* Increase clock */
    ctx.last_timer = MR_NULL;
    mr_clock_increase(2);
    MR_TEST_EXPECT_EQ_PTR(ctx.last_timer, &timer);

    /* Stop timer */
    ret = mr_timer_stop(&timer);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
_exit:
    /* Delete timer */
    if (timer1_inited == MR_TRUE) {
        ret = mr_timer_del(&timer1);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
    }
    if (timer_inited == MR_TRUE) {
        ret = mr_timer_del(&timer);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
    }
}

MR_TEST(timer, tick_get_set) {
    mr_timer_t timer;
    mr_tick_t tick;
    mr_err_t ret;

    /* Init timer */
    ret = mr_timer_init(&timer, test_timer_entry, MR_NULL, 500);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check tick of timer */
    tick = mr_timer_tick(&timer);
    MR_TEST_ASSERT_EQ_UINT(tick, 500);

    /* Set timer tick */
    ret = mr_timer_tick_set(&timer, 1500);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check tick of timer */
    tick = mr_timer_tick(&timer);
    MR_TEST_ASSERT_EQ_UINT(tick, 1500);

    /* Delete timer */
    ret = mr_timer_del(&timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(timer, periodic) {
    test_timer_ctx_t ctx;
    mr_timer_t timer;
    int timer_inited;
    mr_err_t ret;
    int i;

    /* Init test data */
    ctx = (test_timer_ctx_t){0};

    /* Prepare test data */
    timer_inited = MR_FALSE;

    /* Init timer */
    ret = mr_timer_init(&timer, test_timer_entry, &ctx, 1 | MR_TIMER_PERIODIC);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    timer_inited = MR_TRUE;

    /* Start timer */
    ret = mr_timer_start(&timer);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Check timer periodic */
    for (i = 0; i < 10; i++) {
        ctx.last_timer = MR_NULL;
        mr_clock_increase(1);
        MR_TEST_EXPECT_EQ_PTR(ctx.last_timer, &timer);
    }

    /* Stop timer */
    ret = mr_timer_stop(&timer);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
_exit:
    /* Delete timer */
    if (timer_inited == MR_TRUE) {
        ret = mr_timer_del(&timer);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
    }
}

MR_TEST(timer, oneshot_does_not_repeat) {
    test_timer_ctx_t ctx;
    mr_timer_t timer;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_timer_ctx_t){0};

    /* Init timer */
    ret = mr_timer_init(&timer, test_timer_entry, &ctx, 1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Start timer */
    ret = mr_timer_start(&timer);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_TRUE);

    /* Increase clock */
    ctx.last_timer = MR_NULL;
    mr_clock_increase(1);
    MR_TEST_EXPECT_EQ_PTR(ctx.last_timer, &timer);
    MR_TEST_EXPECT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_FALSE);

    ctx.last_timer = MR_NULL;
    mr_clock_increase(1);
    MR_TEST_EXPECT_EQ_PTR(ctx.last_timer, MR_NULL);

    /* Delete timer */
    ret = mr_timer_del(&timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(timer, restart) {
    test_timer_ctx_t ctx;
    mr_timer_t timer;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_timer_ctx_t){0};

    /* Init timer */
    ret = mr_timer_init(&timer, test_timer_entry, &ctx, 5);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_timer_start(&timer);
    MR_TEST_EXPECT_EQ_INT(ret, 0);

    /* Increase clock */
    mr_clock_increase(2);
    ret = mr_timer_start(&timer);
    MR_TEST_EXPECT_EQ_INT(ret, 0);

    ctx.last_timer = MR_NULL;
    mr_clock_increase(2);
    MR_TEST_EXPECT_EQ_PTR(ctx.last_timer, MR_NULL);

    ctx.last_timer = MR_NULL;
    mr_clock_increase(3);
    MR_TEST_EXPECT_EQ_PTR(ctx.last_timer, &timer);

    /* Delete timer */
    ret = mr_timer_del(&timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(timer, oneshot_rearm_from_entry) {
    mr_timer_t timer;
    mr_err_t ret;
    int count;

    /* Prepare test data */
    count = 0;

    /* Init timer */
    ret = mr_timer_init(&timer, test_timer_rearm_entry, &count, 2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);

    /* Increase clock */
    mr_clock_increase(2);
    MR_TEST_ASSERT_EQ_INT(count, 1);
    MR_TEST_ASSERT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_TRUE);
    mr_clock_increase(1);
    MR_TEST_ASSERT_EQ_INT(count, 1);
    mr_clock_increase(1);
    MR_TEST_ASSERT_EQ_INT(count, 2);
    MR_TEST_ASSERT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_FALSE);

    /* Delete timer */
    ret = mr_timer_del(&timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(timer, periodic_stop_from_entry) {
    mr_timer_t timer;
    mr_err_t ret;
    int count;

    /* Prepare test data */
    count = 0;

    /* Init timer */
    ret = mr_timer_init(&timer, test_timer_stop_entry, &count,
                        1 | MR_TIMER_PERIODIC);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);

    /* Increase clock */
    mr_clock_increase(1);
    MR_TEST_ASSERT_EQ_INT(count, 1);
    MR_TEST_ASSERT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_FALSE);
    mr_clock_increase(3);
    MR_TEST_ASSERT_EQ_INT(count, 1);

    /* Delete timer */
    ret = mr_timer_del(&timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(timer, stop_idle_and_tick_set) {
    test_timer_ctx_t ctx;
    mr_timer_t timer;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_timer_ctx_t){0};

    /* Init timer */
    ret = mr_timer_init(&timer, test_timer_entry, &ctx, 3);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_timer_stop(&timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_FALSE);

    /* Start timer */
    ret = mr_timer_start(&timer);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_timer_tick_set(&timer, 7);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_UINT(mr_timer_tick(&timer), 7);
    MR_TEST_ASSERT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_FALSE);

    /* Increase clock */
    ctx.last_timer = MR_NULL;
    mr_clock_increase(7);
    MR_TEST_EXPECT_EQ_PTR(ctx.last_timer, MR_NULL);

    /* Delete timer */
    ret = mr_timer_del(&timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(timer, get_put) {
    mr_timer_t *timer;
    mr_err_t ret;

    /* Create timer */
    timer = mr_timer_create(test_timer_entry, MR_NULL, 4);
    MR_TEST_ASSERT_NE_PTR(timer, MR_NULL);
    MR_TEST_ASSERT_NE_PTR(mr_timer_get(timer), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_timer_put(timer), MR_FALSE);
    ret = mr_timer_del(timer);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

/* Helpers */
static int deep_timer_count_a;
static int deep_timer_count_b;
static mr_timer_t *deep_timer_order[8];
static int deep_timer_order_n;

static void deep_timer_mark_a(mr_timer_t *timer, void *param) {
    int *count;

    count = param;

    (*count)++;
    if (deep_timer_order_n < 8) {
        deep_timer_order[deep_timer_order_n++] = timer;
    }
}

static void deep_timer_mark_b(mr_timer_t *timer, void *param) {
    int *count;

    count = param;

    (*count)++;
    if (deep_timer_order_n < 8) {
        deep_timer_order[deep_timer_order_n++] = timer;
    }
}

static void deep_timer_start_other(mr_timer_t *timer, void *param) {
    mr_timer_t *other;

    other = param;

    (void)timer;
    deep_timer_count_a++;
    mr_timer_start(other);
}

static void deep_timer_rearm_entry(mr_timer_t *timer, void *param) {
    int *count;

    count = param;

    (*count)++;
    if (*count == 1) {
        mr_timer_tick_set(timer, 4);
        mr_timer_start(timer);
    }
}

MR_TEST(timer, deep_periodic_bit_preserved) {
    mr_timer_t *created;
    mr_timer_t timer;
    mr_err_t ret;

    /* Init timer */
    ret = mr_timer_init(&timer, deep_timer_mark_a, MR_NULL,
                        1000 | MR_TIMER_PERIODIC);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_UINT(mr_timer_tick(&timer), 1000 | MR_TIMER_PERIODIC);

    /* Create timer */
    created
        = mr_timer_create(deep_timer_mark_a, MR_NULL, 2000 | MR_TIMER_PERIODIC);
    MR_TEST_ASSERT_NE_PTR(created, MR_NULL);
    MR_TEST_ASSERT_EQ_UINT(mr_timer_tick(created), 2000 | MR_TIMER_PERIODIC);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(created), 0);
}

MR_TEST(timer, deep_oneshot_fire_window) {
    mr_timer_t timer;
    mr_err_t ret;
    int count;

    count = 0;

    /* Init timer */
    ret = mr_timer_init(&timer, deep_timer_mark_a, &count, 3);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);

    /* Increase clock */
    mr_clock_increase(2);
    MR_TEST_EXPECT_EQ_INT(count, 0);

    mr_clock_increase(1);
    MR_TEST_EXPECT_EQ_INT(count, 1);

    /* A oneshot timer must never refire */
    mr_clock_increase(4);
    MR_TEST_EXPECT_EQ_INT(count, 1);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer), 0);
}

MR_TEST(timer, deep_fire_order_two_oneshots) {
    mr_timer_t timer_a;
    mr_timer_t timer_b;
    mr_err_t ret;

    /* Init timer */
    deep_timer_order_n = 0;
    deep_timer_count_a = 0;
    deep_timer_count_b = 0;
    ret = mr_timer_init(&timer_a, deep_timer_mark_a, &deep_timer_count_a, 2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_timer_init(&timer_b, deep_timer_mark_b, &deep_timer_count_b, 4);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer_a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer_b), 0);

    /* Increase clock */
    mr_clock_increase(2);
    MR_TEST_EXPECT_EQ_INT(deep_timer_count_a, 1);
    MR_TEST_EXPECT_EQ_INT(deep_timer_count_b, 0);

    mr_clock_increase(2);
    MR_TEST_EXPECT_EQ_INT(deep_timer_count_a, 1);
    MR_TEST_EXPECT_EQ_INT(deep_timer_count_b, 1);
    /* The shorter deadline must have been serviced first */
    MR_TEST_EXPECT_EQ_INT(deep_timer_order_n, 2);
    MR_TEST_EXPECT_EQ_PTR(deep_timer_order[0], &timer_a);
    MR_TEST_EXPECT_EQ_PTR(deep_timer_order[1], &timer_b);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer_a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer_b), 0);
}

MR_TEST(timer, deep_same_deadline_fifo_order) {
    mr_timer_t timer_a;
    mr_timer_t timer_b;
    mr_err_t ret;

    /* Init timer */
    deep_timer_order_n = 0;
    deep_timer_count_a = 0;
    deep_timer_count_b = 0;
    ret = mr_timer_init(&timer_a, deep_timer_mark_a, &deep_timer_count_a, 1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_timer_init(&timer_b, deep_timer_mark_b, &deep_timer_count_b, 1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer_a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer_b), 0);

    /* Increase clock */
    mr_clock_increase(1);
    MR_TEST_EXPECT_EQ_INT(deep_timer_count_a, 1);
    MR_TEST_EXPECT_EQ_INT(deep_timer_count_b, 1);
    MR_TEST_EXPECT_EQ_INT(deep_timer_order_n, 2);
    MR_TEST_EXPECT_EQ_PTR(deep_timer_order[0], &timer_a);
    MR_TEST_EXPECT_EQ_PTR(deep_timer_order[1], &timer_b);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer_a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer_b), 0);
}

MR_TEST(timer, deep_periodic_count_window) {
    mr_timer_t timer;
    mr_err_t ret;
    int count;
    int i;

    count = 0;

    /* Init timer */
    ret = mr_timer_init(&timer, deep_timer_mark_a, &count,
                        2 | MR_TIMER_PERIODIC);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);

    /* Advance one tick per call so every period edge is checked, a single
       multi-tick increase fires a periodic timer only once per check */
    for (i = 0; i < 7; i++) {
        mr_clock_increase(1);
    }
    /* Expires at +2, +4 and +6 within the requested window */
    MR_TEST_EXPECT_GE_INT(count, 3);
    MR_TEST_EXPECT_LE_INT(count, 30);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer), 0);
}

MR_TEST(timer, deep_stop_prevents_expiry) {
    mr_timer_t timer;
    mr_err_t ret;
    int count;

    /* Prepare test data */
    count = 0;

    /* Init timer */
    ret = mr_timer_init(&timer, deep_timer_mark_a, &count, 3);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_stop(&timer), 0);

    /* Increase clock */
    mr_clock_increase(10);
    MR_TEST_EXPECT_EQ_INT(count, 0);
    MR_TEST_EXPECT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_FALSE);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer), 0);
}

MR_TEST(timer, deep_delete_running_prevents_expiry) {
    mr_timer_t timer;
    mr_err_t ret;
    int count;

    /* Prepare test data */
    count = 0;

    /* Init timer */
    ret = mr_timer_init(&timer, deep_timer_mark_a, &count, 3);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer), 0);

    /* Increase clock */
    mr_clock_increase(10);
    MR_TEST_ASSERT_EQ_INT(count, 0);
}

MR_TEST(timer, deep_tick_set_stops_running) {
    mr_timer_t timer;
    int snapshot;
    mr_err_t ret;
    int count;

    count = 0;

    /* Init timer */
    ret = mr_timer_init(&timer, deep_timer_mark_a, &count,
                        1 | MR_TIMER_PERIODIC);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);

    /* Increase clock */
    mr_clock_increase(1);
    MR_TEST_EXPECT_GE_INT(count, 1);

    /* Changing the tick must stop the timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_tick_set(&timer, 5), 0);
    MR_TEST_EXPECT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_FALSE);
    snapshot = count;

    /* Increase clock */
    mr_clock_increase(3);
    MR_TEST_EXPECT_EQ_INT(count, snapshot);

    /* Restarting uses the new period */
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);
    mr_clock_increase(4);
    MR_TEST_EXPECT_EQ_INT(count, snapshot);

    /* Increase clock */
    mr_clock_increase(1);
    MR_TEST_EXPECT_EQ_INT(count, snapshot + 1);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer), 0);
}

MR_TEST(timer, deep_rearm_with_new_period_in_entry) {
    mr_timer_t timer;
    mr_err_t ret;
    int count;

    /* Prepare test data */
    count = 0;

    /* Init timer */
    ret = mr_timer_init(&timer, deep_timer_rearm_entry, &count, 2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);

    /* Increase clock */
    mr_clock_increase(2);
    MR_TEST_EXPECT_EQ_INT(count, 1);
    MR_TEST_EXPECT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_TRUE);

    mr_clock_increase(2);
    MR_TEST_EXPECT_EQ_INT(count, 1);

    mr_clock_increase(2);
    MR_TEST_EXPECT_EQ_INT(count, 2);
    MR_TEST_EXPECT_EQ_INT(MR_TIMER_IS_TIMING(&timer), MR_FALSE);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer), 0);
}

MR_TEST(timer, deep_entry_starts_other_timer) {
    mr_timer_t timer_a;
    mr_timer_t timer_b;
    mr_err_t ret;

    /* Init timer */
    deep_timer_count_a = 0;
    deep_timer_count_b = 0;
    ret = mr_timer_init(&timer_a, deep_timer_start_other, &timer_b, 1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_timer_init(&timer_b, deep_timer_mark_b, &deep_timer_count_b, 2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer_a), 0);

    /* A fires and starts B with a two tick deadline from now */
    mr_clock_increase(1);
    MR_TEST_EXPECT_EQ_INT(deep_timer_count_a, 1);

    /* Increase clock */
    mr_clock_increase(1);
    MR_TEST_EXPECT_EQ_INT(deep_timer_count_b, 0);

    mr_clock_increase(1);
    MR_TEST_EXPECT_EQ_INT(deep_timer_count_b, 1);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer_a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer_b), 0);
}

MR_TEST(timer, deep_start_twice_single_fire) {
    mr_timer_t timer;
    mr_err_t ret;
    int count;

    /* Prepare test data */
    count = 0;

    /* Init timer */
    ret = mr_timer_init(&timer, deep_timer_mark_a, &count, 5);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&timer), 0);

    /* Increase clock */
    mr_clock_increase(5);
    MR_TEST_EXPECT_EQ_INT(count, 1);
    mr_clock_increase(5);
    MR_TEST_EXPECT_EQ_INT(count, 1);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&timer), 0);
}

MR_TEST(timer, deep_wraparound_expiry) {
    mr_tick_t t_before, delta;
    mr_timer_t near_timer;
    mr_timer_t far_timer;
    int near_count;
    int far_count;
    mr_err_t ret;

    /* Prepare test data */
    near_count = 0;
    far_count = 0;

    /* Park the clock 512 ticks before the 32-bit wrap boundary */
    t_before = mr_clock_tick();
    delta = (mr_tick_t)(0xFFFFFE00U - t_before);
    mr_clock_increase(delta);

    /* The near timer deadline wraps to about 0x200 */
    ret = mr_timer_init(&near_timer, deep_timer_mark_a, &near_count, 0x400U);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&near_timer), 0);

    /* The far timer deadline wraps to about 0x80000200 */
    ret = mr_timer_init(&far_timer, deep_timer_mark_b, &far_count, 0x7FFFFFFFU);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_start(&far_timer), 0);

    /* Advance exactly onto the boundary: nothing may fire yet */
    mr_clock_increase(0x200U);
    MR_TEST_EXPECT_EQ_INT(near_count, 0);
    MR_TEST_EXPECT_EQ_INT(far_count, 0);

    /* Cross the boundary: the near timer must fire, the far one not */
    mr_clock_increase(0x200U);
    MR_TEST_EXPECT_GE_INT(near_count, 1);
    MR_TEST_EXPECT_EQ_INT(far_count, 0);

    /* A oneshot timer that fired across the wrap must not refire */
    mr_clock_increase(0x200U);
    MR_TEST_EXPECT_EQ_INT(near_count, 1);
    MR_TEST_EXPECT_EQ_INT(far_count, 0);

    /* Delete timer */
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&near_timer), 0);
    MR_TEST_ASSERT_EQ_INT(mr_timer_del(&far_timer), 0);
}
#endif /* defined(MR_USE_TIMER) */
#endif /* defined(MR_USE_TEST) */
