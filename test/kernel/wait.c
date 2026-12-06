/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_WAIT)
#include <mrX/kernel/mr_wait.h>
#if defined(MR_USE_TEST_PTHREAD)
#include <pthread.h>
#include <sched.h>
#include <mrX/libc/mr_atomic.h>
#include <mrX/libc/mr_string.h>
#endif /* defined(MR_USE_TEST_PTHREAD) */

typedef struct test_wait_ctx {
    mr_wait_event_t last_event;
    const void *last_data;
    void *last_param;
    int trigger_count;
    int trigger_mask;
    int recursive_count[3];
    mr_bool_t recursive;
    mr_waitable_t *recursive_able;
    mr_waitable_t *attach_able;
    mr_waitable_t *delete_able;
    mr_waiter_t *cancel_target;
    mr_waiter_t *attach_waiter;
} test_wait_ctx_t;

typedef struct test_wait_arg {
    test_wait_ctx_t *ctx;
    int id;
} test_wait_arg_t;

static const mr_clazz_t test_waitable_clazz
    = MR_CLAZZ_INIT("test_waitable", MR_NULL, MR_CLAZZES_STATIK(waitable));
static const mr_clazz_t test_waiter_clazz
    = MR_CLAZZ_INIT("test_waiter", MR_NULL, MR_CLAZZES_STATIK(waiter));

static void test_waiter_cb(mr_waiter_t *waiter, void *param,
                           mr_wait_event_t event, const void *data) {
    test_wait_ctx_t *ctx;

    ctx = param;

    MR_IGNORE(waiter);
    if (ctx == MR_NULL) {
        return;
    }
    ctx->trigger_count++;
    ctx->last_event = event;
    ctx->last_param = param;
    ctx->last_data = data;
}

static void test_remove_cb(mr_waiter_t *waiter, void *param,
                           mr_wait_event_t event, const void *data) {
    test_wait_arg_t *arg;
    test_wait_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    MR_IGNORE(event);
    MR_IGNORE(data);
    ctx->trigger_count++;
    ctx->trigger_mask |= 1 << arg->id;

    if (arg->id == 0) {
        mr_waiter_cancel(waiter);
        mr_waiter_cancel(ctx->cancel_target);
    }
}

static void test_recursive_cb(mr_waiter_t *waiter, void *param,
                              mr_wait_event_t event, const void *data) {
    test_wait_arg_t *arg;
    test_wait_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    MR_IGNORE(waiter);
    MR_IGNORE(data);
    ctx->recursive_count[arg->id]++;

    if ((arg->id == 0) && !ctx->recursive) {
        ctx->recursive = MR_TRUE;
        mr_waitable_raise(ctx->recursive_able, event, data);
        ctx->recursive = MR_FALSE;
    } else if ((arg->id == 0) && ctx->recursive) {
        mr_waiter_cancel(ctx->cancel_target);
    }
}

static void test_attach_cb(mr_waiter_t *waiter, void *param,
                           mr_wait_event_t event, const void *data) {
    test_wait_arg_t *arg;
    test_wait_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    MR_IGNORE(waiter);
    MR_IGNORE(event);
    MR_IGNORE(data);
    ctx->trigger_count++;
    ctx->trigger_mask |= 1 << arg->id;

    if ((arg->id == 0) && !MR_WAITER_IS_WAITING(ctx->attach_waiter)) {
        mr_waiter_wait(ctx->attach_waiter, ctx->attach_able);
    }
}

static void test_waiter_delete_cb(mr_waiter_t *waiter, void *param,
                                  mr_wait_event_t event, const void *data) {
    test_wait_ctx_t *ctx;

    ctx = param;

    MR_IGNORE(event);
    MR_IGNORE(data);
    ctx->trigger_count++;
    mr_waiter_del(waiter);
}

static void test_waitable_delete_cb(mr_waiter_t *waiter, void *param,
                                    mr_wait_event_t event, const void *data) {
    test_wait_ctx_t *ctx;

    ctx = param;

    MR_IGNORE(waiter);
    MR_IGNORE(event);
    MR_IGNORE(data);
    ctx->trigger_count++;
    mr_waitable_del(ctx->delete_able);
}

MR_TEST(wait, waitable_derive_init) {
    static mr_waitable_t waitable
        = MR_WAITABLE_DERIVE_INIT(&waitable, &test_waitable_clazz);
    mr_waitable_t runtime_waitable;
    mr_err_t ret;

    /* Init derived waitable */
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&waitable), &test_waitable_clazz);

    /* Init derived waitable */
    ret = mr_waitable_derive_init(&runtime_waitable, MR_CLAZZES_DYNAMIC(waitable));
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
    ret = mr_waitable_derive_init(&runtime_waitable, &test_waitable_clazz);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&runtime_waitable),
                          &test_waitable_clazz);
    MR_TEST_ASSERT_EQ_INT(mr_waitable_del(&runtime_waitable), 0);
}

MR_TEST(wait, waiter_derive_init) {
    static mr_waiter_t waiter = MR_WAITER_DERIVE_INIT(
        &waiter, &test_waiter_clazz, test_waiter_cb, MR_NULL, MR_WAIT_IN);
    mr_waiter_t runtime_waiter;
    mr_err_t ret;

    /* Init derived waiter */
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&waiter), &test_waiter_clazz);

    /* Init derived waiter */
    ret = mr_waiter_derive_init(&runtime_waiter, MR_CLAZZES_DYNAMIC(waiter),
                                test_waiter_cb, MR_NULL, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
    ret = mr_waiter_derive_init(&runtime_waiter, &test_waiter_clazz,
                                test_waiter_cb, MR_NULL, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&runtime_waiter), &test_waiter_clazz);
    MR_TEST_ASSERT_EQ_INT(mr_waiter_del(&runtime_waiter), 0);
}

MR_TEST(wait, waitable_init_del) {
    mr_waitable_t waitable;
    mr_err_t ret;

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&waitable), MR_TRUE);

    /* Delete waitable */
    ret = mr_waitable_del(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&waitable), MR_FALSE);
}

MR_TEST(wait, waitable_create_del) {
    mr_waitable_t *waitable;
    mr_err_t ret;

    /* Create waitable */
    waitable = mr_waitable_create();
    MR_TEST_ASSERT_NE_PTR(waitable, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(waitable), MR_TRUE);

    /* Delete waitable */
    ret = mr_waitable_del(waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(wait, waiter_init_del) {
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init waiter */
    ret = mr_waiter_init(&waiter, test_waiter_cb, MR_NULL, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&waiter), MR_TRUE);

    /* Delete waiter */
    ret = mr_waiter_del(&waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&waiter), MR_FALSE);
}

