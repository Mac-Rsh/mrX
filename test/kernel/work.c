/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_WORK)
#include <mrX/kernel/mr_clock.h>
#include <mrX/kernel/mr_work.h>
#include <mrX/libc/mr_atomic.h>
#if defined(MR_USE_TEST_PTHREAD)
#include <pthread.h>
#include <sched.h>
#include <mrX/libc/mr_string.h>
#endif /* defined(MR_USE_TEST_PTHREAD) */

typedef struct test_work_ctx {
    int run_count;
    mr_work_t *last_work;
    mr_work_t *chain_next;
} test_work_ctx_t;

static const mr_clazz_t test_work_clazz
    = MR_CLAZZ_INIT("test_work", MR_NULL, MR_CLAZZES_STATIK(work));
static const mr_clazz_t test_workqueue_clazz
    = MR_CLAZZ_INIT("test_workqueue", MR_NULL, MR_CLAZZES_STATIK(workqueue));

static void test_work_entry(struct mr_work *work, void *param) {
    test_work_ctx_t *ctx;

    ctx = param;

    if (ctx == MR_NULL) {
        return;
    }
    ctx->run_count++;
    ctx->last_work = work;
}

static void test_work_chain_entry(struct mr_work *work, void *param) {
    test_work_ctx_t *ctx;

    ctx = param;

    ctx->run_count++;
    ctx->last_work = work;
    if (ctx->chain_next != MR_NULL) {
        mr_work_schedule(ctx->chain_next);
        ctx->chain_next = MR_NULL;
    }
}

MR_TEST(work, derive_init) {
    mr_workqueue_t queue;
    mr_err_t ret;

    /* Init derived workqueue */
    ret = mr_workqueue_derive_init(&queue, MR_CLAZZES_DYNAMIC(workqueue));
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
    ret = mr_workqueue_derive_init(&queue, &test_workqueue_clazz);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&queue), &test_workqueue_clazz);
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, work_derive_init) {
    static mr_work_t work = MR_WORK_DERIVE_INIT(&work, &test_work_clazz,
                                                 test_work_entry, MR_NULL);
    mr_work_t runtime_work;
    mr_err_t ret;

    /* Init derived work */
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&work), &test_work_clazz);

    /* Init derived work */
    ret = mr_work_derive_init(&runtime_work, MR_CLAZZES_DYNAMIC(work),
                              test_work_entry, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
    ret = mr_work_derive_init(&runtime_work, &test_work_clazz, test_work_entry,
                              MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&runtime_work), &test_work_clazz);
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&runtime_work), 0);
}

MR_TEST(work, init_del) {
    mr_workqueue_t queue;
    mr_err_t ret;

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&queue), MR_TRUE);
    MR_TEST_ASSERT_EQ_PTR(MR_OBJECT_CLAZZ(&queue), MR_CLAZZES_STATIK(workqueue));

    /* Delete workqueue */
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&queue), MR_FALSE);
}

MR_TEST(work, create_del) {
    mr_workqueue_t *queue;
    mr_err_t ret;

    /* Create workqueue */
    queue = mr_workqueue_create();
    MR_TEST_ASSERT_NE_PTR(queue, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(queue), MR_TRUE);

    /* Delete workqueue */
    ret = mr_workqueue_del(queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, work_init_del) {
    mr_work_t work;
    mr_err_t ret;

    /* Init work */
    ret = mr_work_init(&work, test_work_entry, (void *)0x1234);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&work), MR_TRUE);

    /* Delete work */
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&work), MR_FALSE);
}

