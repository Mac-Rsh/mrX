/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_IRQ)
#include <mrX/kernel/mr_irq.h>
#if defined(MR_USE_TEST_PTHREAD)
#if defined(MR_USE_IRQ_DEFER)
#include <pthread.h>
#include <sched.h>
#include <mrX/libc/mr_atomic.h>
#include <mrX/libc/mr_string.h>
#endif /* defined(MR_USE_IRQ_DEFER) */
#endif /* defined(MR_USE_TEST_PTHREAD) */

static mr_uint8_t last_priority = 0;
static mr_uint8_t last_type = 0;
static mr_int32_t last_irq = -1;
static int handle_count = 0;
static int enable_count = 0;
static int disable_count = 0;
static int unmask_count = 0;
static int mask_count = 0;

static void test_irq_reset(void) {
    last_priority = 0;
    last_type = 0;
    last_irq = -1;
    handle_count = 0;
    enable_count = 0;
    disable_count = 0;
    unmask_count = 0;
    mask_count = 0;
}

static void irq_priority_set(mr_uint32_t irq, mr_uint8_t priority, void *priv) {
    MR_IGNORE(priv);

    last_irq = (mr_int32_t)irq;
    last_priority = priority;
}

static void irq_type_set(mr_uint32_t irq, mr_uint8_t type, void *priv) {
    MR_IGNORE(priv);

    last_irq = (mr_int32_t)irq;
    last_type = type;
}

static void irq_enable(mr_uint32_t irq, void *priv) {
    MR_IGNORE(priv);

    last_irq = (mr_int32_t)irq;
    enable_count++;
}

static void irq_unmask(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);

    unmask_count++;
}

static void irq_disable(mr_uint32_t irq, void *priv) {
    MR_IGNORE(priv);

    last_irq = (mr_int32_t)irq;
    disable_count++;
}

static void irq_mask(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);

    mask_count++;
}

static mr_irq_ops_t mock_irq_ops = {
    .priority_set = irq_priority_set,
    .type_set = irq_type_set,
    .enable = irq_enable,
    .unmask = irq_unmask,
    .disable = irq_disable,
    .mask = irq_mask,
};

static mr_irq_return_t test_irq_handler(mr_uint32_t irq, void *owner) {
    MR_IGNORE(irq);
    MR_IGNORE(owner);
    handle_count++;
    return MR_IRQ_HANDLED;
}

MR_TEST(irq, init_del) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 1, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&irq), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(irq.istart, 0);
    MR_TEST_ASSERT_EQ_INT(irq.iend, 1);

    /* Delete IRQ */
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&irq), MR_FALSE);
}