MR_TEST(wait, waiter_create_del) {
    mr_waiter_t *waiter;
    mr_err_t ret;

    /* Create waiter */
    waiter = mr_waiter_create(test_waiter_cb, MR_NULL, MR_WAIT_IN);
    MR_TEST_ASSERT_NE_PTR(waiter, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(waiter), MR_TRUE);

    /* Delete waiter */
    ret = mr_waiter_del(waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(wait, waiter_is_waiting) {
    mr_waitable_t waitable;
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&waiter, test_waiter_cb, MR_NULL, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter), MR_FALSE);

    /* Register waiter */
    ret = mr_waiter_wait(&waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter), MR_TRUE);

    ret = mr_waiter_wait(&waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EBUSY);

    /* Cancel waiter */
    ret = mr_waiter_cancel(&waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter), MR_FALSE);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, raise_basic) {
    static const int data = 0x12345678;
    mr_waitable_t waitable;
    mr_waiter_t waiter;
    mr_err_t ret;

    test_wait_ctx_t ctx;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&waiter, test_waiter_cb, &ctx, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_wait(&waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, &data);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 1);
    MR_TEST_ASSERT_EQ_UINT(ctx.last_event, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_param, &ctx);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_data, &data);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&waitable.cursors), MR_TRUE);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, multiple_waiters) {
    mr_waitable_t waitable;
    mr_waiter_t waiter_out;
    mr_waiter_t waiter_err;
    mr_waiter_t waiter_in;
    mr_err_t ret;

    test_wait_ctx_t ctx;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    ret |= mr_waiter_init(&waiter_in, test_waiter_cb, &ctx, MR_WAIT_IN);
    ret |= mr_waiter_init(&waiter_out, test_waiter_cb, &ctx, MR_WAIT_OUT);
    ret |= mr_waiter_init(&waiter_err, test_waiter_cb, &ctx, MR_WAIT_ERR);
    ret |= mr_waiter_wait(&waiter_in, &waitable);
    ret |= mr_waiter_wait(&waiter_out, &waitable);
    ret |= mr_waiter_wait(&waiter_err, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN | MR_WAIT_OUT, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 2);

    /* Delete waiter */
    mr_waiter_del(&waiter_in);
    mr_waiter_del(&waiter_out);
    mr_waiter_del(&waiter_err);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, edge_level) {
    mr_waiter_t waiter_level;
    mr_waiter_t waiter_edge;
    mr_waitable_t waitable;
    mr_err_t ret;

    test_wait_ctx_t ctx;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    ret |= mr_waiter_init(&waiter_edge, test_waiter_cb, &ctx,
                          MR_WAIT_IN | MR_WAIT_EDGE);
    ret |= mr_waiter_init(&waiter_level, test_waiter_cb, &ctx, MR_WAIT_IN);
    ret |= mr_waiter_wait(&waiter_edge, &waitable);
    ret |= mr_waiter_wait(&waiter_level, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 2);

    mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 3);

    mr_waitable_raise(&waitable, 0, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 3);

    mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 5);
    MR_TEST_ASSERT_EQ_UINT(waiter_edge.last, MR_WAIT_IN);

    /* Delete waiter */
    mr_waiter_del(&waiter_edge);
    mr_waiter_del(&waiter_level);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, attach_during_handle) {
    test_wait_arg_t arg_new;
    mr_waitable_t waitable;
    mr_waiter_t waiter_new;
    test_wait_arg_t arg_a;
    test_wait_arg_t arg_b;
    mr_waiter_t waiter_a;
    mr_waiter_t waiter_b;
    test_wait_ctx_t ctx;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Prepare test data */
    arg_a.ctx = &ctx;
    arg_a.id = 0;
    arg_b.ctx = &ctx;
    arg_b.id = 1;
    arg_new.ctx = &ctx;
    arg_new.id = 2;

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    ret |= mr_waiter_init(&waiter_a, test_attach_cb, &arg_a, MR_WAIT_IN);
    ret |= mr_waiter_init(&waiter_b, test_attach_cb, &arg_b, MR_WAIT_IN);
    ret |= mr_waiter_init(&waiter_new, test_attach_cb, &arg_new, MR_WAIT_IN);
    ret |= mr_waiter_wait(&waiter_a, &waitable);
    ret |= mr_waiter_wait(&waiter_b, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ctx.attach_able = &waitable;
    ctx.attach_waiter = &waiter_new;
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 3);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_mask, (1 << 0) | (1 << 1) | (1 << 2));
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter_new), MR_TRUE);

    ctx.trigger_count = 0;
    ctx.trigger_mask = 0;
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 3);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_mask, (1 << 0) | (1 << 1) | (1 << 2));

    /* Delete waiter */
    mr_waiter_del(&waiter_a);
    mr_waiter_del(&waiter_b);
    mr_waiter_del(&waiter_new);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, cursor_removal) {
    mr_waitable_t waitable;
    test_wait_arg_t arg_a;
    test_wait_arg_t arg_b;
    test_wait_arg_t arg_c;
    mr_waiter_t waiter_a;
    mr_waiter_t waiter_b;
    mr_waiter_t waiter_c;
    test_wait_ctx_t ctx;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Prepare test data */
    arg_a.ctx = &ctx;
    arg_a.id = 0;
    arg_b.ctx = &ctx;
    arg_b.id = 1;
    arg_c.ctx = &ctx;
    arg_c.id = 2;

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    ret |= mr_waiter_init(&waiter_a, test_remove_cb, &arg_a, MR_WAIT_IN);
    ret |= mr_waiter_init(&waiter_b, test_remove_cb, &arg_b, MR_WAIT_IN);
    ret |= mr_waiter_init(&waiter_c, test_remove_cb, &arg_c, MR_WAIT_IN);
    ret |= mr_waiter_wait(&waiter_a, &waitable);
    ret |= mr_waiter_wait(&waiter_b, &waitable);
    ret |= mr_waiter_wait(&waiter_c, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ctx.cancel_target = &waiter_b;
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 2);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_mask, (1 << 0) | (1 << 2));
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter_a), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter_b), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter_c), MR_TRUE);

    /* Delete waiter */
    mr_waiter_del(&waiter_a);
    mr_waiter_del(&waiter_b);
    mr_waiter_del(&waiter_c);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, recursive_cursor_removal) {
    mr_waitable_t waitable;
    test_wait_arg_t arg_a;
    test_wait_arg_t arg_b;
    test_wait_arg_t arg_c;
    mr_waiter_t waiter_a;
    mr_waiter_t waiter_b;
    mr_waiter_t waiter_c;
    test_wait_ctx_t ctx;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Prepare test data */
    arg_a.ctx = &ctx;
    arg_a.id = 0;
    arg_b.ctx = &ctx;
    arg_b.id = 1;
    arg_c.ctx = &ctx;
    arg_c.id = 2;

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    ret |= mr_waiter_init(&waiter_a, test_recursive_cb, &arg_a, MR_WAIT_IN);
    ret |= mr_waiter_init(&waiter_b, test_recursive_cb, &arg_b, MR_WAIT_IN);
    ret |= mr_waiter_init(&waiter_c, test_recursive_cb, &arg_c, MR_WAIT_IN);
    ret |= mr_waiter_wait(&waiter_a, &waitable);
    ret |= mr_waiter_wait(&waiter_b, &waitable);
    ret |= mr_waiter_wait(&waiter_c, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ctx.recursive_able = &waitable;
    ctx.cancel_target = &waiter_b;
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.recursive_count[0], 2);
    MR_TEST_ASSERT_EQ_INT(ctx.recursive_count[1], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.recursive_count[2], 2);

    /* Delete waiter */
    mr_waiter_del(&waiter_a);
    mr_waiter_del(&waiter_b);
    mr_waiter_del(&waiter_c);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, delete_during_handle) {
    mr_waiter_t waitable_waiter;
    mr_waiter_t *dynamic_waiter;
    mr_waitable_t waitable;
    mr_err_t ret;

    test_wait_ctx_t ctx;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    dynamic_waiter = mr_waiter_create(test_waiter_delete_cb, &ctx, MR_WAIT_IN);
    MR_TEST_ASSERT_NE_PTR(dynamic_waiter, MR_NULL);
    ret |= mr_waiter_wait(dynamic_waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 1);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&waitable.list), MR_TRUE);

    /* Init waiter */
    ctx.delete_able = &waitable;
    ret = mr_waiter_init(&waitable_waiter, test_waitable_delete_cb, &ctx,
                         MR_WAIT_IN);
    ret |= mr_waiter_wait(&waitable_waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 2);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&waitable), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waitable_waiter), MR_FALSE);

    /* Delete waiter */
    mr_waiter_del(&waitable_waiter);
}