MR_TEST(work, work_create_del) {
    mr_work_t *work;
    mr_err_t ret;

    /* Create work */
    work = mr_work_create(test_work_entry, (void *)0x5678);
    MR_TEST_ASSERT_NE_PTR(work, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(work), MR_TRUE);

    /* Delete work */
    ret = mr_work_del(work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, schedule_execute) {
    mr_workqueue_t queue;
    test_work_ctx_t ctx;
    mr_work_t work;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_work_ctx_t){0};

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init work */
    ret = mr_work_init(&work, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Schedule work */
    ret = mr_work_schedule(&work);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_ENOENT);

    /* Bind work */
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Schedule work */
    ret = mr_work_schedule(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Execute workqueue */
    ctx.run_count = 0;
    ctx.last_work = MR_NULL;
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 1);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_work, &work);

    /* Delete work */
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete workqueue */
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, delayed_schedule) {
    mr_workqueue_t queue;
    mr_work_t work1;
    mr_work_t work;
    mr_err_t ret;

    test_work_ctx_t ctx;

    /* Init test data */
    ctx = (test_work_ctx_t){0};

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init work */
    ret = mr_work_init(&work, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Schedule work delayed */
    ret = mr_work_delayed_schedule(&work, 10);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_ENOENT);

    /* Bind work */
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init work */
    ret = mr_work_init(&work1, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Bind work */
    ret = mr_work_bind(&work1, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Schedule work delayed */
    ret = mr_work_delayed_schedule(&work, 10);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    ret = mr_work_delayed_schedule(&work, 10);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EBUSY);

    ret = mr_work_delayed_schedule(&work1, 20);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Increase clock */
    mr_clock_increase(10);

    /* Execute workqueue */
    ctx.run_count = 0;
    ctx.last_work = MR_NULL;
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 1);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_work, &work);

    /* Schedule work delayed */
    ret = mr_work_delayed_schedule(&work, 0);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Increase clock */
    mr_clock_increase(10);

    /* Cancel work */
    mr_work_cancel(&work1);
    ret = mr_work_delayed_schedule(&work1, 10);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete workqueue */
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete work */
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    ret = mr_work_del(&work1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, work_cancel) {
    mr_workqueue_t queue;
    test_work_ctx_t ctx;
    mr_work_t work;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_work_ctx_t){0};

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init work */
    ret = mr_work_init(&work, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Bind work */
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Schedule work */
    ret = mr_work_schedule(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Cancel work */
    ret = mr_work_cancel(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Execute workqueue */
    ctx.run_count = 0;
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 0);

    /* Delete work */
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete workqueue */
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, work_is_running) {
    mr_workqueue_t queue;
    mr_work_t work;
    mr_err_t ret;

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init work */
    ret = mr_work_init(&work, test_work_entry, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Bind work */
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check work is running */
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work), MR_FALSE);

    /* Schedule work */
    ret = mr_work_schedule(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check work is running */
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work), MR_TRUE);

    /* Schedule work */
    ret = mr_work_schedule(&work);
    MR_TEST_ASSERT_NE_INT(ret, 0);

    /* Cancel work */
    ret = mr_work_cancel(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check work is running */
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work), MR_FALSE);

    /* Delete work */
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete workqueue */
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, del_pending_work) {
    mr_workqueue_t queue;
    mr_work_t work_delay;
    mr_work_t work_now;
    mr_err_t ret;

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init work */
    ret = mr_work_init(&work_now, test_work_entry, (void *)0x1111);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&work_delay, test_work_entry, (void *)0x2222);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Bind work */
    ret = mr_work_bind(&work_now, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_bind(&work_delay, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Schedule work */
    ret = mr_work_schedule(&work_now);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_delayed_schedule(&work_delay, 10);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete pending work */
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work_now), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work_delay), MR_TRUE);

    /* Delete workqueue */
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&queue), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work_now), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work_delay), MR_FALSE);

    /* Delete work */
    ret = mr_work_del(&work_now);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_del(&work_delay);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, execute_batches) {
    mr_workqueue_t queue;
    test_work_ctx_t ctx;
    mr_work_t work;
    mr_work_t next;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_work_ctx_t){0};

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&work, test_work_chain_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&next, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_bind(&next, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Execute workqueue */
    ctx.chain_next = &next;
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 0);

    /* Schedule work */
    ret = mr_work_schedule(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 1);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&next), MR_TRUE);

    /* Execute workqueue */
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 2);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&next), MR_FALSE);

    /* Delete work */
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_del(&next);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, delayed_order_cancel) {
    mr_workqueue_t queue;
    test_work_ctx_t ctx;
    mr_work_t canceled;
    mr_work_t early;
    mr_work_t late;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_work_ctx_t){0};

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&late, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&early, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&canceled, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_bind(&late, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_bind(&early, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_bind(&canceled, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Schedule work delayed */
    ret = mr_work_delayed_schedule(&late, 20);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_delayed_schedule(&early, 5);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_delayed_schedule(&canceled, 3);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_cancel(&canceled);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Increase clock */
    mr_clock_increase(4);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 0);
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 0);

    mr_clock_increase(1);
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 1);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_work, &early);

    mr_clock_increase(15);
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 2);
    MR_TEST_ASSERT_EQ_PTR(ctx.last_work, &late);

    /* Delete work */
    ret = mr_work_del(&late);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_del(&early);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_del(&canceled);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, dying_rejects_work) {
    mr_workqueue_t queue;
    mr_work_t work;
    mr_err_t ret;

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&work, test_work_entry, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Store atomic value */
    mr_atomic_store(&queue.dying, MR_TRUE);
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_ENOENT);
    ret = mr_workqueue_work(&queue, &work);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_ENOENT);
    ret = mr_workqueue_delayed_work(&queue, &work, 1);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_ENOENT);

    mr_atomic_store(&queue.dying, MR_FALSE);
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, get_put) {
    mr_workqueue_t queue;
    mr_work_t work;
    mr_err_t ret;

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_NE_PTR(mr_workqueue_get(&queue), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_put(&queue), MR_FALSE);

    /* Init work */
    ret = mr_work_init(&work, test_work_entry, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_NE_PTR(mr_work_get(&work), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_work_put(&work), MR_FALSE);

    /* Delete work */
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(work, cancel_idle) {
    mr_workqueue_t queue;
    test_work_ctx_t ctx;
    mr_work_t work;
    mr_err_t ret;

    /* Init test data */
    ctx = (test_work_ctx_t){0};

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&work, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Cancel work */
    ret = mr_work_cancel(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work), MR_FALSE);
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.run_count, 0);

    /* Delete work */
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

#if defined(MR_USE_WORKQUEUE_HOOK)
typedef struct test_hook_ctx {
    int suspend_called;
    int wakeup_called;
} test_hook_ctx_t;

static void test_hook_suspend(struct mr_workqueue *queue, void *param) {
    test_hook_ctx_t *ctx;

    ctx = param;

    MR_IGNORE(queue);
    ctx->suspend_called = 1;
}

static void test_hook_wakeup(struct mr_workqueue *queue, void *param) {
    test_hook_ctx_t *ctx;

    ctx = param;

    MR_IGNORE(queue);
    ctx->wakeup_called = 1;
}

MR_TEST(work, hook) {
    test_hook_ctx_t hook_ctx;
    mr_workqueue_hook_t hook;
    mr_workqueue_t queue;
    test_work_ctx_t ctx;
    mr_work_t work1;
    mr_work_t work;
    mr_err_t ret;

    /* Init test data */
    hook_ctx = (test_hook_ctx_t){0};
    hook = (mr_workqueue_hook_t){.suspend = test_hook_suspend,
                                .wakeup = test_hook_wakeup,
                                .param = &hook_ctx};
    ctx = (test_work_ctx_t){0};

    /* Init workqueue */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Set workqueue hook */
    mr_workqueue_hook_set(&queue, &hook);

    /* Init work */
    ret = mr_work_init(&work, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Bind work */
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init work */
    ret = mr_work_init(&work1, test_work_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Bind work */
    ret = mr_work_bind(&work1, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Schedule work */
    hook_ctx.wakeup_called = 0;
    ret = mr_work_schedule(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(hook_ctx.wakeup_called, 1);

    ret = mr_work_schedule(&work1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(hook_ctx.wakeup_called, 1);

    /* Execute workqueue */
    hook_ctx.suspend_called = 0;
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(hook_ctx.suspend_called, 1);

    /* Delete work */
    ret = mr_work_del(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    ret = mr_work_del(&work1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete workqueue */
    ret = mr_workqueue_del(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

#endif /* defined(MR_USE_WORKQUEUE_HOOK) */

/* Helpers */
typedef struct deep_work_ctx {
    int total;
    mr_tick_t base_tick;
    int id_order[8];
    int order_n;
    int tick_fired[4];
    mr_workqueue_t *queue;
    mr_work_t *works[4];
    int cancel_target;
    int del_target;
    int resubmit_limit;
    int resubmit_ret;
    int self_del_ret;
} deep_work_ctx_t;

typedef struct deep_work_arg {
    deep_work_ctx_t *ctx;
    int id;
} deep_work_arg_t;

static void deep_work_record(deep_work_ctx_t *ctx, int id) {
    if (ctx->order_n < 8) {
        ctx->id_order[ctx->order_n] = id;
    }
    ctx->order_n++;
    ctx->total++;
    if ((id >= 0) && (id < 4)) {
        ctx->tick_fired[id] = (int)(mr_clock_tick() - ctx->base_tick);
    }
}

static void deep_work_entry(struct mr_work *work, void *param) {
    deep_work_arg_t *arg;

    arg = param;

    MR_IGNORE(work);
    deep_work_record(arg->ctx, arg->id);
}

static void deep_work_cancel_sibling_entry(struct mr_work *work, void *param) {
    deep_work_arg_t *arg;
    deep_work_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    MR_IGNORE(work);
    deep_work_record(ctx, arg->id);
    if (ctx->cancel_target >= 0) {
        mr_work_cancel(ctx->works[ctx->cancel_target]);
        ctx->cancel_target = -1;
    }
}

static void deep_work_del_sibling_entry(struct mr_work *work, void *param) {
    deep_work_arg_t *arg;
    deep_work_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    MR_IGNORE(work);
    deep_work_record(ctx, arg->id);
    if (ctx->del_target >= 0) {
        mr_work_del(ctx->works[ctx->del_target]);
        ctx->del_target = -1;
    }
}

static void deep_work_resubmit_entry(struct mr_work *work, void *param) {
    deep_work_arg_t *arg;
    deep_work_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    deep_work_record(ctx, arg->id);
    if (ctx->total < ctx->resubmit_limit) {
        ctx->resubmit_ret = (int)mr_work_schedule(work);
    }
}

static void deep_work_self_del_entry(struct mr_work *work, void *param) {
    deep_work_arg_t *arg;
    deep_work_ctx_t *ctx;

    arg = param;
    ctx = arg->ctx;

    deep_work_record(ctx, arg->id);
    ctx->self_del_ret = (int)mr_work_del(work);
}

static void deep_work_reset(deep_work_ctx_t *ctx) {
    int i;

    ctx->total = 0;
    ctx->base_tick = mr_clock_tick();
    ctx->order_n = 0;
    ctx->queue = MR_NULL;
    ctx->cancel_target = -1;
    ctx->del_target = -1;
    ctx->resubmit_limit = 0;
    ctx->resubmit_ret = 0;
    ctx->self_del_ret = 0;
    for (i = 0; i < 4; i++) {
        ctx->works[i] = MR_NULL;
        ctx->tick_fired[i] = -1;
        ctx->id_order[i] = -1;
    }
}

MR_TEST(work, deep_batch_fifo_order) {
    deep_work_arg_t args[4];
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    mr_work_t works[4];
    mr_err_t ret;
    int i;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;

    /* Schedule test work */
    for (i = 0; i < 4; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        ret = mr_work_init(&works[i], deep_work_entry, &args[i]);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        ctx.works[i] = &works[i];
        ret = mr_work_bind(&works[i], &queue);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        ret = mr_work_schedule(&works[i]);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }

    /* Execute workqueue */
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 4);
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 4);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[2], 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[3], 3);
    for (i = 0; i < 4; i++) {
        MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&works[i]), MR_FALSE);
    }

    /* A drained queue executes to a no-op */
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 4);

    /* Check batch fifo order */
    for (i = 0; i < 4; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[i]), 0);
    }
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}

MR_TEST(work, deep_cancel_sibling_from_work) {
    deep_work_arg_t args[3];
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    mr_work_t works[3];
    mr_err_t ret;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;
    ctx.cancel_target = 1;

    /* Init work */
    args[0].ctx = &ctx;
    args[0].id = 0;
    args[1].ctx = &ctx;
    args[1].id = 1;
    args[2].ctx = &ctx;
    args[2].id = 2;
    ret = mr_work_init(&works[0], deep_work_cancel_sibling_entry, &args[0]);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&works[1], deep_work_entry, &args[1]);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&works[2], deep_work_entry, &args[2]);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Bind work */
    ctx.works[0] = &works[0];
    ctx.works[1] = &works[1];
    ctx.works[2] = &works[2];
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[0], &queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[1], &queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[2], &queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&works[0]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&works[1]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&works[2]), 0);

    /* Execute workqueue */
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 2);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&works[1]), MR_FALSE);

    /* Delete work */
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[0]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[1]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[2]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}