MR_TEST(irq, create_del) {
    mr_irq_t *irq;
    mr_err_t ret;

    /* Create IRQ */
    irq = mr_irq_create(0, 1, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_NE_PTR(irq, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(irq), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(irq->istart, 0);
    MR_TEST_ASSERT_EQ_INT(irq->iend, 1);

    /* Delete IRQ */
    ret = mr_irq_del(irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, request_free) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset test state */
    test_irq_reset();

    /* Request IRQ */
    ret = mr_irq_request(0, test_irq_handler, &irq, MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_NE_INT(ret, 0);

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Reset test state */
    test_irq_reset();
    ret = mr_irq_request(0, test_irq_handler, &irq, MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(last_irq, 0);
    MR_TEST_ASSERT_EQ_INT(last_type, MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(last_priority, 0);

    test_irq_reset();
    ret = mr_irq_free(0, &irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(last_irq, 0);

    /* Request IRQ */
    ret = mr_irq_request(0, test_irq_handler, &irq, MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, priority_set_get) {
    mr_irq_t irq;
    mr_err_t ret;
    int priority;

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Reset test state */
    test_irq_reset();
    ret = mr_irq_priority_set(0, 5);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(last_irq, 0);
    MR_TEST_ASSERT_EQ_INT(last_priority, 5);

    /* Check IRQ priority */
    priority = mr_irq_priority(0);
    MR_TEST_ASSERT_EQ_INT(priority, 5);

    /* Delete IRQ */
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, type_get) {
    mr_irq_t irq;
    mr_err_t ret;
    int type;

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ */
    ret = mr_irq_request(0, test_irq_handler, &irq, MR_IRQ_EDGE_FALLING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check IRQ type */
    type = mr_irq_type(0);
    MR_TEST_ASSERT_EQ_INT(type, MR_IRQ_EDGE_FALLING);

    /* Free IRQ */
    ret = mr_irq_free(0, &irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete IRQ */
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, enable_disable) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ */
    ret = mr_irq_request(0, test_irq_handler, &irq, MR_IRQ_LEVEL_HIGH);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Reset test state */
    test_irq_reset();
    ret = mr_irq_disable(0);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(last_irq, 0);

    test_irq_reset();
    ret = mr_irq_enable(0);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(last_irq, 0);

    /* Free IRQ */
    ret = mr_irq_free(0, &irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete IRQ */
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, handle) {
    mr_irq_return_t result;
    mr_irq_t irq;
    mr_err_t ret;

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ */
    ret = mr_irq_request(0, test_irq_handler, &irq, MR_IRQ_EDGE_BOTH);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Reset test state */
    test_irq_reset();
    result = mr_irq_handle(0);
    MR_TEST_ASSERT_EQ_INT(result, MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(handle_count, 1);

    /* Free IRQ */
    ret = mr_irq_free(0, &irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete IRQ */
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

static mr_irq_return_t test_shared_handler1(mr_uint32_t irq, void *owner) {
    mr_irq_free(irq, owner);
    return MR_IRQ_NONE;
}

static mr_irq_return_t test_shared_handler2(mr_uint32_t irq, void *owner) {
    mr_irq_free(irq, owner);
    return MR_IRQ_HANDLED;
}

MR_TEST(irq, shared) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset test state */
    test_irq_reset();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ */
    ret = mr_irq_request(0, test_shared_handler1, test_shared_handler1,
                         MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_request(0, test_shared_handler2, test_shared_handler2,
                         MR_IRQ_SHARED | MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_NE_INT(ret, 0);
    ret = mr_irq_free(0, test_shared_handler1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    ret = mr_irq_request(0, test_shared_handler1, test_shared_handler2,
                         MR_IRQ_SHARED | MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_request(0, test_shared_handler2, test_shared_handler1,
                         MR_IRQ_SHARED | MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    mr_irq_handle(0);

    ret = mr_irq_request(0, test_shared_handler1, test_shared_handler1,
                         MR_IRQ_SHARED | MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_request(0, test_shared_handler2, test_shared_handler2,
                         MR_IRQ_SHARED | MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_request(0, test_shared_handler2, test_shared_handler2,
                         MR_IRQ_SHARED | MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_NE_INT(ret, 0);
    ret = mr_irq_free(0, test_shared_handler2);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    ret = mr_irq_request(0, test_shared_handler1, test_shared_handler1,
                         MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_NE_INT(ret, 0);
    ret = mr_irq_request(0, test_shared_handler2, test_shared_handler2,
                         MR_IRQ_SHARED | MR_IRQ_EDGE_FALLING);
    MR_TEST_ASSERT_NE_INT(ret, 0);

    /* Free IRQ */
    ret = mr_irq_free(0, test_shared_handler1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete IRQ */
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, error_cases) {
    mr_irq_t irq1;
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset test state */
    test_irq_reset();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_init(&irq1, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_NE_INT(ret, 0);
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    ret = mr_irq_init(&irq, 1, 2, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_init(&irq1, 0, 2, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_NE_INT(ret, 0);
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_request(0, test_irq_handler, &irq, MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_free(0, &irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_free(0, &irq);
    MR_TEST_ASSERT_NE_INT(ret, 0);
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, unregistered_operations) {
    static int owner;

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(7, &owner), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_irq_enable(7), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_irq_disable(7), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_irq_priority_set(7, 3), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_irq_type(7), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_irq_priority(7), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(7), MR_IRQ_NONE);
}

MR_TEST(irq, depth_saturation_without_action) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Init IRQ */
    ret = mr_irq_init(&irq, 9, 9, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Reset test state */
    test_irq_reset();
    MR_TEST_ASSERT_EQ_INT(mr_irq_enable(9), 0);
    MR_TEST_ASSERT_EQ_INT(enable_count, 1);
    MR_TEST_ASSERT_EQ_INT(unmask_count, 1);
    MR_TEST_ASSERT_EQ_INT(mr_irq_enable(9), 0);
    MR_TEST_ASSERT_EQ_INT(enable_count, 1);
    MR_TEST_ASSERT_EQ_INT(unmask_count, 1);

    /* Disable IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_disable(9), 0);
    MR_TEST_ASSERT_EQ_INT(disable_count, 1);
    MR_TEST_ASSERT_EQ_INT(mask_count, 1);
    MR_TEST_ASSERT_EQ_INT(mr_irq_disable(9), 0);
    MR_TEST_ASSERT_EQ_INT(disable_count, 1);
    MR_TEST_ASSERT_EQ_INT(mask_count, 1);

    /* Delete IRQ */
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, get_put) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Init IRQ */
    test_irq_reset();
    ret = mr_irq_init(&irq, 8, 8, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_NE_PTR(mr_irq_get(&irq), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_irq_put(&irq), MR_FALSE);
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

#if defined(MR_USE_IRQ_DEFER)
#if defined(MR_USE_IRQ_DEFER_HOOK)
static int irq_hook_status = 0;

static void test_irq_defer_hook_reset(void) {
    irq_hook_status = 0;
}

static void irq_hook_suspend(void *param) {
    MR_IGNORE(param);
    irq_hook_status = 0;
}

static void irq_hook_wakeup(void *param) {
    MR_IGNORE(param);
    irq_hook_status = 1;
}

static const mr_irq_defer_hook_t mock_irq_hook
    = {.suspend = irq_hook_suspend, .wakeup = irq_hook_wakeup};
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */

static void test_irq_defer_use_manual_hook(void) {
#if defined(MR_USE_IRQ_DEFER_HOOK)
    /* These tests drain the queue themselves. The platform hook can block. */
    static const mr_irq_defer_hook_t manual_hook = {0};

    mr_irq_defer_hook_set(&manual_hook);
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */
}

static int defer_handle_count = 0;

static mr_irq_return_t test_defer_handler(mr_uint32_t irq, void *owner) {
    MR_IGNORE(irq);
    MR_IGNORE(owner);
    return MR_IRQ_DEFERRED;
}

static mr_irq_return_t test_defer_complete_handler(mr_uint32_t irq,
                                                   void *owner) {
    MR_IGNORE(irq);
    MR_IGNORE(owner);
    return MR_IRQ_DEFERRED;
}

static mr_irq_return_t test_defer_complete_entry(mr_uint32_t irq, void *owner) {
    MR_IGNORE(irq);
    MR_IGNORE(owner);
    defer_handle_count++;
    return MR_IRQ_HANDLED;
}

static void test_irq_defer_reset(void) {
    test_irq_reset();
    defer_handle_count = 0;
#if defined(MR_USE_IRQ_DEFER_HOOK)
    test_irq_defer_hook_reset();
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */
}

MR_TEST(irq, defer_request) {
    mr_irq_t irq;
    mr_err_t ret;

#if defined(MR_USE_IRQ_DEFER_HOOK)
    /* Set IRQ defer hook */
    mr_irq_defer_hook_set(&mock_irq_hook);
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */
    test_irq_defer_reset();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ defer */
    ret = mr_irq_defer_request(0, test_defer_handler, &irq, MR_IRQ_EDGE_RISING,
                               test_irq_handler);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

#if defined(MR_USE_IRQ_DEFER_HOOK)
    test_irq_defer_hook_reset();
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */
    mr_irq_handle(0);
#if defined(MR_USE_IRQ_DEFER_HOOK)
    /* Check defer request */
    MR_TEST_ASSERT_EQ_INT(irq_hook_status, 1);
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */
    mr_irq_defer_execute();
#if defined(MR_USE_IRQ_DEFER_HOOK)
    /* Check defer request */
    MR_TEST_ASSERT_EQ_INT(irq_hook_status, 0);
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */
    MR_TEST_ASSERT_EQ_INT(handle_count, 1);

    /* Free IRQ */
    ret = mr_irq_free(0, &irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete IRQ */
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, defer_free_before_execute) {
    mr_irq_t irq;
    mr_err_t ret;

#if defined(MR_USE_IRQ_DEFER_HOOK)
    /* Set IRQ defer hook */
    mr_irq_defer_hook_set(&mock_irq_hook);
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */

    test_irq_defer_reset();
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ defer */
    ret = mr_irq_defer_request(0, test_defer_complete_handler, &irq,
                               MR_IRQ_EDGE_RISING, test_defer_complete_entry);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(0), MR_IRQ_DEFERRED);
    ret = mr_irq_free(0, &irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Execute IRQ defer */
    mr_irq_defer_execute();
    MR_TEST_ASSERT_EQ_INT(defer_handle_count, 0);
#if defined(MR_USE_IRQ_DEFER_HOOK)
    /* Check defer free before execute */
    MR_TEST_ASSERT_EQ_INT(irq_hook_status, 0);
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */

    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

MR_TEST(irq, defer_del_before_execute) {
    mr_irq_t irq;
    mr_err_t ret;

#if defined(MR_USE_IRQ_DEFER_HOOK)
    /* Set IRQ defer hook */
    mr_irq_defer_hook_set(&mock_irq_hook);
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */

    test_irq_defer_reset();
    ret = mr_irq_init(&irq, 0, 0, &mock_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ defer */
    ret = mr_irq_defer_request(0, test_defer_complete_handler, &irq,
                               MR_IRQ_EDGE_RISING, test_defer_complete_entry);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(0), MR_IRQ_DEFERRED);
    ret = mr_irq_del(&irq);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Execute IRQ defer */
    mr_irq_defer_execute();
    MR_TEST_ASSERT_EQ_INT(defer_handle_count, 0);
#if defined(MR_USE_IRQ_DEFER_HOOK)
    /* Check defer del before execute */
    MR_TEST_ASSERT_EQ_INT(irq_hook_status, 0);
#endif /* defined(MR_USE_IRQ_DEFER_HOOK) */
}

#endif /* defined(MR_USE_IRQ_DEFER) */

/* Helpers */
#define DEEP_IRQ_MAX_OWNERS             (4)

static void *deep_irq_owner(int id) {
    return (void *)((mr_intptr_t)(id + 1));
}

static int deep_irq_id(void *owner) {
    return (int)(mr_intptr_t)owner - 1;
}

static int deep_irq_enable_count = 0;
static int deep_irq_disable_count = 0;
static int deep_irq_mask_count = 0;
static int deep_irq_unmask_count = 0;
static mr_uint32_t deep_irq_last_number = 0;
static mr_uint8_t deep_irq_last_priority = 0;
static int deep_irq_last_type = -1;

static void deep_irq_reset_ops(void) {
    deep_irq_enable_count = 0;
    deep_irq_disable_count = 0;
    deep_irq_mask_count = 0;
    deep_irq_unmask_count = 0;
    deep_irq_last_number = 0;
    deep_irq_last_priority = 0;
    deep_irq_last_type = -1;
}

static void deep_irq_op_priority_set(mr_uint32_t irq, mr_uint8_t priority,
                                     void *priv) {
    MR_IGNORE(priv);
    deep_irq_last_number = irq;
    deep_irq_last_priority = priority;
}

static void deep_irq_op_type_set(mr_uint32_t irq, mr_uint8_t type, void *priv) {
    MR_IGNORE(priv);
    deep_irq_last_number = irq;
    deep_irq_last_type = (int)type;
}

static void deep_irq_op_enable(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);
    deep_irq_enable_count++;
}

static void deep_irq_op_disable(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);
    deep_irq_disable_count++;
}

static void deep_irq_op_mask(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);
    deep_irq_mask_count++;
}

static void deep_irq_op_unmask(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);
    deep_irq_unmask_count++;
}

static const mr_irq_ops_t deep_irq_ops = {
    .priority_set = deep_irq_op_priority_set,
    .type_set = deep_irq_op_type_set,
    .enable = deep_irq_op_enable,
    .unmask = deep_irq_op_unmask,
    .disable = deep_irq_op_disable,
    .mask = deep_irq_op_mask,
};

/* Shared handler bookkeeping */
static int deep_irq_handler_count[DEEP_IRQ_MAX_OWNERS];
static int deep_irq_handler_order[8];
static int deep_irq_handler_order_n = 0;

static void deep_irq_reset_handlers(void) {
    int i;

    for (i = 0; i < DEEP_IRQ_MAX_OWNERS; i++) {
        deep_irq_handler_count[i] = 0;
    }
    for (i = 0; i < 8; i++) {
        deep_irq_handler_order[i] = -1;
    }
    deep_irq_handler_order_n = 0;
}

static void deep_irq_handler_record(void *owner) {
    int id;

    id = deep_irq_id(owner);

    if ((id >= 0) && (id < DEEP_IRQ_MAX_OWNERS)) {
        deep_irq_handler_count[id]++;
    }
    if (deep_irq_handler_order_n < 8) {
        deep_irq_handler_order[deep_irq_handler_order_n++] = id;
    }
}

static mr_irq_return_t deep_irq_handler_none(mr_uint32_t irq, void *owner) {
    MR_IGNORE(irq);
    deep_irq_handler_record(owner);
    return MR_IRQ_NONE;
}

static mr_irq_return_t deep_irq_handler_handled(mr_uint32_t irq, void *owner) {
    MR_IGNORE(irq);
    deep_irq_handler_record(owner);
    return MR_IRQ_HANDLED;
}

static int deep_irq_defer_count = 0;
static int deep_irq_defer_main_count = 0;
static int deep_irq_nested_depth = 0;
static int deep_irq_nested_ret = 0;
static int deep_irq_del_in_handler = 0;
static int deep_irq_del_in_handler_ret = 0;
static mr_irq_t *deep_irq_del_target = MR_NULL;

static void deep_irq_reset_special(void) {
    deep_irq_defer_count = 0;
    deep_irq_defer_main_count = 0;
    deep_irq_nested_depth = 0;
    deep_irq_nested_ret = 0;
    deep_irq_del_in_handler = 0;
    deep_irq_del_in_handler_ret = 0;
    deep_irq_del_target = MR_NULL;
}

#if defined(MR_USE_IRQ_DEFER)
static mr_irq_return_t deep_irq_handler_deferred(mr_uint32_t irq, void *owner) {
    MR_IGNORE(irq);
    MR_IGNORE(owner);
    deep_irq_defer_main_count++;
    return MR_IRQ_DEFERRED;
}

static mr_irq_return_t deep_irq_defer_entry(mr_uint32_t irq, void *owner) {
    MR_IGNORE(irq);
    MR_IGNORE(owner);
    deep_irq_defer_count++;
    return MR_IRQ_HANDLED;
}
#endif /* defined(MR_USE_IRQ_DEFER) */

static mr_irq_return_t deep_irq_handler_nested(mr_uint32_t irq, void *owner) {
    MR_IGNORE(owner);
    deep_irq_nested_depth++;
    if (deep_irq_nested_depth == 1) {
        deep_irq_nested_ret = (int)mr_irq_handle(irq);
    }
    return MR_IRQ_HANDLED;
}

static mr_irq_return_t deep_irq_handler_del(mr_uint32_t irq, void *owner) {
    MR_IGNORE(irq);
    MR_IGNORE(owner);
    deep_irq_del_in_handler++;
    deep_irq_del_in_handler_ret = (int)mr_irq_del(deep_irq_del_target);
    return MR_IRQ_HANDLED;
}

MR_TEST(irq, deep_boundary_numbers) {
    mr_irq_t irq15;
    mr_irq_t irq0;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();
    deep_irq_reset_handlers();

    /* Init IRQ */
    ret = mr_irq_init(&irq0, 0, 0, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_init(&irq15, 15, 15, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(0, deep_irq_handler_handled,
                                         deep_irq_owner(0), MR_IRQ_LEVEL_HIGH),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(15, deep_irq_handler_handled,
                                         deep_irq_owner(1), MR_IRQ_LEVEL_HIGH),
                          0);

    /* Handle IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(0), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(15), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_count[0], 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_count[1], 1);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(0, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(15, deep_irq_owner(1)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq0), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq15), 0);
}

MR_TEST(irq, deep_range_insert_rollback) {
    mr_irq_t irq_a;
    mr_irq_t irq_b;
    mr_irq_t irq_c;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();

    /* Init IRQ */
    ret = mr_irq_init(&irq_a, 5, 6, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Overlap inside the new range must fail */
    ret = mr_irq_init(&irq_b, 4, 8, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_NE_INT(ret, 0);

    /* Numbers below the conflict point must have been rolled back */
    ret = mr_irq_init(&irq_b, 4, 4, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Numbers owned by the first irq must still be occupied */
    ret = mr_irq_init(&irq_c, 5, 5, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_NE_INT(ret, 0);
    ret = mr_irq_init(&irq_c, 6, 6, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_NE_INT(ret, 0);

    /* Delete IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq_a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq_b), 0);
}

MR_TEST(irq, deep_double_request_and_busy) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 10, 10, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ */
    ret = mr_irq_request(10, deep_irq_handler_none, deep_irq_owner(0),
                         MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_request(10, deep_irq_handler_none, deep_irq_owner(0),
                         MR_IRQ_EDGE_RISING);
    /* The share flag check precedes the owner check so a non-shared line
       reports busy even for a duplicate owner */
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EBUSY);
    ret = mr_irq_request(10, deep_irq_handler_none, deep_irq_owner(1),
                         MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EBUSY);

    /* Request IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(10, deep_irq_owner(0)), 0);
    ret = mr_irq_request(10, deep_irq_handler_none, deep_irq_owner(1),
                         MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(10, deep_irq_owner(1)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}

MR_TEST(irq, deep_priority_default_and_persist) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 11, 11, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Set IRQ priority */
    MR_TEST_ASSERT_EQ_INT(mr_irq_priority_set(11, 5), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_priority(11), 5);

    /* The first request preserves the priority configured before request */
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(11, deep_irq_handler_none,
                                         deep_irq_owner(0),
                                         MR_IRQ_SHARED | MR_IRQ_LEVEL_HIGH),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_priority(11), 5);
    MR_TEST_ASSERT_EQ_INT(deep_irq_last_priority, 5);

    /* A custom priority survives a further shared request */
    MR_TEST_ASSERT_EQ_INT(mr_irq_priority_set(11, 7), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(11, deep_irq_handler_none,
                                         deep_irq_owner(1),
                                         MR_IRQ_SHARED | MR_IRQ_LEVEL_HIGH),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_priority(11), 7);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(11, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(11, deep_irq_owner(1)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}

MR_TEST(irq, deep_type_rearm_after_free) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 12, 12, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Request IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(12, deep_irq_handler_none,
                                         deep_irq_owner(0), MR_IRQ_EDGE_RISING),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_type(12), MR_IRQ_EDGE_RISING);
    MR_TEST_ASSERT_EQ_INT(deep_irq_last_type, MR_IRQ_EDGE_RISING);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(12, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(12, deep_irq_handler_none,
                                         deep_irq_owner(0), MR_IRQ_LEVEL_LOW),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_type(12), MR_IRQ_LEVEL_LOW);
    MR_TEST_ASSERT_EQ_INT(deep_irq_last_type, MR_IRQ_LEVEL_LOW);

    MR_TEST_ASSERT_EQ_INT(mr_irq_free(12, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}

MR_TEST(irq, deep_handle_shared_shortcut) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();
    deep_irq_reset_handlers();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 13, 13, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(13, deep_irq_handler_none,
                                         deep_irq_owner(0),
                                         MR_IRQ_SHARED | MR_IRQ_EDGE_RISING),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(13, deep_irq_handler_handled,
                                         deep_irq_owner(1),
                                         MR_IRQ_SHARED | MR_IRQ_EDGE_RISING),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(13, deep_irq_handler_none,
                                         deep_irq_owner(2),
                                         MR_IRQ_SHARED | MR_IRQ_EDGE_RISING),
                          0);

    /* Shared IRQ runs all actions even after one returns MR_IRQ_HANDLED */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(13), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order_n, 3);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order[1], 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order[2], 2);

    /* Free the shortcut owner so the remaining chain runs to the end */
    deep_irq_reset_handlers();
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(13, deep_irq_owner(1)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(13), MR_IRQ_NONE);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order_n, 2);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order[1], 2);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(13, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(13, deep_irq_owner(2)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}

MR_TEST(irq, deep_handle_mask_depth) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();
    deep_irq_reset_handlers();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 14, 14, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(14, deep_irq_handler_handled,
                                         deep_irq_owner(0), MR_IRQ_LEVEL_HIGH),
                          0);

    /* Reset IRQ */
    deep_irq_reset_ops();
    MR_TEST_ASSERT_EQ_INT(mr_irq_disable(14), 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_disable_count, 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_mask_count, 1);

    /* The software handle still runs the action but never unmasks */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(14), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_count[0], 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_mask_count, 2);
    MR_TEST_ASSERT_EQ_INT(deep_irq_unmask_count, 0);

    /* Enable IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_enable(14), 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_unmask_count, 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_enable_count, 1);

    /* An enabled line is masked and unmasked around the handle */
    deep_irq_reset_ops();
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(14), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_mask_count, 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_unmask_count, 1);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(14, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}

#if defined(MR_USE_IRQ_DEFER)
MR_TEST(irq, deep_defer_edge_coalesce) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Defer IRQ use manual hook */
    test_irq_defer_use_manual_hook();
    deep_irq_reset_ops();
    deep_irq_reset_special();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 9, 9, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_defer_request(9, deep_irq_handler_deferred, deep_irq_owner(0),
                               MR_IRQ_EDGE_RISING, deep_irq_defer_entry);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Handle IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(9), MR_IRQ_DEFERRED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_defer_main_count, 1);

    /* A second edge while the defer work is queued is not requeued */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(9), MR_IRQ_DEFERRED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_defer_main_count, 2);

    /* Execute IRQ defer */
    mr_irq_defer_execute();
    MR_TEST_ASSERT_EQ_INT(deep_irq_defer_count, 1);
    mr_irq_defer_execute();
    MR_TEST_ASSERT_EQ_INT(deep_irq_defer_count, 1);

    /* After the defer work drained the queue the line rearms again */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(9), MR_IRQ_DEFERRED);
    mr_irq_defer_execute();
    MR_TEST_ASSERT_EQ_INT(deep_irq_defer_count, 2);
    MR_TEST_ASSERT_EQ_INT(deep_irq_defer_main_count, 3);

    /* Execute IRQ defer */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(9, deep_irq_owner(0)), 0);
    mr_irq_defer_execute();
    MR_TEST_ASSERT_EQ_INT(deep_irq_defer_count, 2);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}

MR_TEST(irq, deep_deferred_without_defer_entry) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Defer IRQ use manual hook */
    test_irq_defer_use_manual_hook();
    deep_irq_reset_ops();
    deep_irq_reset_special();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 8, 8, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(8, deep_irq_handler_deferred,
                                         deep_irq_owner(0), MR_IRQ_EDGE_RISING),
                          0);

    /* Execute IRQ defer */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(8), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_defer_main_count, 1);
    mr_irq_defer_execute();
    MR_TEST_ASSERT_EQ_INT(deep_irq_defer_count, 0);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(8, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}
#endif /* defined(MR_USE_IRQ_DEFER) */

MR_TEST(irq, deep_nested_handle_same_line) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();
    deep_irq_reset_special();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 7, 7, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(7, deep_irq_handler_nested,
                                         deep_irq_owner(0), MR_IRQ_LEVEL_HIGH),
                          0);

    /* Reset IRQ */
    deep_irq_reset_ops();
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(7), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_nested_depth, 2);
    MR_TEST_ASSERT_EQ_INT(deep_irq_nested_ret, MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_mask_count, 2);
    MR_TEST_ASSERT_EQ_INT(deep_irq_unmask_count, 2);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(7, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}

MR_TEST(irq, deep_del_from_own_handler) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();
    deep_irq_reset_special();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 6, 6, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    deep_irq_del_target = &irq;
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(6, deep_irq_handler_del,
                                         deep_irq_owner(0), MR_IRQ_LEVEL_HIGH),
                          0);

    /* Reset IRQ */
    deep_irq_reset_ops();
    MR_TEST_EXPECT_EQ_INT(mr_irq_handle(6), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_del_in_handler, 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_del_in_handler_ret, 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_disable_count, 1);
    /* The handle entry masks the line and the del path masks it again */
    MR_TEST_ASSERT_EQ_INT(deep_irq_mask_count, 2);

    /* The line is gone, software handles report none */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(6), MR_IRQ_NONE);
    MR_TEST_ASSERT_EQ_INT(mr_irq_enable(6), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(6, deep_irq_owner(0)), -MR_ENOENT);
}

MR_TEST(irq, deep_free_middle_shared_depth) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();
    deep_irq_reset_handlers();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 3, 3, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(3, deep_irq_handler_none,
                                         deep_irq_owner(0),
                                         MR_IRQ_SHARED | MR_IRQ_LEVEL_HIGH),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(3, deep_irq_handler_none,
                                         deep_irq_owner(1),
                                         MR_IRQ_SHARED | MR_IRQ_LEVEL_HIGH),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(3, deep_irq_handler_none,
                                         deep_irq_owner(2),
                                         MR_IRQ_SHARED | MR_IRQ_LEVEL_HIGH),
                          0);

    /* No disable happens while valid owners remain */
    MR_TEST_ASSERT_EQ_INT(deep_irq_disable_count, 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(3, deep_irq_owner(1)), 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_disable_count, 0);

    /* Handle IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(3), MR_IRQ_NONE);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order_n, 2);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order[0], 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order[1], 2);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(3, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_disable_count, 0);

    /* The last free disables and masks the line, the earlier handle call
       also masked once */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(3, deep_irq_owner(2)), 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_disable_count, 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_mask_count, 2);

    /* Reset IRQ handlers */
    deep_irq_reset_handlers();
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(3), MR_IRQ_NONE);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_order_n, 0);

    /* Delete IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}

MR_TEST(irq, deep_enable_disable_without_action) {
    mr_irq_t irq;
    mr_err_t ret;

    /* Reset IRQ */
    deep_irq_reset_ops();
    deep_irq_reset_handlers();

    /* Init IRQ */
    ret = mr_irq_init(&irq, 2, 2, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Enable on a registered line with no action moves depth 1 to 0 */
    deep_irq_reset_ops();
    MR_TEST_ASSERT_EQ_INT(mr_irq_enable(2), 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_enable_count, 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_unmask_count, 1);

    /* Disable IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_disable(2), 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_disable_count, 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_mask_count, 1);

    /* A request on a disabled line enables it again */
    deep_irq_reset_ops();
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(2, deep_irq_handler_handled,
                                         deep_irq_owner(0), MR_IRQ_LEVEL_HIGH),
                          0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_enable_count, 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_unmask_count, 1);

    /* Handle IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(2), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_count[0], 1);
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(2, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(deep_irq_disable_count, 1);
    /* The earlier handle call masked the line once as well */
    MR_TEST_ASSERT_EQ_INT(deep_irq_mask_count, 2);

    /* Delete IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(&irq), 0);
}

MR_TEST(irq, deep_dynamic_range_upper_boundary) {
    mr_irq_t *irq;

    /* Reset IRQ */
    deep_irq_reset_ops();
    deep_irq_reset_handlers();

    /* Create IRQ */
    irq = mr_irq_create(14, 15, &deep_irq_ops, MR_NULL);
    MR_TEST_ASSERT_NE_PTR(irq, MR_NULL);

    /* Request IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(14, deep_irq_handler_handled,
                                         deep_irq_owner(0), MR_IRQ_EDGE_RISING),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_request(15, deep_irq_handler_handled,
                                         deep_irq_owner(1),
                                         MR_IRQ_EDGE_FALLING),
                          0);

    /* Handle IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(14), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(mr_irq_handle(15), MR_IRQ_HANDLED);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_count[0], 1);
    MR_TEST_ASSERT_EQ_INT(deep_irq_handler_count[1], 1);

    /* Free IRQ */
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(14, deep_irq_owner(0)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_free(15, deep_irq_owner(1)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_irq_del(irq), 0);
}

#if defined(MR_USE_TEST_PTHREAD)
#if defined(MR_USE_IRQ_DEFER)
/* Multi-thread test thread count definition */
#define MT_SCHED_THREADS                (3)

/* Multi-thread test per thread iteration count definition */
#define MT_SCHED_ITERS                  (100)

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

/* Irq owner identity objects */
static int mt_irq_owner1;
static int mt_irq_owner2;

/* Multi-thread irq context type */
typedef struct mt_irq_ctx {
    mr_irq_t irq;
    mr_atomic_t main_count;
    mr_atomic_t main2_count;
    mr_atomic_t fires;
    mr_atomic_t fires2;
    mr_atomic_t handles_done;
} mt_irq_ctx_t;

/* Active context pointer(set once per case before the threads start) */
static mt_irq_ctx_t *mt_irq_active = MR_NULL;

static void mt_irq_op_priority_set(mr_uint32_t irq, mr_uint8_t priority,
                                   void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priority);
    MR_IGNORE(priv);
}

static void mt_irq_op_type_set(mr_uint32_t irq, mr_uint8_t type, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(type);
    MR_IGNORE(priv);
}

static void mt_irq_op_enable(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);
}

static void mt_irq_op_unmask(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);
}

static void mt_irq_op_disable(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);
}

static void mt_irq_op_mask(mr_uint32_t irq, void *priv) {
    MR_IGNORE(irq);
    MR_IGNORE(priv);
}

/* Irq controller no-op operations */
static const mr_irq_ops_t mt_irq_ops = {
    .priority_set = mt_irq_op_priority_set,
    .type_set = mt_irq_op_type_set,
    .enable = mt_irq_op_enable,
    .unmask = mt_irq_op_unmask,
    .disable = mt_irq_op_disable,
    .mask = mt_irq_op_mask,
};

static mr_irq_return_t mt_irq_top_deferred(mr_uint32_t irq, void *owner) {
    mt_irq_ctx_t *ctx;

    ctx = mt_irq_active;

    MR_IGNORE(irq);
    MR_IGNORE(owner);
    mr_atomic_fetch_add(&ctx->main_count, 1);
    return MR_IRQ_DEFERRED;
}

static mr_irq_return_t mt_irq_top_none(mr_uint32_t irq, void *owner) {
    mt_irq_ctx_t *ctx;

    ctx = mt_irq_active;

    MR_IGNORE(irq);
    MR_IGNORE(owner);
    mr_atomic_fetch_add(&ctx->main_count, 1);
    return MR_IRQ_NONE;
}

static mr_irq_return_t mt_irq_defer_entry1(mr_uint32_t irq, void *owner) {
    mt_irq_ctx_t *ctx;

    ctx = mt_irq_active;

    MR_IGNORE(irq);
    MR_IGNORE(owner);
    mr_atomic_fetch_add(&ctx->fires, 1);
    return MR_IRQ_HANDLED;
}

/* Handler thread: hammers the line with software handles */
typedef struct mt_irq_arg {
    mt_irq_ctx_t *ctx;
    int count;
    mr_uint32_t line;
    int helpers;
} mt_irq_arg_t;

static void *mt_irq_handler(void *argument) {
    mt_irq_arg_t *arg;
    int i;

    arg = argument;

    for (i = 0; i < arg->count; i++) {
        mr_irq_handle(arg->line);
        mt_sched_point(i);
    }
    mr_atomic_fetch_add(&arg->ctx->handles_done, 1);
    return MR_NULL;
}

static void *mt_irq_executor(void *argument) {
    mt_irq_arg_t *arg;
    int spins;

    arg = argument;

    /* The main thread drains the final batch after joining all producers. */
    for (spins = 0; spins < MT_SCHED_SPIN_LIMIT
                    && mr_atomic_load(&arg->ctx->handles_done) < arg->helpers;
         spins++) {
        mr_irq_defer_execute();
        mt_sched_point(spins);
    }
    return MR_NULL;
}

MR_TEST(irq, mt_defer_edge_coalesce_concurrent) {
    mt_irq_arg_t args[MT_SCHED_THREADS + 1];
    mt_sched_thread_t threads[MT_SCHED_THREADS + 1] = {0};
    unsigned int fires_before;
    mt_irq_ctx_t ctx;
    int ret;
    int i;

    /* Defer IRQ use manual hook */
    test_irq_defer_use_manual_hook();
    mr_memset(&ctx, 0, sizeof(ctx));
    mt_irq_active = &ctx;
    ret = mr_irq_init(&ctx.irq, 12, 12, &mt_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_defer_request(12, mt_irq_top_deferred, &mt_irq_owner1,
                               MR_IRQ_EDGE_RISING, mt_irq_defer_entry1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Start worker threads */
    for (i = 0; i < MT_SCHED_THREADS; i++) {
        args[i].ctx = &ctx;
        args[i].count = MT_SCHED_ITERS;
        args[i].line = 12;
        args[i].helpers = MT_SCHED_THREADS;
        threads[i].started = 0;
        threads[i].id = i;
        ret = pthread_create(&threads[i].handle, MR_NULL, mt_irq_handler,
                             &args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        threads[i].started = 1;
    }
    args[MT_SCHED_THREADS].ctx = &ctx;
    args[MT_SCHED_THREADS].count = 0;
    args[MT_SCHED_THREADS].line = 12;
    args[MT_SCHED_THREADS].helpers = MT_SCHED_THREADS;
    threads[MT_SCHED_THREADS].started = 0;
    threads[MT_SCHED_THREADS].id = -1;
    ret = pthread_create(&threads[MT_SCHED_THREADS].handle, MR_NULL,
                         mt_irq_executor, &args[MT_SCHED_THREADS]);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        threads[MT_SCHED_THREADS].started = 1;
    }
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, MT_SCHED_THREADS), 0);
    MR_TEST_EXPECT_EQ_INT(
        mt_sched_join(&threads[MT_SCHED_THREADS],
                      threads[MT_SCHED_THREADS].started ? 1 : 0),
        0);

    /* Flush anything still queued in the defer workqueue */
    mr_irq_defer_execute();

    /* Every handle ran the top handler once, defer fires never exceed
     * the handle count */
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.main_count),
                           (mr_uint32_t)(MT_SCHED_THREADS * MT_SCHED_ITERS));
    MR_TEST_EXPECT_GE_UINT((mr_uint32_t)mr_atomic_load(&ctx.fires), 1);
    MR_TEST_EXPECT_LE_UINT((mr_uint32_t)mr_atomic_load(&ctx.fires),
                           (mr_uint32_t)(MT_SCHED_THREADS * MT_SCHED_ITERS));

    /* The line must rearm after the queue drained */
    fires_before = (unsigned int)mr_atomic_load(&ctx.fires);
    ret = (int)mr_irq_handle(12);
    MR_TEST_EXPECT_EQ_INT(ret, MR_IRQ_DEFERRED);
    mr_irq_defer_execute();
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.fires),
                           fires_before + 1);

    /* Execute IRQ defer */
    MR_TEST_EXPECT_EQ_INT(mr_irq_free(12, &mt_irq_owner1), 0);
    mr_irq_defer_execute();
    MR_TEST_EXPECT_EQ_INT(mr_irq_del(&ctx.irq), 0);
    mt_irq_active = MR_NULL;
}