MR_TEST(wait, event_get_set) {
    mr_waitable_t waitable;
    mr_waiter_t waiter;
    mr_err_t ret;

    test_wait_ctx_t ctx;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&waiter, test_waiter_cb, &ctx, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_wait(&waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check waiter event */
    MR_TEST_ASSERT_EQ_UINT(mr_waiter_event(&waiter), MR_WAIT_IN);

    /* Set waiter event */
    ret = mr_waiter_event_set(&waiter, MR_WAIT_OUT);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter), MR_FALSE);
    ret = mr_waiter_wait(&waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 0);
    mr_waitable_raise(&waitable, MR_WAIT_OUT, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 1);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, cancel_all_busy) {
    mr_waitable_t waitable;
    mr_waiter_t waiter_a;
    mr_waiter_t waiter_b;
    mr_err_t ret;

    test_wait_ctx_t ctx;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    ret |= mr_waiter_init(&waiter_a, test_waiter_cb, &ctx, MR_WAIT_IN);
    ret |= mr_waiter_init(&waiter_b, test_waiter_cb, &ctx, MR_WAIT_OUT);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Register waiter */
    ret = mr_waiter_wait(&waiter_a, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_wait(&waiter_a, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EBUSY);
    ret = mr_waiter_wait(&waiter_b, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_cancel_all(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter_a), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter_b), MR_FALSE);

    /* Cancel waiter */
    ret = mr_waiter_cancel(&waiter_a);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_cancel(&waiter_b);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    mr_waiter_del(&waiter_a);
    mr_waiter_del(&waiter_b);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, event_mask_edge_data) {
    mr_waitable_t waitable;
    test_wait_ctx_t ctx;
    mr_waiter_t waiter;
    mr_uint32_t data;
    mr_err_t ret;

    /* Init test state */
    data = 0x12345678U;
    ctx = (test_wait_ctx_t){0};
    ret = mr_waitable_init(&waitable);
    ret |= mr_waiter_init(&waiter, test_waiter_cb, &ctx,
                          MR_WAIT_EDGE | MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_wait(&waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN | 0x00000005U, &data);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 1);
    MR_TEST_ASSERT_EQ_UINT(ctx.last_event, MR_WAIT_IN | 0x00000005U);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_data, &data);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_param, &ctx);

    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 1);
    ret = mr_waitable_raise(&waitable, 0, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 1);
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 2);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, dynamic_reference_lifecycle) {
    mr_waitable_t *waitable;
    mr_waiter_t *waiter;
    mr_err_t ret;

    test_wait_ctx_t ctx;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Create waitable */
    waitable = mr_waitable_create();
    waiter = mr_waiter_create(test_waiter_cb, &ctx, MR_WAIT_IN);
    MR_TEST_ASSERT_NE_PTR(waitable, MR_NULL);
    MR_TEST_ASSERT_NE_PTR(waiter, MR_NULL);

    /* Get waitable */
    MR_TEST_ASSERT_NE_PTR(mr_waitable_get(waitable), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_waitable_put(waitable), MR_FALSE);
    MR_TEST_ASSERT_NE_PTR(mr_waiter_get(waiter), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_waiter_put(waiter), MR_FALSE);

    /* Register waiter */
    ret = mr_waiter_wait(waiter, waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_del(waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(waiter), MR_FALSE);
    ret = mr_waiter_del(waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(wait, raise_no_waiters) {
    mr_waitable_t waitable;
    mr_err_t ret;

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_cancel_all(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_del(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(wait, cancel_idle) {
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init waiter */
    ret = mr_waiter_init(&waiter, test_waiter_cb, MR_NULL, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter), MR_FALSE);
    ret = mr_waiter_cancel(&waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter), MR_FALSE);
    ret = mr_waiter_del(&waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(wait, unmatched_event) {
    mr_waitable_t waitable;
    test_wait_ctx_t ctx;
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&waiter, test_waiter_cb, &ctx, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_wait(&waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&waitable, MR_WAIT_OUT, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter), MR_TRUE);

    /* Cancel waiter */
    ret = mr_waiter_cancel(&waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    mr_waiter_del(&waiter);
    mr_waitable_del(&waitable);
}

MR_TEST(wait, wait_after_cancel) {
    static const int data = 7;
    mr_waitable_t waitable;
    test_wait_ctx_t ctx;
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_wait_ctx_t){0};

    /* Init waitable */
    ret = mr_waitable_init(&waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&waiter, test_waiter_cb, &ctx, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_wait(&waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_cancel(&waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Register waiter */
    ret = mr_waiter_wait(&waiter, &waitable);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_raise(&waitable, MR_WAIT_IN, &data);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.trigger_count, 1);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_data, &data);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_waitable_del(&waitable);
}

/* Helpers */
typedef struct deep_wait_ctx {
    int id_order[12];
    int order_n;
    int id_count[5];
    int wait_ret;
    int cancel_all_ret;
    int event_set_ret;
    mr_wait_event_t last_event;
    const void *last_data;
    int raise_guard;
    mr_waitable_t *able;
    mr_waitable_t *able2;
    mr_waiter_t *waiters[5];
    int cancel_target;
    int event_set_target;
    int event_set_event;
    int rewait_self;
} deep_wait_ctx_t;

typedef struct deep_wait_arg {
    deep_wait_ctx_t *ctx;
    int id;
} deep_wait_arg_t;

static void deep_wait_record(deep_wait_ctx_t *ctx, int id) {
    if (ctx->order_n < 12) {
        ctx->id_order[ctx->order_n] = id;
    }
    ctx->order_n++;
    if ((id >= 0) && (id < 5)) {
        ctx->id_count[id]++;
    }
}

static void deep_wait_cb(mr_waiter_t *waiter, void *param,
                         mr_wait_event_t event, const void *data) {
    deep_wait_arg_t *arg;
    deep_wait_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    deep_wait_record(ctx, arg->id);
    ctx->last_event = event;
    ctx->last_data = data;

    if ((arg->id == 0) && (ctx->cancel_target >= 0)) {
        mr_waiter_cancel(ctx->waiters[ctx->cancel_target]);
        ctx->cancel_target = -1;
    }
    if (ctx->event_set_target >= 0) {
        ctx->event_set_ret
            = (int)mr_waiter_event_set(ctx->waiters[ctx->event_set_target],
                                       (mr_wait_event_t)ctx->event_set_event);
        ctx->event_set_target = -1;
    }
    if ((ctx->rewait_self == arg->id) && (ctx->rewait_self >= 0)) {
        mr_waiter_cancel(waiter);
        ctx->wait_ret = (int)mr_waiter_wait(waiter, ctx->able);
    }
}

static void deep_wait_nested_cb(mr_waiter_t *waiter, void *param,
                                mr_wait_event_t event, const void *data) {
    deep_wait_arg_t *arg;
    deep_wait_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    MR_IGNORE(waiter);
    deep_wait_record(ctx, arg->id);
    ctx->last_event = event;
    if ((arg->id == 0) && (ctx->raise_guard == 0)) {
        ctx->raise_guard = 1;
        mr_waitable_raise(ctx->able, event, data);
    }
}

static void deep_wait_cancel_all_cb(mr_waiter_t *waiter, void *param,
                                    mr_wait_event_t event, const void *data) {
    deep_wait_arg_t *arg;
    deep_wait_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    MR_IGNORE(waiter);
    deep_wait_record(ctx, arg->id);
    ctx->last_event = event;
    ctx->last_data = data;
    if (arg->id == 0) {
        ctx->cancel_all_ret = (int)mr_waitable_cancel_all(ctx->able);
    }
}

static void deep_wait_reset(deep_wait_ctx_t *ctx) {
    int i;

    ctx->order_n = 0;
    ctx->wait_ret = 0;
    ctx->cancel_all_ret = 0;
    ctx->event_set_ret = 0;
    ctx->last_event = 0;
    ctx->last_data = MR_NULL;
    ctx->raise_guard = 0;
    ctx->able = MR_NULL;
    ctx->able2 = MR_NULL;
    ctx->cancel_target = -1;
    ctx->event_set_target = -1;
    ctx->event_set_event = 0;
    ctx->rewait_self = -1;
    for (i = 0; i < 5; i++) {
        ctx->id_count[i] = 0;
        ctx->waiters[i] = MR_NULL;
        ctx->id_order[i] = -1;
    }
}

MR_TEST(wait, deep_fifo_wake_order) {
    deep_wait_arg_t args[4];
    mr_waiter_t waiters[4];
    deep_wait_ctx_t ctx;
    mr_waitable_t able;
    mr_err_t ret;
    int i;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check fifo wake order */
    for (i = 0; i < 4; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        ret = mr_waiter_init(&waiters[i], deep_wait_cb, &args[i], MR_WAIT_IN);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        ctx.waiters[i] = &waiters[i];
        ret = mr_waiter_wait(&waiters[i], &able);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }

    /* Raise event */
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 4);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[2], 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[3], 3);

    /* Check fifo wake order */
    for (i = 0; i < 4; i++) {
        mr_waiter_del(&waiters[i]);
    }
    mr_waitable_del(&able);
}

MR_TEST(wait, deep_rewait_moves_to_tail) {
    deep_wait_arg_t args[3];
    mr_waiter_t waiters[3];
    deep_wait_ctx_t ctx;
    mr_waitable_t able;
    mr_err_t ret;
    int i;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.able = &able;
    ctx.rewait_self = 0;

    /* Check rewait moves to tail */
    for (i = 0; i < 3; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        ret = mr_waiter_init(&waiters[i], deep_wait_cb, &args[i], MR_WAIT_IN);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        ctx.waiters[i] = &waiters[i];
        ret = mr_waiter_wait(&waiters[i], &able);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }

    /* Raise event */
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.wait_ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 4);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[2], 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[3], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_count[0], 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_count[1], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_count[2], 1);

    /* The next raise starts from the new head order and repeats the
     * pattern for the requeued waiter */
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 7);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[4], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[5], 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[6], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_count[0], 3);
    MR_TEST_ASSERT_EQ_INT(ctx.id_count[1], 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_count[2], 2);

    /* Delete waiter */
    ctx.rewait_self = -1;
    for (i = 0; i < 3; i++) {
        mr_waiter_del(&waiters[i]);
    }
    mr_waitable_del(&able);
}