MR_TEST(work, deep_del_sibling_from_work) {
    deep_work_arg_t args[2];
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    mr_work_t works[2];
    mr_err_t ret;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;
    ctx.del_target = 1;

    /* Init work */
    args[0].ctx = &ctx;
    args[0].id = 0;
    args[1].ctx = &ctx;
    args[1].id = 1;
    ret = mr_work_init(&works[0], deep_work_del_sibling_entry, &args[0]);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&works[1], deep_work_entry, &args[1]);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.works[0] = &works[0];
    ctx.works[1] = &works[1];
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[0], &queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[1], &queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&works[0]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&works[1]), 0);

    /* Execute workqueue */
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&works[1]), MR_FALSE);

    /* Delete work */
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[0]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}

MR_TEST(work, deep_self_resubmit_from_work) {
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    deep_work_arg_t arg;
    mr_work_t work;
    mr_err_t ret;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;
    ctx.resubmit_limit = 3;

    /* Init work */
    arg.ctx = &ctx;
    arg.id = 0;
    ret = mr_work_init(&work, deep_work_resubmit_entry, &arg);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.works[0] = &work;
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&work, &queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&work), 0);

    /* Execute workqueue */
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 1);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work), MR_TRUE);

    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 2);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work), MR_TRUE);

    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 3);
    MR_TEST_ASSERT_EQ_INT(ctx.resubmit_ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work), MR_FALSE);

    /* No more resubmission past the limit */
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 3);

    /* Delete work */
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}

MR_TEST(work, deep_self_del_from_work) {
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    deep_work_arg_t arg;
    mr_work_t work;
    mr_err_t ret;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;

    /* Init work */
    arg.ctx = &ctx;
    arg.id = 0;
    ret = mr_work_init(&work, deep_work_self_del_entry, &arg);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.works[0] = &work;
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&work, &queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&work), 0);

    /* Execute workqueue */
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 1);
    MR_TEST_ASSERT_EQ_INT(ctx.self_del_ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&work), MR_FALSE);

    /* Delete workqueue */
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}