static mr_irq_return_t mt_irq_top_deferred2(mr_uint32_t irq, void *owner) {
    mt_irq_ctx_t *ctx;

    ctx = mt_irq_active;

    MR_IGNORE(irq);
    MR_IGNORE(owner);
    mr_atomic_fetch_add(&ctx->main2_count, 1);
    return MR_IRQ_DEFERRED;
}

static mr_irq_return_t mt_irq_defer_entry_none(mr_uint32_t irq, void *owner) {
    mt_irq_ctx_t *ctx;

    ctx = mt_irq_active;

    MR_IGNORE(irq);
    MR_IGNORE(owner);
    mr_atomic_fetch_add(&ctx->fires2, 1);
    return MR_IRQ_HANDLED;
}

MR_TEST(irq, mt_shared_line_deferred_actions) {
    mt_irq_arg_t args[MT_SCHED_THREADS + 1];
    mt_sched_thread_t threads[MT_SCHED_THREADS + 1] = {0};
    mt_irq_ctx_t ctx;
    int ret;
    int i;

    /* Defer IRQ use manual hook */
    test_irq_defer_use_manual_hook();
    mr_memset(&ctx, 0, sizeof(ctx));
    mt_irq_active = &ctx;
    ret = mr_irq_init(&ctx.irq, 13, 13, &mt_irq_ops, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_defer_request(13, mt_irq_top_none, &mt_irq_owner1,
                               MR_IRQ_SHARED | MR_IRQ_LEVEL_HIGH,
                               mt_irq_defer_entry_none);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_irq_defer_request(13, mt_irq_top_deferred2, &mt_irq_owner2,
                               MR_IRQ_SHARED | MR_IRQ_LEVEL_HIGH,
                               mt_irq_defer_entry1);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Start worker threads */
    for (i = 0; i < MT_SCHED_THREADS; i++) {
        args[i].ctx = &ctx;
        args[i].count = MT_SCHED_ITERS;
        args[i].line = 13;
        args[i].helpers = MT_SCHED_THREADS;
        threads[i].started = 0;
        threads[i].id = i;
        ret = pthread_create(&threads[i].handle, MR_NULL, mt_irq_handler,
                             &args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        threads[i].started = 1;
    }
    args[MT_SCHED_THREADS].ctx = &ctx;
    args[MT_SCHED_THREADS].count = 0;
    args[MT_SCHED_THREADS].line = 13;
    args[MT_SCHED_THREADS].helpers = MT_SCHED_THREADS;
    threads[MT_SCHED_THREADS].started = 0;
    threads[MT_SCHED_THREADS].id = -1;
    ret = pthread_create(&threads[MT_SCHED_THREADS].handle, MR_NULL,
                         mt_irq_executor, &args[MT_SCHED_THREADS]);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        threads[MT_SCHED_THREADS].started = 1;
    }
    MR_TEST_EXPECT_EQ_INT(mt_sched_join(threads, MT_SCHED_THREADS), 0);
    MR_TEST_EXPECT_EQ_INT(
        mt_sched_join(&threads[MT_SCHED_THREADS],
                      threads[MT_SCHED_THREADS].started ? 1 : 0),
        0);

    /* Execute IRQ defer */
    mr_irq_defer_execute();

    /* The chain runs both top handlers once per handle, the first action
     * returns none so only the second action is ever deferred */
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.main_count),
                           (mr_uint32_t)(MT_SCHED_THREADS * MT_SCHED_ITERS));
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.main2_count),
                           (mr_uint32_t)(MT_SCHED_THREADS * MT_SCHED_ITERS));
    MR_TEST_EXPECT_EQ_UINT((mr_uint32_t)mr_atomic_load(&ctx.fires2), 0);
    MR_TEST_EXPECT_GE_UINT((mr_uint32_t)mr_atomic_load(&ctx.fires), 1);
    MR_TEST_EXPECT_LE_UINT((mr_uint32_t)mr_atomic_load(&ctx.fires),
                           (mr_uint32_t)(MT_SCHED_THREADS * MT_SCHED_ITERS));

    /* Execute IRQ defer */
    MR_TEST_EXPECT_EQ_INT(mr_irq_free(13, &mt_irq_owner1), 0);
    MR_TEST_EXPECT_EQ_INT(mr_irq_free(13, &mt_irq_owner2), 0);
    mr_irq_defer_execute();
    MR_TEST_EXPECT_EQ_INT(mr_irq_del(&ctx.irq), 0);
    mt_irq_active = MR_NULL;
}
#endif /* defined(MR_USE_IRQ_DEFER) */
#endif /* defined(MR_USE_TEST_PTHREAD) */
#endif /* defined(MR_USE_IRQ) */
#endif /* defined(MR_USE_TEST) */