MR_TEST(wait, deep_cancel_all_during_handle) {
    deep_wait_arg_t args[3];
    mr_waiter_t waiters[3];
    deep_wait_ctx_t ctx;
    mr_waitable_t able;
    mr_err_t ret;
    int i;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.able = &able;

    /* Check cancel all during handle */
    for (i = 0; i < 3; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        ret = mr_waiter_init(&waiters[i],
                             i == 0 ? deep_wait_cancel_all_cb : deep_wait_cb,
                             &args[i], MR_WAIT_IN);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        ctx.waiters[i] = &waiters[i];
        ret = mr_waiter_wait(&waiters[i], &able);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }

    /* Raise event */
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.cancel_all_ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    for (i = 0; i < 3; i++) {
        MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiters[i]), MR_FALSE);
    }

    /* Check cancel all during handle */
    for (i = 0; i < 3; i++) {
        mr_waiter_del(&waiters[i]);
    }
    mr_waitable_del(&able);
}

MR_TEST(wait, deep_edge_payload_masking) {
    static const int data = 0x5a5a5a5a;
    deep_wait_ctx_t ctx;
    deep_wait_arg_t arg;
    mr_waitable_t able;
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init waiter */
    arg.ctx = &ctx;
    arg.id = 0;
    ret = mr_waiter_init(&waiter, deep_wait_cb, &arg,
                         MR_WAIT_IN | MR_WAIT_EDGE);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.waiters[0] = &waiter;
    ret = mr_waiter_wait(&waiter, &able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* An unrelated event only updates the edge state */
    ret = mr_waitable_raise(&able, MR_WAIT_OUT, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 0);

    /* Raise event */
    ret = mr_waitable_raise(&able, MR_WAIT_IN | MR_WAIT_OUT, &data);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);
    MR_TEST_ASSERT_EQ_UINT(ctx.last_event, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_data, &data);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_waitable_del(&able);
}