MR_TEST(work, deep_rebind_second_queue) {
    mr_workqueue_t queue1;
    mr_workqueue_t queue2;
    deep_work_ctx_t ctx;
    deep_work_arg_t arg;
    mr_work_t work;
    mr_err_t ret;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_workqueue_init(&queue2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue1;

    /* Init work */
    arg.ctx = &ctx;
    arg.id = 0;
    ret = mr_work_init(&work, deep_work_entry, &arg);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.works[0] = &work;
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&work, &queue1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(&queue1), 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 1);

    /* Direct submission to queue2 updates the work binding */
    ret = mr_workqueue_work(&queue2, &work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_cancel(&work), 0);
    ret = mr_work_schedule(&work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Execute workqueue */
    ret = mr_workqueue_execute(&queue1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 1);
    ret = mr_workqueue_execute(&queue2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 2);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&work), MR_FALSE);

    /* Delete work */
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue2), 0);
}

MR_TEST(work, deep_delayed_fifo_same_tick) {
    deep_work_arg_t args[3];
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    mr_work_t works[3];
    mr_err_t ret;
    int i;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;

    /* Schedule test work */
    for (i = 0; i < 3; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        ret = mr_work_init(&works[i], deep_work_entry, &args[i]);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        ctx.works[i] = &works[i];
        MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[i], &queue), 0);
        ret = mr_work_delayed_schedule(&works[i], 5);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
    }

    /* Execute scheduled work */
    for (i = 0; i < 5; i++) {
        mr_clock_increase(1);
        MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(&queue), 0);
        MR_TEST_EXPECT_EQ_INT(ctx.total, i == 4 ? 3 : 0);
    }
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 3);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[2], 2);

    /* Check delayed fifo same tick */
    for (i = 0; i < 3; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[i]), 0);
    }
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}

MR_TEST(work, deep_delayed_out_of_order_deadlines) {
    deep_work_arg_t args[3];
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    mr_work_t works[3];
    mr_err_t ret;
    int i;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;

    /* Check delayed out of order */
    for (i = 0; i < 3; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        ret = mr_work_init(&works[i], deep_work_entry, &args[i]);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        ctx.works[i] = &works[i];
        MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[i], &queue), 0);
    }

    /* Insert late, then middle, then early */
    MR_TEST_ASSERT_EQ_INT(mr_work_delayed_schedule(&works[2], 20), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_delayed_schedule(&works[1], 12), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_delayed_schedule(&works[0], 5), 0);

    /* Execute scheduled work */
    for (i = 0; i < 20; i++) {
        mr_clock_increase(1);
        MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(&queue), 0);
    }
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 3);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[2], 2);
    /* The realtime tick thread can only make the clock run early, so the
       relative fire tick is at least the requested delay */
    MR_TEST_EXPECT_GE_INT(ctx.tick_fired[0], 5);
    MR_TEST_EXPECT_GE_INT(ctx.tick_fired[1], 12);
    MR_TEST_EXPECT_GE_INT(ctx.tick_fired[2], 20);
    MR_TEST_EXPECT_LE_INT(ctx.tick_fired[0], 5 + 128);
    MR_TEST_EXPECT_LE_INT(ctx.tick_fired[1], 12 + 128);
    MR_TEST_EXPECT_LE_INT(ctx.tick_fired[2], 20 + 128);

    /* Check delayed out of order */
    for (i = 0; i < 3; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[i]), 0);
    }
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}

MR_TEST(work, deep_delayed_cancel_rearm) {
    deep_work_arg_t args[2];
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    mr_work_t works[2];
    mr_err_t ret;
    int i;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;

    /* Init work */
    args[0].ctx = &ctx;
    args[0].id = 0;
    args[1].ctx = &ctx;
    args[1].id = 1;
    ret = mr_work_init(&works[0], deep_work_entry, &args[0]);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&works[1], deep_work_entry, &args[1]);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.works[0] = &works[0];
    ctx.works[1] = &works[1];
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[0], &queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[1], &queue), 0);

    /* Schedule work delayed */
    MR_TEST_ASSERT_EQ_INT(mr_work_delayed_schedule(&works[0], 10), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_cancel(&works[0]), 0);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&works[0]), MR_FALSE);

    /* The timer rearms from the stopped state for the new delayed work */
    MR_TEST_ASSERT_EQ_INT(mr_work_delayed_schedule(&works[1], 3), 0);
    for (i = 0; i < 12; i++) {
        mr_clock_increase(1);
        MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(&queue), 0);
    }
    MR_TEST_ASSERT_EQ_INT(ctx.order_n, 1);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 1);
    MR_TEST_EXPECT_GE_INT(ctx.tick_fired[1], 3);
    MR_TEST_EXPECT_LE_INT(ctx.tick_fired[1], 3 + 128);
    MR_TEST_ASSERT_EQ_INT(ctx.tick_fired[0], -1);

    /* Delete work */
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[0]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[1]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}

MR_TEST(work, deep_delayed_zero_mixes_with_batch) {
    deep_work_arg_t args[2];
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    mr_work_t works[2];
    mr_err_t ret;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;

    /* Init work */
    args[0].ctx = &ctx;
    args[0].id = 0;
    args[1].ctx = &ctx;
    args[1].id = 1;
    ret = mr_work_init(&works[0], deep_work_entry, &args[0]);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&works[1], deep_work_entry, &args[1]);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.works[0] = &works[0];
    ctx.works[1] = &works[1];
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[0], &queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[1], &queue), 0);

    /* Schedule work delayed */
    MR_TEST_ASSERT_EQ_INT(mr_work_delayed_schedule(&works[0], 0), 0);
    MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&works[0]), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&works[1]), 0);

    /* A delayed request on a pending work is rejected as busy */
    MR_TEST_EXPECT_EQ_INT(mr_work_delayed_schedule(&works[1], 5), -MR_EBUSY);

    /* Execute workqueue */
    ret = mr_workqueue_execute(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 2);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(ctx.id_order[1], 1);

    /* Delete work */
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[0]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[1]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}

MR_TEST(work, deep_queue_reinit_and_rebind) {
    mr_workqueue_t queue2;
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    deep_work_arg_t arg;
    mr_work_t work;
    mr_err_t ret;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;

    /* Init work */
    arg.ctx = &ctx;
    arg.id = 0;
    ret = mr_work_init(&work, deep_work_entry, &arg);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.works[0] = &work;
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&work, &queue), 0);

    /* Schedule work */
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
    ret = mr_work_schedule(&work);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_ENOENT);

    /* Reinitialize the same static queue and rebind the work */
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&queue), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&work), -MR_ENOENT);
    ret = mr_work_bind(&work, &queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(&queue), 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 1);

    /* A second queue keeps working after the first was recycled */
    ret = mr_workqueue_init(&queue2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_workqueue_work(&queue2, &work);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(&queue2), 0);
    MR_TEST_ASSERT_EQ_INT(ctx.total, 2);

    /* Delete work */
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue2), 0);
}

#if defined(MR_USE_TEST_PTHREAD)
#define DEEP_WORK_MT_THREADS            (4)
#define DEEP_WORK_MT_ITERS              (250)

typedef struct deep_work_mt_arg {
    deep_work_arg_t arg;
    mr_workqueue_t *queue;
    int offset;
} deep_work_mt_arg_t;

static void *deep_work_mt_producer(void *argument) {
    deep_work_mt_arg_t *mt_arg;
    static mr_work_t works[DEEP_WORK_MT_THREADS * DEEP_WORK_MT_ITERS];
    int base;
    int i;

    mt_arg = argument;
    base = mt_arg->offset * DEEP_WORK_MT_ITERS;

    for (i = 0; i < DEEP_WORK_MT_ITERS; i++) {
        if (mr_work_init(&works[base + i], deep_work_entry, &mt_arg->arg)
            != 0) {
            return MR_NULL;
        }
        if (mr_work_bind(&works[base + i], mt_arg->queue) != 0) {
            return MR_NULL;
        }
        if (mr_work_schedule(&works[base + i]) != 0) {
            return MR_NULL;
        }
    }
    return MR_NULL;
}

MR_TEST(work, deep_concurrent_submit) {
    deep_work_mt_arg_t mt_args[DEEP_WORK_MT_THREADS];
    pthread_t threads[DEEP_WORK_MT_THREADS];
    mr_workqueue_t queue;
    deep_work_ctx_t ctx;
    int created;
    int spins;
    int ret;
    int i;

    /* Prepare test data */
    created = 0;
    spins = 0;

    /* Init workqueue */
    deep_work_reset(&ctx);
    ret = mr_workqueue_init(&queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ctx.queue = &queue;

    /* Start worker threads */
    for (i = 0; i < DEEP_WORK_MT_THREADS; i++) {
        mt_args[i].arg.ctx = &ctx;
        mt_args[i].arg.id = i;
        mt_args[i].queue = &queue;
        mt_args[i].offset = i;
        ret = pthread_create(&threads[i], MR_NULL, deep_work_mt_producer,
                             &mt_args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        created++;
    }
    for (i = 0; i < created; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(threads[i], MR_NULL), 0);
    }
    if (created != DEEP_WORK_MT_THREADS) {
        MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
        return;
    }

    /* All submissions are finished, one drain must run every work */
    while ((ctx.total < DEEP_WORK_MT_THREADS * DEEP_WORK_MT_ITERS)
           && (spins < 4)) {
        MR_TEST_EXPECT_EQ_INT(mr_workqueue_execute(&queue), 0);
        spins++;
    }
    MR_TEST_ASSERT_EQ_INT(ctx.total, DEEP_WORK_MT_THREADS * DEEP_WORK_MT_ITERS);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&queue), 0);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */

static void work_dummy_entry(mr_work_t *work, void *param) {
    MR_IGNORE(work);
    MR_IGNORE(param);
}

MR_TEST(work, schedule_after_queue_del_returns_enoent) {
    mr_workqueue_t *queue;
    mr_work_t works[5];
    int i;

    /* Create workqueue */
    queue = mr_workqueue_create();
    MR_TEST_ASSERT_NE_PTR(queue, MR_NULL);
    for (i = 0; i < 5; i++) {
        MR_TEST_ASSERT_EQ_INT(
            mr_work_init(&works[i], work_dummy_entry, MR_NULL), 0);
    }

    /* Bound only, completed, canceled, ready and delayed */
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&works[0], queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_work(queue, &works[1]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(queue), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_delayed_work(queue, &works[2], 100), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_cancel(&works[2]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_work(queue, &works[3]), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_delayed_work(queue, &works[4], 100), 0);

    /* Check detachment before trying to acquire a reference */
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(queue), 0);
    for (i = 0; i < 5; i++) {
        MR_TEST_ASSERT_EQ_INT(MR_WORK_IS_RUNNING(&works[i]), MR_FALSE);
        MR_TEST_ASSERT_EQ_PTR(works[i].state.queue, MR_NULL);
        MR_TEST_EXPECT_EQ_INT(mr_work_schedule(&works[i]), -MR_ENOENT);
        MR_TEST_EXPECT_EQ_INT(mr_work_delayed_schedule(&works[i], 1),
                              -MR_ENOENT);
        MR_TEST_ASSERT_EQ_INT(mr_work_del(&works[i]), 0);
    }
}

MR_TEST(work, rebind_preserves_pending_deadline) {
    mr_workqueue_t first;
    mr_workqueue_t second;
    mr_work_t work;
    mr_tick_t deadline;

    /* Rebinding must not overwrite a pending deadline */
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_init(&first), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_init(&second), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_init(&work, work_dummy_entry, MR_NULL), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&work, &first), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_delayed_schedule(&work, 100), 0);
    deadline = work.state.tick;
    MR_TEST_EXPECT_EQ_INT(mr_work_bind(&work, &second), -MR_EBUSY);
    MR_TEST_EXPECT_EQ_INT(mr_work_schedule(&work), -MR_EBUSY);
    MR_TEST_EXPECT_EQ_INT(work.state.tick, deadline);

    /* Only the new queue may invalidate the idle binding */
    MR_TEST_ASSERT_EQ_INT(mr_work_cancel(&work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&work, &second), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&first), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_schedule(&work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(&second), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(&second), 0);
}

static void work_delete_queue_entry(mr_work_t *work, void *param) {
    MR_IGNORE(work);
    mr_workqueue_del(param);
}

MR_TEST(work, delete_queue_in_callback) {
    mr_workqueue_t *queue;
    test_work_ctx_t ctx;
    mr_work_t sibling;
    mr_work_t work;

    /* Create workqueue */
    ctx = (test_work_ctx_t){0};
    queue = mr_workqueue_create();
    MR_TEST_ASSERT_NE_PTR(queue, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_work_init(&work, work_delete_queue_entry, queue),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_work_init(&sibling, test_work_entry, &ctx), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_work(queue, &work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_work(queue, &sibling), 0);

    /* Hold a reference while the first callback deletes the queue */
    MR_TEST_ASSERT_NE_PTR(mr_workqueue_get(queue), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(queue), 0);
    MR_TEST_EXPECT_EQ_INT(ctx.run_count, 1);

    /* Releasing the last reference unbinds both works */
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_put(queue), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_work_schedule(&work), -MR_ENOENT);
    MR_TEST_EXPECT_EQ_INT(mr_work_schedule(&sibling), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&sibling), 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_del(&work), 0);
}