MR_TEST(wait, deep_raise_edge_bit_stripped) {
    mr_waiter_t level_waiter;
    deep_wait_arg_t args[2];
    mr_waiter_t edge_waiter;
    deep_wait_ctx_t ctx;
    mr_waitable_t able;
    mr_err_t ret;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init waiter */
    args[0].ctx = &ctx;
    args[0].id = 0;
    args[1].ctx = &ctx;
    args[1].id = 1;
    ret = mr_waiter_init(&edge_waiter, deep_wait_cb, &args[0],
                         MR_WAIT_IN | MR_WAIT_EDGE);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&level_waiter, deep_wait_cb, &args[1], MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_wait(&edge_waiter, &able);
    ret |= mr_waiter_wait(&level_waiter, &able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&able, MR_WAIT_EDGE | MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 2);
    MR_TEST_ASSERT_EQ_UINT(ctx.last_event, MR_WAIT_IN);

    /* Delete waiter */
    mr_waiter_del(&edge_waiter);
    mr_waiter_del(&level_waiter);
    mr_waitable_del(&able);
}

MR_TEST(wait, deep_wait_resets_edge_state) {
    deep_wait_ctx_t ctx;
    deep_wait_arg_t arg;
    mr_waitable_t able;
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init waiter */
    arg.ctx = &ctx;
    arg.id = 0;
    ret = mr_waiter_init(&waiter, deep_wait_cb, &arg,
                         MR_WAIT_IN | MR_WAIT_EDGE);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.waiters[0] = &waiter;
    ret = mr_waiter_wait(&waiter, &able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);

    /* A repeated raise must not retrigger the edge waiter */
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);

    /* Waiting again resets the edge state and retriggers */
    ret = mr_waiter_cancel(&waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_wait(&waiter, &able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 2);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_waitable_del(&able);
}

MR_TEST(wait, deep_multi_bit_event_mask) {
    deep_wait_ctx_t ctx;
    deep_wait_arg_t arg;
    mr_waitable_t able;
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init waiter */
    arg.ctx = &ctx;
    arg.id = 0;
    ret = mr_waiter_init(&waiter, deep_wait_cb, &arg, MR_WAIT_IN | MR_WAIT_OUT);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.waiters[0] = &waiter;
    ret = mr_waiter_wait(&waiter, &able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);

    ret = mr_waitable_raise(&able, MR_WAIT_OUT, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 2);

    ret = mr_waitable_raise(&able, MR_WAIT_ERR, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 2);

    ret = mr_waitable_raise(&able, MR_WAIT_IN | MR_WAIT_ERR, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 3);
    MR_TEST_ASSERT_EQ_UINT(ctx.last_event, MR_WAIT_IN | MR_WAIT_ERR);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_waitable_del(&able);
}

MR_TEST(wait, deep_event_set_during_handle) {
    deep_wait_arg_t args[2];
    mr_waiter_t waiters[2];
    deep_wait_ctx_t ctx;
    mr_waitable_t able;
    mr_err_t ret;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init waiter */
    args[0].ctx = &ctx;
    args[0].id = 0;
    args[1].ctx = &ctx;
    args[1].id = 1;
    ret = mr_waiter_init(&waiters[0], deep_wait_cb, &args[0], MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&waiters[1], deep_wait_cb, &args[1], MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.waiters[0] = &waiters[0];
    ctx.waiters[1] = &waiters[1];
    ret = mr_waiter_wait(&waiters[0], &able);
    ret |= mr_waiter_wait(&waiters[1], &able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ctx.event_set_target = 1;
    ctx.event_set_event = (int)MR_WAIT_OUT;
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.event_set_ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiters[1]), MR_FALSE);

    /* The waiter now only answers the new event */
    ret = mr_waiter_wait(&waiters[1], &able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 0);
    ret = mr_waitable_raise(&able, MR_WAIT_OUT, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 3);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[2], 1);

    /* Delete waiter */
    mr_waiter_del(&waiters[0]);
    mr_waiter_del(&waiters[1]);
    mr_waitable_del(&able);
}