static int work_self_del_ran = 0;
static mr_err_t work_self_del_ret = -1;

static void work_self_del_entry(mr_work_t *work, void *param) {
    int *flag;

    flag = (int *)param;

    /* Deleting dynamic work inside its own callback must not UAF */
    work_self_del_ret = mr_work_del(work);
    *flag = 1;
}

MR_TEST(work, dynamic_self_del_in_callback) {
    mr_workqueue_t *queue;
    mr_work_t *work;

    /* Create workqueue */
    work_self_del_ran = 0;
    work_self_del_ret = -1;
    queue = mr_workqueue_create();
    MR_TEST_ASSERT_NE_PTR(queue, MR_NULL);
    work = mr_work_create(work_self_del_entry, &work_self_del_ran);
    MR_TEST_ASSERT_NE_PTR(work, MR_NULL);

    /* Check workqueue work */
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_work(queue, work), 0);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_execute(queue), 0);
    MR_TEST_EXPECT_EQ_INT(work_self_del_ret, 0);
    MR_TEST_EXPECT_EQ_INT(work_self_del_ran, 1);
    MR_TEST_ASSERT_EQ_INT(mr_workqueue_del(queue), 0);
}

#if defined(MR_USE_TEST_PTHREAD)
/* Multi-thread test thread count definition */
#define MT_SCHED_THREADS                (3)

/* Multi-thread test per thread iteration count definition */
#define MT_SCHED_ITERS                  (100)

/* Multi-thread test total batch work count definition */
#define MT_WORK_COUNT                   (MT_SCHED_THREADS * MT_SCHED_ITERS)

/* Multi-thread test delayed per thread work count definition */
#define MT_DELAYED_ITERS                (40)

/* Multi-thread test delayed total work count definition */
#define MT_DELAYED_COUNT                (MT_SCHED_THREADS * MT_DELAYED_ITERS)

/* Multi-thread test spin safety limit definition */
#define MT_SCHED_SPIN_LIMIT             (2000000)

/* Multi-thread test idle drain limit definition */
#define MT_SCHED_IDLE_LIMIT             (100000)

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

/* Multi-thread work batch item type */
typedef struct mt_work_item {
    struct mt_work_ctx *ctx;
    int tag;
} mt_work_item_t;

/* Multi-thread work context type */
typedef struct mt_work_ctx {
    mr_workqueue_t queue;
    mr_atomic_t scheduled;
    mr_atomic_t executed;
    mr_atomic_t done;
    mr_uint8_t fired[MT_WORK_COUNT];
    mr_uint8_t cancelled[MT_WORK_COUNT];
    mr_work_t storage[MT_WORK_COUNT];
    mr_work_t *works[MT_WORK_COUNT];
    mr_work_t single;
    mt_work_item_t items[MT_WORK_COUNT];
} mt_work_ctx_t;

/* Multi-thread work worker argument type */
typedef struct mt_work_arg {
    mt_work_ctx_t *ctx;
    int id;
    int count;
} mt_work_arg_t;

static void mt_work_batch_entry(struct mr_work *work, void *param) {
    mt_work_item_t *item;
    mt_work_ctx_t *ctx;

    item = (mt_work_item_t *)param;
    ctx = item->ctx;

    MR_IGNORE(work);
    if ((item->tag >= 0) && (item->tag < MT_WORK_COUNT)) {
        ctx->fired[item->tag] += 1;
    }
    mr_atomic_fetch_add(&ctx->executed, 1);
}

static void mt_work_single_entry(struct mr_work *work, void *param) {
    mt_work_ctx_t *ctx;

    ctx = (mt_work_ctx_t *)param;

    MR_IGNORE(work);
    mr_atomic_fetch_add(&ctx->executed, 1);
}

static void *mt_work_executor(void *argument) {
    mt_work_arg_t *arg;
    mt_work_ctx_t *ctx;
    int spins;
    int idle;

    arg = argument;
    ctx = arg->ctx;
    idle = 0;
    spins = 0;

    while (spins < MT_SCHED_SPIN_LIMIT) {
        mr_workqueue_execute(&ctx->queue);
        mt_sched_point(spins);
        spins++;
        if (mr_atomic_load(&ctx->done) >= (mr_atomic_t)arg->count) {
            if (arg->id >= 0) {
                if ((int)mr_atomic_load(&ctx->executed) >= arg->id) {
                    break;
                }
            } else {
                idle++;
                if (idle > MT_SCHED_IDLE_LIMIT) {
                    break;
                }
            }
        }
    }
    mr_atomic_fetch_add(&ctx->done, 1);
    return MR_NULL;
}

static void *mt_work_producer(void *argument) {
    mr_work_t *work;
    int tag;
    mt_work_arg_t *arg;
    mt_work_ctx_t *ctx;
    int base;
    int i;

    arg = argument;
    ctx = arg->ctx;
    base = arg->id * arg->count;

    for (i = 0; i < arg->count; i++) {
        tag = base + i;
        work = mr_work_create(mt_work_batch_entry, &ctx->items[tag]);

        if (!work) {
            break;
        }
        ctx->works[tag] = work;
        if ((mr_work_bind(work, &ctx->queue) != 0)
            || (mr_work_schedule(work) != 0)) {
            break;
        }
        mr_atomic_fetch_add(&ctx->scheduled, 1);
        mt_sched_point(i);
    }
    mr_atomic_fetch_add(&ctx->done, 1);
    return MR_NULL;
}

static void *mt_work_statik_producer(void *argument) {
    int tag;
    mt_work_arg_t *arg;
    mt_work_ctx_t *ctx;
    int base;
    int i;

    arg = argument;
    ctx = arg->ctx;
    base = arg->id * arg->count;

    for (i = 0; i < arg->count; i++) {
        tag = base + i;

        if (mr_work_schedule(&ctx->storage[tag]) != 0) {
            break;
        }
        mr_atomic_fetch_add(&ctx->scheduled, 1);
        mt_sched_point(i);
    }
    mr_atomic_fetch_add(&ctx->done, 1);
    return MR_NULL;
}

static void *mt_work_delayed_producer(void *argument) {
    int tag;
    mt_work_arg_t *arg;
    mt_work_ctx_t *ctx;
    int base;
    int i;

    arg = argument;
    ctx = arg->ctx;
    base = arg->id * arg->count;

    for (i = 0; i < arg->count; i++) {
        tag = base + i;

        if (mr_work_delayed_schedule(&ctx->storage[tag], 2) != 0) {
            break;
        }
        mr_atomic_fetch_add(&ctx->scheduled, 1);
        mt_sched_point(i);
    }
    mr_atomic_fetch_add(&ctx->done, 1);
    return MR_NULL;
}