MR_TEST(wait, deep_two_waitables_sequential) {
    deep_wait_ctx_t ctx;
    deep_wait_arg_t arg;
    mr_waitable_t able1;
    mr_waitable_t able2;
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_init(&able2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init waiter */
    arg.ctx = &ctx;
    arg.id = 0;
    ret = mr_waiter_init(&waiter, deep_wait_cb, &arg, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.waiters[0] = &waiter;
    ret = mr_waiter_wait(&waiter, &able1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&able1, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);

    /* Cancel waiter */
    ret = mr_waiter_cancel(&waiter);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_wait(&waiter, &able2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Raise event */
    ret = mr_waitable_raise(&able1, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);
    ret = mr_waitable_raise(&able2, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 2);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_waitable_del(&able1);
    mr_waitable_del(&able2);
}

MR_TEST(wait, deep_wait_other_able_from_callback) {
    deep_wait_ctx_t ctx;
    deep_wait_arg_t arg;
    mr_waitable_t able1;
    mr_waitable_t able2;
    mr_waiter_t waiter;
    mr_err_t ret;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_init(&able2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.able = &able2;

    /* Init waiter */
    arg.ctx = &ctx;
    arg.id = 0;
    ret = mr_waiter_init(&waiter, deep_wait_cb, &arg, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.waiters[0] = &waiter;
    ctx.rewait_self = 0;
    ret = mr_waiter_wait(&waiter, &able1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* The callback cancels the waiter and rewaits it on able2 */
    ret = mr_waitable_raise(&able1, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);
    MR_TEST_ASSERT_EQ_INT(ctx.wait_ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiter), MR_TRUE);

    /* Raise event */
    ret = mr_waitable_raise(&able1, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);
    ret = mr_waitable_raise(&able2, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 2);

    /* Delete waiter */
    ctx.rewait_self = -1;
    mr_waiter_del(&waiter);
    mr_waitable_del(&able1);
    mr_waitable_del(&able2);
}

MR_TEST(wait, deep_cancel_mid_list_from_callback) {
    deep_wait_arg_t args[5];
    mr_waiter_t waiters[5];
    deep_wait_ctx_t ctx;
    mr_waitable_t able;
    mr_err_t ret;
    int i;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check cancel mid list from callback */
    for (i = 0; i < 5; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        ret = mr_waiter_init(&waiters[i], deep_wait_cb, &args[i], MR_WAIT_IN);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        ctx.waiters[i] = &waiters[i];
        ret = mr_waiter_wait(&waiters[i], &able);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }

    /* Raise event */
    ctx.cancel_target = 2;
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 4);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[2], 3);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[3], 4);
    MR_TEST_ASSERT_EQ_INT(ctx.id_count[2], 0);
    MR_TEST_ASSERT_EQ_INT(MR_WAITER_IS_WAITING(&waiters[2]), MR_FALSE);

    /* Check cancel mid list from callback */
    for (i = 0; i < 5; i++) {
        mr_waiter_del(&waiters[i]);
    }
    mr_waitable_del(&able);
}

MR_TEST(wait, deep_nested_raise_cursor_isolation) {
    deep_wait_arg_t args[3];
    mr_waiter_t waiters[3];
    deep_wait_ctx_t ctx;
    mr_waitable_t able;
    mr_err_t ret;
    int i;

    /* Init waitable */
    deep_wait_reset(&ctx);
    ret = mr_waitable_init(&able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.able = &able;

    /* Check nested raise cursor isolation */
    for (i = 0; i < 3; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        ret = mr_waiter_init(&waiters[i], deep_wait_nested_cb, &args[i],
                             MR_WAIT_IN);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        ctx.waiters[i] = &waiters[i];
        ret = mr_waiter_wait(&waiters[i], &able);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }

    /* Raise event */
    ret = mr_waitable_raise(&able, MR_WAIT_IN, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.raise_guard, 1);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 6);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[2], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[3], 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[4], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[5], 2);

    /* Check nested raise cursor isolation */
    for (i = 0; i < 3; i++) {
        mr_waiter_del(&waiters[i]);
    }
    mr_waitable_del(&able);
}

#if defined(MR_USE_TEST_PTHREAD)
/* Multi-thread test thread count definition */
#define MT_SCHED_THREADS                (3)

/* Multi-thread test wait register iteration count definition */
#define MT_REG_ITERS                    (50)

/* Multi-thread test spin safety limit definition */
#define MT_SCHED_SPIN_LIMIT             (2000000)

/* Multi-thread thread handle type */
typedef struct mt_sched_thread {
    pthread_t handle;
    int started;
    int id;
} mt_sched_thread_t;

static void mt_sched_point(int counter) {
    if ((counter & 0xff) == 0) {
        sched_yield();
    }
}

static int mt_sched_join(mt_sched_thread_t *threads, int count) {
    int ret;
    int i;

    ret = 0;

    for (i = 0; i < count; i++) {
        if (threads[i].started) {
            if (pthread_join(threads[i].handle, MR_NULL) != 0) {
                ret = -1;
            }
            threads[i].started = 0;
        }
    }
    return ret;
}

/* Multi-thread wait context type */
typedef struct mt_wait_ctx {
    mr_waitable_t able;
    mr_waiter_t waiters[MT_SCHED_THREADS];
    mr_atomic_t fires[MT_SCHED_THREADS];
    mr_atomic_t registered;
    int inited[MT_SCHED_THREADS];
} mt_wait_ctx_t;

/* Multi-thread wait callback argument type */
typedef struct mt_wait_arg {
    mt_wait_ctx_t *ctx;
    int id;
} mt_wait_arg_t;

static void mt_wait_cb(mr_waiter_t *waiter, void *param, mr_wait_event_t event,
                       const void *data) {
    mt_wait_arg_t *arg;

    arg = (mt_wait_arg_t *)param;

    MR_IGNORE(waiter);
    MR_IGNORE(event);
    MR_IGNORE(data);
    mr_atomic_fetch_add(&arg->ctx->fires[arg->id], 1);
}

static void *mt_wait_register_thread(void *argument) {
    mt_wait_arg_t *arg;
    mt_wait_ctx_t *ctx;
    int id;

    arg = argument;
    ctx = arg->ctx;
    id = arg->id;

    if (mr_waiter_init(&ctx->waiters[id], mt_wait_cb, arg, MR_WAIT_IN) != 0) {
        return MR_NULL;
    }
    ctx->inited[id] = 1;
    if (mr_waiter_wait(&ctx->waiters[id], &ctx->able) != 0) {
        return MR_NULL;
    }
    mr_atomic_fetch_add(&ctx->registered, 1);
    return MR_NULL;
}

MR_TEST(wait, mt_registered_waiters_single_raise) {
    mt_wait_arg_t args[MT_SCHED_THREADS];
    mt_sched_thread_t threads[MT_SCHED_THREADS] = {0};
    mt_wait_ctx_t ctx;
    int created;
    int ret;
    int i;

    created = 0;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    ret = mr_waitable_init(&ctx.able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Start worker threads */
    for (i = 0; i < MT_SCHED_THREADS; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        threads[i].id = i;
        ret = pthread_create(&threads[i].handle, MR_NULL,
                             mt_wait_register_thread, &args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        threads[i].started = 1;
        created++;
    }
    /* Wait for registration before issuing the single notification. */
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, MT_SCHED_THREADS), 0);
    ret = mr_waitable_raise(&ctx.able, MR_WAIT_IN, MR_NULL);
    MR_TEST_EXPECT_EQ_INT(ret, 0);

    /* Every registered waiter must have fired exactly once */
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.registered),
                           (mr_uint32_t)created);
    for (i = 0; i < created; i++) {
        MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.fires[i]), 1);
    }

    /* Check concurrent waiter registration */
    for (i = 0; i < MT_SCHED_THREADS; i++) {
        if (ctx.inited[i]) {
            MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&ctx.waiters[i]), 0);
        }
    }
    MR_TEST_EXPECT_EQ_INT(mr_waitable_del(&ctx.able), 0);
}