static void *mt_work_contender(void *argument) {
    mt_work_arg_t *arg;
    mt_work_ctx_t *ctx;
    int i;

    arg = argument;
    ctx = arg->ctx;

    for (i = 0; i < arg->count; i++) {
        if (mr_work_schedule(&ctx->single) == 0) {
            mr_atomic_fetch_add(&ctx->scheduled, 1);
        }
        mt_sched_point(i);
    }
    mr_atomic_fetch_add(&ctx->done, 1);
    return MR_NULL;
}

static void *mt_work_canceller(void *argument) {
    mt_work_arg_t *arg;
    mt_work_ctx_t *ctx;
    int i;

    arg = argument;
    ctx = arg->ctx;

    for (i = 0; i < arg->count; i += 3) {
        mr_work_cancel(&ctx->storage[i]);
        ctx->cancelled[i] = 1;
        mt_sched_point(i);
    }
    mr_atomic_fetch_add(&ctx->done, 1);
    return MR_NULL;
}

MR_TEST(work, mt_producer_executor_conservation) {
    mt_sched_thread_t threads[MT_SCHED_THREADS + 1];
    mt_work_arg_t args[MT_SCHED_THREADS + 1];
    /* Static so the tick thread timer callback never touches
     * reused stack memory after the case returns */
    static mt_work_ctx_t ctx;
    int spins;
    int i;
    int ret;

    spins = 0;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    for (i = 0; i < MT_WORK_COUNT; i++) {
        ctx.items[i].ctx = &ctx;
        ctx.items[i].tag = i;
    }
    ret = mr_workqueue_init(&ctx.queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Start worker threads */
    for (i = 0; i < MT_SCHED_THREADS; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        args[i].count = MT_SCHED_ITERS;
        threads[i].started = 0;
        threads[i].id = i;
        ret = pthread_create(&threads[i].handle, MR_NULL, mt_work_producer,
                             &args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        threads[i].started = 1;
    }
    args[MT_SCHED_THREADS].ctx = &ctx;
    args[MT_SCHED_THREADS].id = MT_WORK_COUNT;
    args[MT_SCHED_THREADS].count = MT_SCHED_THREADS;
    threads[MT_SCHED_THREADS].started = 0;
    threads[MT_SCHED_THREADS].id = -1;
    ret = pthread_create(&threads[MT_SCHED_THREADS].handle, MR_NULL,
                         mt_work_executor, &args[MT_SCHED_THREADS]);
    if (ret == 0) {
        threads[MT_SCHED_THREADS].started = 1;
    }
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, MT_SCHED_THREADS), 0);
    MR_TEST_EXPECT_EQ_INT(
        mt_sched_join(&threads[MT_SCHED_THREADS],
                      threads[MT_SCHED_THREADS].started ? 1 : 0),
        0);

    /* Final drain on the main thread in case the executor left early */
    while ((spins < 1000)
           && ((int)mr_atomic_load(&ctx.executed)
               < (int)mr_atomic_load(&ctx.scheduled))) {
        mr_workqueue_execute(&ctx.queue);
        spins++;
    }

    /* Every scheduled work must have executed exactly once */
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.scheduled),
                           (mr_uint32_t)MT_WORK_COUNT);
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.executed),
                           (mr_uint32_t)mr_atomic_load(&ctx.scheduled));
    for (i = 0; i < MT_WORK_COUNT; i++) {
        if (ctx.fired[i] != 1) {
            MR_TEST_EXPECT_EQ_INT(ctx.fired[i], 1);
            break;
        }
    }

    /* Delete the dynamic works only after the executor has been joined */
    for (i = 0; i < MT_WORK_COUNT; i++) {
        if (ctx.works[i]) {
            MR_TEST_EXPECT_EQ_INT(mr_work_del(ctx.works[i]), 0);
        }
    }
    MR_TEST_EXPECT_EQ_INT(mr_workqueue_del(&ctx.queue), 0);
    /* Note: deleting a dynamic work while an executor may still dispatch
     * its entry is inherently racy(use after free) and is deliberately
     * not exercised here */
}

MR_TEST(work, mt_cancel_vs_execute_race) {
    mt_sched_thread_t threads[MT_SCHED_THREADS + 1];
    mt_work_arg_t args[MT_SCHED_THREADS + 1];
    /* Static so the tick thread timer callback never touches
     * reused stack memory after the case returns */
    static mt_work_ctx_t ctx;
    int producers;
    int per_producer;
    unsigned int fired_total;
    int i;
    int ret;

    /* Prepare test data */
    producers = 2;
    per_producer = 100;
    fired_total = 0;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    ret = mr_workqueue_init(&ctx.queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    for (i = 0; i < producers * per_producer; i++) {
        ctx.items[i].ctx = &ctx;
        ctx.items[i].tag = i;
        ret = mr_work_init(&ctx.storage[i], mt_work_batch_entry, &ctx.items[i]);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        MR_TEST_ASSERT_EQ_INT(mr_work_bind(&ctx.storage[i], &ctx.queue), 0);
    }

    /* Start worker threads */
    for (i = 0; i < producers; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        args[i].count = per_producer;
        threads[i].started = 0;
        threads[i].id = i;
        ret = pthread_create(&threads[i].handle, MR_NULL,
                             mt_work_statik_producer, &args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        threads[i].started = 1;
    }
    args[producers].ctx = &ctx;
    args[producers].id = 0;
    args[producers].count = producers * per_producer;
    threads[producers].started = 0;
    threads[producers].id = -1;
    ret = pthread_create(&threads[producers].handle, MR_NULL, mt_work_canceller,
                         &args[producers]);
    if (ret == 0) {
        threads[producers].started = 1;
    }
    args[producers + 1].ctx = &ctx;
    args[producers + 1].id = -1;
    args[producers + 1].count = producers + 1;
    threads[producers + 1].started = 0;
    threads[producers + 1].id = -1;
    ret = pthread_create(&threads[producers + 1].handle, MR_NULL,
                         mt_work_executor, &args[producers + 1]);
    if (ret == 0) {
        threads[producers + 1].started = 1;
    }
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, producers + 2), 0);

    /* Final flush so every uncancelled scheduled work has been run */
    for (i = 0; i < 4; i++) {
        mr_workqueue_execute(&ctx.queue);
    }

    /* A cancelled work may run zero times(raced before pop) or once
     * (already popped) but never more than once */
    for (i = 0; i < producers * per_producer; i++) {
        if (ctx.fired[i] > 1) {
            MR_TEST_EXPECT_LE_UINT(ctx.fired[i], 1);
            break;
        }
    }
    for (i = 0; i < producers * per_producer; i++) {
        fired_total += ctx.fired[i];
    }
    MR_TEST_EXPECT_LE_UINT(fired_total,
                           (mr_uint32_t)(producers * per_producer));
    MR_TEST_EXPECT_EQ_UINT(fired_total,
                           (mr_uint32_t)mr_atomic_load(&ctx.executed));

    /* Check cancel and execute */
    for (i = 0; i < producers * per_producer; i++) {
        MR_TEST_EXPECT_EQ_INT(mr_work_del(&ctx.storage[i]), 0);
    }
    MR_TEST_EXPECT_EQ_INT(mr_workqueue_del(&ctx.queue), 0);
}