/* Multi-thread register-during-raise context type */
typedef struct mt_reg_ctx {
    mr_waitable_t able;
    mr_waiter_t waiters[MT_REG_ITERS];
    struct mt_reg_item {
        struct mt_reg_ctx *ctx;
        int id;
    } args[MT_REG_ITERS];
    mr_atomic_t fires[MT_REG_ITERS];
    mr_atomic_t stop;
    mr_uint8_t fired_seen[MT_REG_ITERS];
    int inited[MT_REG_ITERS];
    int reg_fail;
} mt_reg_ctx_t;

typedef struct mt_reg_arg {
    mt_reg_ctx_t *ctx;
    int id;
} mt_reg_arg_outer_t;

static void mt_reg_cb(mr_waiter_t *waiter, void *param, mr_wait_event_t event,
                      const void *data) {
    struct mt_reg_item *arg;

    arg = (struct mt_reg_item *)param;

    MR_IGNORE(waiter);
    MR_IGNORE(event);
    MR_IGNORE(data);
    mr_atomic_fetch_add(&arg->ctx->fires[arg->id], 1);
}

static void *mt_reg_raiser(void *argument) {
    mt_reg_arg_outer_t *arg;
    mt_reg_ctx_t *ctx;
    int i;

    arg = argument;
    ctx = arg->ctx;
    i = 0;

    while ((i < MT_SCHED_SPIN_LIMIT) && (mr_atomic_load(&ctx->stop) == 0)) {
        mr_waitable_raise(&ctx->able, MR_WAIT_IN, MR_NULL);
        mt_sched_point(i);
        i++;
    }
    return MR_NULL;
}

static void *mt_reg_registerer(void *argument) {
    mt_reg_arg_outer_t *arg;
    mt_reg_ctx_t *ctx;
    int spins;
    int i;

    arg = argument;
    ctx = arg->ctx;

    for (i = 0; i < MT_REG_ITERS; i++) {
        if (mr_waiter_init(&ctx->waiters[i], mt_reg_cb, &ctx->args[i],
                           MR_WAIT_IN)
            != 0) {
            ctx->reg_fail = 1;
            break;
        }
        ctx->inited[i] = 1;
        if (mr_waiter_wait(&ctx->waiters[i], &ctx->able) != 0) {
            ctx->reg_fail = 1;
            mr_waiter_cancel(&ctx->waiters[i]);
            break;
        }

        /* The waiter must fire on this raise or the next one */
        spins = 0;
        while ((spins < MT_SCHED_SPIN_LIMIT)
               && (mr_atomic_load(&ctx->fires[i]) == 0)) {
            spins++;
            mt_sched_point(spins);
        }
        if (mr_atomic_load(&ctx->fires[i]) > 0) {
            ctx->fired_seen[i] = 1;
        }
        mr_waiter_cancel(&ctx->waiters[i]);
    }
    mr_atomic_store(&ctx->stop, 1);
    return MR_NULL;
}

MR_TEST(wait, mt_register_during_raise) {
    mt_sched_thread_t threads[2];
    mt_reg_arg_outer_t rarg;
    mt_reg_arg_outer_t larg;
    mt_reg_ctx_t ctx;
    int ret;
    int i;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    ret = mr_waitable_init(&ctx.able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    for (i = 0; i < MT_REG_ITERS; i++) {
        ctx.args[i].ctx = &ctx;
        ctx.args[i].id = i;
    }
    larg.ctx = &ctx;
    larg.id = -1;
    rarg.ctx = &ctx;
    rarg.id = -1;

    /* Start worker threads */
    threads[0].started = 0;
    threads[0].id = 0;
    ret = pthread_create(&threads[0].handle, MR_NULL, mt_reg_raiser, &larg);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        threads[0].started = 1;
    }
    threads[1].started = 0;
    threads[1].id = 1;
    ret = pthread_create(&threads[1].handle, MR_NULL, mt_reg_registerer, &rarg);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        threads[1].started = 1;
    }
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, 2), 0);

    /* Every waiter registered mid raise must have fired at least once */
    MR_TEST_EXPECT_EQ_INT(ctx.reg_fail, 0);
    for (i = 0; i < MT_REG_ITERS; i++) {
        if (ctx.fired_seen[i] != 1) {
            MR_TEST_EXPECT_EQ_INT(ctx.fired_seen[i], 1);
            break;
        }
    }

    /* Check registration during raise */
    for (i = 0; i < MT_REG_ITERS; i++) {
        if (ctx.inited[i]) {
            /* Already cancelled waiters are removed harmlessly */
            MR_TEST_EXPECT_EQ_INT(mr_waiter_cancel(&ctx.waiters[i]), 0);
            MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&ctx.waiters[i]), 0);
        }
    }
    MR_TEST_EXPECT_EQ_INT(mr_waitable_del(&ctx.able), 0);
}

/* Multi-thread event set versus cancel context type */
typedef struct mt_race_ctx {
    mr_waitable_t able;
    mr_waiter_t racer;
    mr_atomic_t fires;
    mr_atomic_t done;
    mr_atomic_t stop;
} mt_race_ctx_t;

static void mt_race_cb(mr_waiter_t *waiter, void *param, mr_wait_event_t event,
                       const void *data) {
    mt_race_ctx_t *ctx;

    ctx = (mt_race_ctx_t *)param;

    MR_IGNORE(waiter);
    MR_IGNORE(event);
    MR_IGNORE(data);
    mr_atomic_fetch_add(&ctx->fires, 1);
}