MR_TEST(work, mt_delayed_concurrent_fire) {
    mt_sched_thread_t threads[MT_SCHED_THREADS + 1];
    mt_work_arg_t args[MT_SCHED_THREADS + 1];
    /* Static so the tick thread timer callback never touches
     * reused stack memory after the case returns */
    static mt_work_ctx_t ctx;
    int i;
    int ret;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    ret = mr_workqueue_init(&ctx.queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    for (i = 0; i < MT_DELAYED_COUNT; i++) {
        ctx.items[i].ctx = &ctx;
        ctx.items[i].tag = i;
        ret = mr_work_init(&ctx.storage[i], mt_work_batch_entry, &ctx.items[i]);
        MR_TEST_ASSERT_EQ_INT(ret, 0);
        MR_TEST_ASSERT_EQ_INT(mr_work_bind(&ctx.storage[i], &ctx.queue), 0);
    }

    /* Start worker threads */
    for (i = 0; i < MT_SCHED_THREADS; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        args[i].count = MT_DELAYED_ITERS;
        threads[i].started = 0;
        threads[i].id = i;
        ret = pthread_create(&threads[i].handle, MR_NULL,
                             mt_work_delayed_producer, &args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        threads[i].started = 1;
    }
    args[MT_SCHED_THREADS].ctx = &ctx;
    args[MT_SCHED_THREADS].id = MT_DELAYED_COUNT;
    args[MT_SCHED_THREADS].count = MT_SCHED_THREADS;
    threads[MT_SCHED_THREADS].started = 0;
    threads[MT_SCHED_THREADS].id = -1;
    ret = pthread_create(&threads[MT_SCHED_THREADS].handle, MR_NULL,
                         mt_work_executor, &args[MT_SCHED_THREADS]);
    if (ret == 0) {
        threads[MT_SCHED_THREADS].started = 1;
    }
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, MT_SCHED_THREADS), 0);
    MR_TEST_EXPECT_EQ_INT(
        mt_sched_join(&threads[MT_SCHED_THREADS],
                      threads[MT_SCHED_THREADS].started ? 1 : 0),
        0);

    /* The realtime tick thread advances the clock, the executor drains
     * the queue as the delayed works expire */
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.executed),
                           (mr_uint32_t)MT_DELAYED_COUNT);
    for (i = 0; i < MT_DELAYED_COUNT; i++) {
        if (ctx.fired[i] != 1) {
            MR_TEST_EXPECT_EQ_INT(ctx.fired[i], 1);
            break;
        }
    }

    /* Check concurrent delayed work */
    for (i = 0; i < MT_DELAYED_COUNT; i++) {
        MR_TEST_EXPECT_EQ_INT(mr_work_del(&ctx.storage[i]), 0);
    }
    MR_TEST_EXPECT_EQ_INT(mr_workqueue_del(&ctx.queue), 0);
}

MR_TEST(work, mt_single_work_contended_schedule) {
    mt_sched_thread_t threads[MT_SCHED_THREADS + 1];
    mt_work_arg_t args[MT_SCHED_THREADS + 1];
    /* Static so the tick thread timer callback never touches
     * reused stack memory after the case returns */
    static mt_work_ctx_t ctx;
    int i;
    int ret;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    ret = mr_workqueue_init(&ctx.queue);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_work_init(&ctx.single, mt_work_single_entry, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_work_bind(&ctx.single, &ctx.queue), 0);

    /* Start worker threads */
    for (i = 0; i < MT_SCHED_THREADS; i++) {
        args[i].ctx = &ctx;
        args[i].id = i;
        args[i].count = 200;
        threads[i].started = 0;
        threads[i].id = i;
        ret = pthread_create(&threads[i].handle, MR_NULL, mt_work_contender,
                             &args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        threads[i].started = 1;
    }
    args[MT_SCHED_THREADS].ctx = &ctx;
    args[MT_SCHED_THREADS].id = -1;
    args[MT_SCHED_THREADS].count = MT_SCHED_THREADS;
    threads[MT_SCHED_THREADS].started = 0;
    threads[MT_SCHED_THREADS].id = -1;
    ret = pthread_create(&threads[MT_SCHED_THREADS].handle, MR_NULL,
                         mt_work_executor, &args[MT_SCHED_THREADS]);
    if (ret == 0) {
        threads[MT_SCHED_THREADS].started = 1;
    }
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, MT_SCHED_THREADS), 0);
    MR_TEST_EXPECT_EQ_INT(
        mt_sched_join(&threads[MT_SCHED_THREADS],
                      threads[MT_SCHED_THREADS].started ? 1 : 0),
        0);

    /* Execute scheduled work */
    for (i = 0; i < 4; i++) {
        mr_workqueue_execute(&ctx.queue);
    }

    /* Every successful schedule must produce exactly one execution */
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.executed),
                           (mr_uint32_t)mr_atomic_load(&ctx.scheduled));
    MR_TEST_EXPECT_LE_UINT((mr_uint32_t)mr_atomic_load(&ctx.scheduled),
                           (mr_uint32_t)(MT_SCHED_THREADS * 200));
    MR_TEST_EXPECT_EQ_INT(MR_WORK_IS_RUNNING(&ctx.single), MR_FALSE);

    /* Delete work */
    MR_TEST_EXPECT_EQ_INT(mr_work_del(&ctx.single), 0);
    MR_TEST_EXPECT_EQ_INT(mr_workqueue_del(&ctx.queue), 0);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */
#endif /* defined(MR_USE_WORK) */
#endif /* defined(MR_USE_TEST) */