static void *mt_race_event_set(void *argument) {
    mt_race_ctx_t *ctx;
    int i;

    ctx = argument;

    for (i = 0; i < 200; i++) {
        mr_waiter_event_set(&ctx->racer, MR_WAIT_IN);
        mt_sched_point(i);
    }
    mr_atomic_fetch_add(&ctx->done, 1);
    return MR_NULL;
}

static void *mt_race_rewait(void *argument) {
    mt_race_ctx_t *ctx;
    int i;

    ctx = argument;

    for (i = 0; i < 200; i++) {
        mr_waiter_wait(&ctx->racer, &ctx->able);
        mt_sched_point(i);
    }
    mr_atomic_fetch_add(&ctx->done, 1);
    return MR_NULL;
}

static void *mt_race_raiser(void *argument) {
    mt_race_ctx_t *ctx;
    int i;

    ctx = argument;
    i = 0;

    while ((i < MT_SCHED_SPIN_LIMIT)
           && ((mr_atomic_load(&ctx->stop) == 0)
               && (mr_atomic_load(&ctx->done) < 2))) {
        mr_waitable_raise(&ctx->able, MR_WAIT_IN, MR_NULL);
        mt_sched_point(i);
        i++;
    }
    return MR_NULL;
}

MR_TEST(wait, mt_event_set_cancel_vs_raise) {
    mt_sched_thread_t threads[3];
    unsigned int fires_before;
    mt_race_ctx_t ctx;
    int spins;
    int ret;

    spins = 0;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    ret = mr_waitable_init(&ctx.able);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&ctx.racer, mt_race_cb, &ctx, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_waiter_wait(&ctx.racer, &ctx.able), 0);

    /* Start worker threads */
    threads[0].started = 0;
    threads[0].id = 0;
    ret = pthread_create(&threads[0].handle, MR_NULL, mt_race_event_set, &ctx);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        threads[0].started = 1;
    }
    threads[1].started = 0;
    threads[1].id = 1;
    ret = pthread_create(&threads[1].handle, MR_NULL, mt_race_rewait, &ctx);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        threads[1].started = 1;
    }
    threads[2].started = 0;
    threads[2].id = 2;
    ret = pthread_create(&threads[2].handle, MR_NULL, mt_race_raiser, &ctx);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        threads[2].started = 1;
    }

    /* Check event changes and cancel */
    while ((spins < MT_SCHED_SPIN_LIMIT)
           && ((int)mr_atomic_load(&ctx.done) < 2)) {
        spins++;
        mt_sched_point(spins);
    }
    mr_atomic_store(&ctx.stop, 1);
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, 3), 0);

    /* The waiter must still be fully usable after the race */
    fires_before = (unsigned int)mr_atomic_load(&ctx.fires);
    MR_TEST_EXPECT_EQ_INT(mr_waiter_cancel(&ctx.racer), 0);
    ret = mr_waiter_wait(&ctx.racer, &ctx.able);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_waitable_raise(&ctx.able, MR_WAIT_IN, MR_NULL);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.fires),
                           fires_before + 1);

    /* Delete waiter */
    MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&ctx.racer), 0);
    MR_TEST_EXPECT_EQ_INT(mr_waitable_del(&ctx.able), 0);
}

/* Multi-thread cross raise context type */
typedef struct mt_cross_ctx {
    mr_waitable_t able1;
    mr_waitable_t able2;
    mr_waiter_t waiter1;
    mr_waiter_t waiter2;
    int fires1;
    int fires2;
} mt_cross_ctx_t;

static void mt_cross_cb1(mr_waiter_t *waiter, void *param,
                         mr_wait_event_t event, const void *data) {
    mt_cross_ctx_t *ctx;

    ctx = (mt_cross_ctx_t *)param;

    MR_IGNORE(waiter);
    MR_IGNORE(event);
    MR_IGNORE(data);
    ctx->fires1++;
}

static void mt_cross_cb2(mr_waiter_t *waiter, void *param,
                         mr_wait_event_t event, const void *data) {
    mt_cross_ctx_t *ctx;

    ctx = (mt_cross_ctx_t *)param;

    MR_IGNORE(waiter);
    MR_IGNORE(event);
    MR_IGNORE(data);
    ctx->fires2++;
}

/* Cross raise thread argument type */
typedef struct mt_cross_arg {
    mr_waitable_t *able;
    int count;
} mt_cross_arg_t;

static void *mt_cross_raiser(void *argument) {
    mt_cross_arg_t *arg;
    int i;

    arg = argument;

    for (i = 0; i < arg->count; i++) {
        mr_waitable_raise(arg->able, MR_WAIT_IN, MR_NULL);
        mt_sched_point(i);
    }
    return MR_NULL;
}

MR_TEST(wait, mt_two_waitables_cross_raise) {
    mt_sched_thread_t threads[2];
    mt_cross_arg_t args[2];
    mt_cross_ctx_t ctx;
    int ret;
    int i;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    ret = mr_waitable_init(&ctx.able1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waitable_init(&ctx.able2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&ctx.waiter1, mt_cross_cb1, &ctx, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&ctx.waiter2, mt_cross_cb2, &ctx, MR_WAIT_IN);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_waiter_wait(&ctx.waiter1, &ctx.able1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_waiter_wait(&ctx.waiter2, &ctx.able2), 0);

    /* Start worker threads */
    args[0].able = &ctx.able1;
    args[0].count = 100;
    args[1].able = &ctx.able2;
    args[1].count = 100;
    for (i = 0; i < 2; i++) {
        threads[i].started = 0;
        threads[i].id = i;
        ret = pthread_create(&threads[i].handle, MR_NULL, mt_cross_raiser,
                             &args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        threads[i].started = 1;
    }
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, 2), 0);

    /* No list mutation happens during the raises so each waiter fires
     * exactly once per raise of its own waitable */
    MR_TEST_EXPECT_EQ_INT(ctx.fires1, 100);
    MR_TEST_EXPECT_EQ_INT(ctx.fires2, 100);

    /* Delete waiter */
    MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&ctx.waiter1), 0);
    MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&ctx.waiter2), 0);
    MR_TEST_EXPECT_EQ_INT(mr_waitable_del(&ctx.able1), 0);
    MR_TEST_EXPECT_EQ_INT(mr_waitable_del(&ctx.able2), 0);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */
#endif /* defined(MR_USE_WAIT) */
#endif /* defined(MR_USE_TEST) */
