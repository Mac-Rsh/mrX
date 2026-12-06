/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_MODULE_XHEALTH)
#include <mrX/libc/mr_string.h>
#include <mrX/modules/xhealth/mr_xhealth.h>

typedef struct test_health_env {
    mr_tick_t tick;
    mr_xhealth_node_t *feed_during_tick;
    mr_err_t feed_ret;
    mr_uint32_t wdt_feeds;
    mr_uint32_t fatal_calls;
    const mr_xhealth_node_t *last_culprit;
    mr_uint32_t node_changes;
    mr_uint32_t sys_changes;
    mr_xhealth_state_t last_old;
    mr_xhealth_state_t last_new;
} test_health_env_t;

typedef struct test_node_ctx {
    mr_xhealth_state_t check_state;
    mr_uint32_t check_calls;
    mr_err_t recover_ret;
    mr_uint32_t recover_calls;
    mr_bool_t clear_on_recover;
    mr_err_t report_on_recover;
    mr_err_t report_ret;
} test_node_ctx_t;

typedef struct test_iter_ctx {
    mr_uint32_t count;
    mr_uint32_t stop_at;
} test_iter_ctx_t;

static mr_tick_t test_get_tick(void *priv) {
    mr_xhealth_node_t *node;
    test_health_env_t *env;
    mr_tick_t tick;

    /* Get poll timestamp */
    env = (test_health_env_t *)priv;
    node = env->feed_during_tick;
    tick = env->tick;

    /* Feed after poll timestamp */
    if (node != MR_NULL) {
        env->feed_during_tick = MR_NULL;
        env->tick++;
        env->feed_ret = mr_xhealth_feed(node);
    }
    return tick;
}

static void test_wdt_feed(void *priv) {
    test_health_env_t *env;

    env = (test_health_env_t *)priv;

    env->wdt_feeds++;
}

static void test_on_fatal(void *priv, const mr_xhealth_node_t *culprit) {
    test_health_env_t *env;

    env = (test_health_env_t *)priv;

    env->fatal_calls++;
    env->last_culprit = culprit;
}

static void test_on_state_change(void *priv, const mr_xhealth_node_t *node,
                                 mr_xhealth_state_t old_state,
                                 mr_xhealth_state_t new_state) {
    test_health_env_t *env;

    env = (test_health_env_t *)priv;

    if (node == MR_NULL) {
        env->sys_changes++;
    } else {
        env->node_changes++;
    }
    env->last_old = old_state;
    env->last_new = new_state;
}

static const mr_xhealth_ops_t test_ops = {
    .get_tick = test_get_tick,
    .wdt_feed = test_wdt_feed,
    .on_fatal = test_on_fatal,
    .on_state_change = test_on_state_change,
};

static mr_xhealth_state_t test_node_check(mr_xhealth_node_t *node, void *priv) {
    test_node_ctx_t *ctx;

    ctx = (test_node_ctx_t *)priv;

    MR_IGNORE(node);
    ctx->check_calls++;
    return ctx->check_state;
}

static mr_err_t test_node_recover(mr_xhealth_node_t *node, void *priv) {
    test_node_ctx_t *ctx;

    ctx = (test_node_ctx_t *)priv;

    ctx->recover_calls++;
    if (ctx->clear_on_recover) {
        ctx->report_ret = mr_xhealth_report(node, 0);
    }
    if (ctx->report_on_recover != 0) {
        ctx->report_ret = mr_xhealth_report(node, ctx->report_on_recover);
    }
    return ctx->recover_ret;
}

static const mr_xhealth_node_ops_t test_node_ops = {
    .check = test_node_check,
    .recover = test_node_recover,
};

MR_TEST(xhealth, lifecycle_and_validation) {
    mr_xhealth_node_config_t config;
    mr_xhealth_node_t node;
    test_health_env_t env;
    mr_xhealth_t health;

    /* Init test data */
    mr_memset(&env, 0, sizeof(env));
    mr_memset(&config, 0, sizeof(config));
    config.name = "uart";

    /* Init and register */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_init(&health, &test_ops, &env), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&node, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &node), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &node), -MR_EEXIST);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(MR_XHEALTH_NODE_NAME(&node), "uart"), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_get_state(&health), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_state(&node), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_err(&node), 0);

    /* Check state names */
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(mr_xhealth_state_name(MR_XHEALTH_OK), "OK"),
                          0);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(mr_xhealth_state_name(MR_XHEALTH_WARN), "WARN"), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(mr_xhealth_state_name(MR_XHEALTH_ERROR), "ERROR"), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(mr_xhealth_state_name(MR_XHEALTH_FATAL), "FATAL"), 0);

    /* Check node detach */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_del(&health), 0);
    MR_TEST_ASSERT_EQ_PTR(node.owner, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_feed(&node), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&node), 0);
}

MR_TEST(xhealth, heartbeat_timeout_wraparound_and_enable) {
    mr_xhealth_node_config_t config;
    mr_xhealth_node_t node;
    test_health_env_t env;
    mr_xhealth_t health;

    /* Init test data */
    mr_memset(&env, 0, sizeof(env));

    /* Prepare tick wraparound */
    env.tick = MR_TICK_MAX - 50U;

    /* Init node config */
    mr_memset(&config, 0, sizeof(config));
    config.name = "rpc";
    config.timeout = 100U;

    /* Init XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_init(&health, &test_ops, &env), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&node, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &node), 0);

    /* Check pre-timeout state */
    env.tick += 99U;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_UINT(env.wdt_feeds, 1U);

    /* Check heartbeat timeout */
    env.tick += 1U;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_ERROR);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_state(&node), MR_XHEALTH_ERROR);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_err(&node), -MR_ETIMEDOUT);
    MR_TEST_ASSERT_EQ_UINT(MR_XHEALTH_NODE_FAULTS(&node),
                           MR_XHEALTH_FAULT_HEARTBEAT);

    /* Check watchdog feed */
    MR_TEST_ASSERT_EQ_UINT(env.wdt_feeds, 2U);

    /* Check heartbeat recovery */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_feed(&node), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_state(&node), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_err(&node), 0);
    MR_TEST_ASSERT_EQ_UINT(MR_XHEALTH_NODE_FAULTS(&node),
                           MR_XHEALTH_FAULT_NONE);

    /* Check monitor pause */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_enable(&node, MR_FALSE), 0);
    env.tick += 5000U;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_enable(&node, MR_TRUE), 0);

    /* Check monitor resume */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);

    /* Delete XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_del(&health), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&node), 0);
}

MR_TEST(xhealth, fault_debounce_and_recovery) {
    mr_xhealth_node_config_t config;
    mr_xhealth_node_t sensor;
    test_health_env_t env;
    test_node_ctx_t ctx;
    mr_xhealth_t health;

    /* Init test data */
    mr_memset(&env, 0, sizeof(env));
    mr_memset(&ctx, 0, sizeof(ctx));
    ctx.check_state = MR_XHEALTH_OK;
    ctx.recover_ret = -MR_EIO;

    /* Init node config */
    mr_memset(&config, 0, sizeof(config));
    config.name = "sensor";
    config.fail_threshold = 3U;
    config.max_recoveries = 2U;
    config.ops = &test_node_ops;
    config.priv = &ctx;

    /* Init XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_init(&health, &test_ops, &env), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&sensor, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &sensor), 0);

    /* Check fault debounce */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&sensor, -MR_EIO), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_WARN);
    MR_TEST_ASSERT_EQ_UINT(ctx.recover_calls, 0U);

    /* Report XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&sensor, -MR_EIO), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_WARN);
    MR_TEST_ASSERT_EQ_UINT(ctx.recover_calls, 0U);

    /* Check first recovery */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&sensor, -MR_EIO), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_ERROR);
    MR_TEST_ASSERT_EQ_UINT(ctx.recover_calls, 1U);
    MR_TEST_ASSERT_EQ_UINT(MR_XHEALTH_NODE_RECOVER_CNT(&sensor), 1U);

    /* Check recovery limit */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_ERROR);
    MR_TEST_ASSERT_EQ_UINT(ctx.recover_calls, 2U);

    /* Check recovery suppression */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_ERROR);
    MR_TEST_ASSERT_EQ_UINT(ctx.recover_calls, 2U);
    MR_TEST_ASSERT_EQ_UINT(env.fatal_calls, 0U);
    MR_TEST_ASSERT_EQ_UINT(env.wdt_feeds, 5U);

    /* Check fault clear */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&sensor, 0), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_UINT(MR_XHEALTH_NODE_FAIL_CNT(&sensor), 0U);
    MR_TEST_ASSERT_EQ_UINT(MR_XHEALTH_NODE_RECOVER_CNT(&sensor), 0U);

    /* Check successful recovery */
    ctx.recover_ret = 0;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&sensor, -MR_EBUSY), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&sensor, -MR_EBUSY), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&sensor, -MR_EBUSY), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_UINT(ctx.recover_calls, 3U);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_err(&sensor), 0);

    /* Delete XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_del(&health), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&sensor), 0);
}

MR_TEST(xhealth, critical_escalation_wdt_gating_and_active_check) {
    mr_xhealth_node_config_t comm_config, heap_config;
    mr_xhealth_node_t core_comm, heap_mon;
    test_node_ctx_t comm_ctx, heap_ctx;
    test_health_env_t env;
    mr_xhealth_t health;

    /* Init test data */
    mr_memset(&env, 0, sizeof(env));
    mr_memset(&comm_ctx, 0, sizeof(comm_ctx));
    mr_memset(&heap_ctx, 0, sizeof(heap_ctx));
    comm_ctx.check_state = MR_XHEALTH_OK;
    comm_ctx.recover_ret = -MR_EIO;
    heap_ctx.check_state = MR_XHEALTH_OK;

    /* Init node configs */
    mr_memset(&comm_config, 0, sizeof(comm_config));
    comm_config.name = "comm";
    comm_config.timeout = 500U;
    comm_config.max_recoveries = 1U;
    comm_config.flags = MR_XHEALTH_FLAG_CRITICAL;
    comm_config.ops = &test_node_ops;
    comm_config.priv = &comm_ctx;

    /* Init test data */
    mr_memset(&heap_config, 0, sizeof(heap_config));
    heap_config.name = "heap";
    heap_config.ops = &test_node_ops;
    heap_config.priv = &heap_ctx;

    /* Init XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_init(&health, &test_ops, &env), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&core_comm, &comm_config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &core_comm), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&heap_mon, &heap_config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &heap_mon), 0);

    /* Check active warning */
    heap_ctx.check_state = MR_XHEALTH_WARN;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_WARN);
    MR_TEST_ASSERT_EQ_UINT(env.wdt_feeds, 1U);
    MR_TEST_ASSERT_EQ_UINT(env.fatal_calls, 0U);

    /* Check critical escalation */
    env.tick += 500U;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_FATAL);
    MR_TEST_ASSERT_EQ_UINT(comm_ctx.recover_calls, 1U);

    /* Check watchdog gating */
    MR_TEST_ASSERT_EQ_UINT(env.wdt_feeds, 1U);
    MR_TEST_ASSERT_EQ_UINT(env.fatal_calls, 1U);
    MR_TEST_ASSERT_EQ_PTR(env.last_culprit, &core_comm);

    /* Check fatal edge trigger */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_FATAL);
    MR_TEST_ASSERT_EQ_UINT(env.wdt_feeds, 1U);
    MR_TEST_ASSERT_EQ_UINT(env.fatal_calls, 1U);

    /* Check direct fatal report */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_feed(&core_comm), 0);
    heap_ctx.check_state = MR_XHEALTH_OK;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_UINT(env.wdt_feeds, 2U);

    /* Report XHealth fatal */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report_fatal(&heap_mon, -MR_ENOMEM), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_FATAL);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_err(&heap_mon), -MR_ENOMEM);
    MR_TEST_ASSERT_EQ_UINT(env.fatal_calls, 2U);
    MR_TEST_ASSERT_EQ_PTR(env.last_culprit, &heap_mon);

    /* Delete XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_del(&health), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&core_comm), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&heap_mon), 0);
}

static int test_iter_cb(const mr_xhealth_node_t *node, void *param) {
    test_iter_ctx_t *ctx;

    ctx = (test_iter_ctx_t *)param;

    MR_IGNORE(node);
    ctx->count++;
    if ((ctx->stop_at > 0U) && (ctx->count >= ctx->stop_at)) {
        return 1;
    }
    return 0;
}

MR_TEST(xhealth, foreach_iteration) {
    mr_xhealth_node_config_t config;
    mr_xhealth_node_t n1, n2, n3;
    test_iter_ctx_t iter_ctx;
    mr_xhealth_t health;

    /* Init test data */
    mr_memset(&config, 0, sizeof(config));
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_init(&health, MR_NULL, MR_NULL), 0);

    /* Init XHealth node */
    config.name = "n1";
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&n1, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &n1), 0);
    config.name = "n2";
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&n2, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &n2), 0);
    config.name = "n3";
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&n3, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &n3), 0);

    /* Check full traversal */
    iter_ctx.count = 0U;
    iter_ctx.stop_at = 0U;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_foreach(&health, test_iter_cb, &iter_ctx),
                          0);
    MR_TEST_ASSERT_EQ_UINT(iter_ctx.count, 3U);

    /* Check early stop */
    iter_ctx.count = 0U;
    iter_ctx.stop_at = 2U;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_foreach(&health, test_iter_cb, &iter_ctx),
                          0);
    MR_TEST_ASSERT_EQ_UINT(iter_ctx.count, 2U);

    /* Check unregister traversal */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_unregister(&n2), 0);
    iter_ctx.count = 0U;
    iter_ctx.stop_at = 0U;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_foreach(&health, test_iter_cb, &iter_ctx),
                          0);
    MR_TEST_ASSERT_EQ_UINT(iter_ctx.count, 2U);

    /* Delete XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_del(&health), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&n1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&n2), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&n3), 0);
}

MR_TEST(xhealth, heartbeat_half_range_and_newer_feed) {
    mr_xhealth_node_config_t config;
    mr_xhealth_node_t node;
    test_health_env_t env;
    mr_xhealth_t health;

    config = (mr_xhealth_node_config_t)MR_XHEALTH_NODE_CONFIG_DEFAULT;

    /* Use the largest valid timeout */
    mr_memset(&env, 0, sizeof(env));
    config.timeout = MR_TICK_MAX / 2U;

    /* Init XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_init(&health, &test_ops, &env), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&node, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &node), 0);

    /* Poll XHealth */
    env.tick = config.timeout - 1U;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);
    env.tick++;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_ERROR);

    /* Check newer feed */
    env.feed_during_tick = &node;
    env.feed_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_INT(env.feed_ret, 0);
    MR_TEST_ASSERT_EQ_UINT(node.last_feed, env.tick);
    MR_TEST_ASSERT_EQ_UINT(MR_XHEALTH_NODE_FAULTS(&node),
                           MR_XHEALTH_FAULT_NONE);

    /* Delete XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_del(&health), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&node), 0);
}

MR_TEST(xhealth, recovery_concurrent_reports) {
    mr_xhealth_node_config_t config;
    mr_xhealth_node_t node;
    test_health_env_t env;
    test_node_ctx_t ctx;
    mr_xhealth_t health;

    config = (mr_xhealth_node_config_t)MR_XHEALTH_NODE_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&env, 0, sizeof(env));
    mr_memset(&ctx, 0, sizeof(ctx));
    config.fail_threshold = 2U;
    config.max_recoveries = 1U;
    config.ops = &test_node_ops;
    config.priv = &ctx;

    /* Init XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_init(&health, &test_ops, &env), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&node, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &node), 0);

    /* Report concurrent fault */
    ctx.report_on_recover = -MR_EBUSY;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&node, -MR_EIO), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&node, -MR_EIO), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_WARN);
    MR_TEST_ASSERT_EQ_INT(ctx.report_ret, 0);
    MR_TEST_ASSERT_EQ_UINT(MR_XHEALTH_NODE_FAIL_CNT(&node), 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_err(&node), -MR_EBUSY);
    MR_TEST_ASSERT_EQ_UINT(MR_XHEALTH_NODE_FAULTS(&node),
                           MR_XHEALTH_FAULT_REPORT);

    /* Clear concurrent reports */
    ctx.report_on_recover = 0;
    ctx.clear_on_recover = MR_TRUE;
    ctx.report_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_report(&node, -MR_EIO), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_poll(&health), MR_XHEALTH_OK);
    MR_TEST_ASSERT_EQ_INT(ctx.report_ret, 0);
    MR_TEST_ASSERT_EQ_UINT(ctx.recover_calls, 2U);
    MR_TEST_ASSERT_EQ_UINT(MR_XHEALTH_NODE_FAIL_CNT(&node), 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_get_err(&node), 0);

    /* Delete XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_del(&health), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&node), 0);
}

typedef struct test_nested_iter_ctx {
    mr_xhealth_t *health;
    mr_err_t ret;
    mr_uint32_t count;
    mr_uint32_t nested_count;
} test_nested_iter_ctx_t;

static int test_nested_iter_cb(const mr_xhealth_node_t *node, void *param) {
    test_nested_iter_ctx_t *ctx;
    test_iter_ctx_t nested;

    ctx = (test_nested_iter_ctx_t *)param;
    nested = (test_iter_ctx_t){0};

    MR_IGNORE(node);
    ctx->count++;
    ctx->ret = mr_xhealth_foreach(ctx->health, test_iter_cb, &nested);
    ctx->nested_count += nested.count;
    return 0;
}

MR_TEST(xhealth, foreach_reentry) {
    mr_xhealth_node_config_t config;
    test_nested_iter_ctx_t ctx;
    test_iter_ctx_t iter_ctx;
    mr_xhealth_node_t n1, n2;
    mr_xhealth_t health;

    /* Prepare test data */
    config = (mr_xhealth_node_config_t)MR_XHEALTH_NODE_CONFIG_DEFAULT;
    iter_ctx = (test_iter_ctx_t){0};

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    ctx.health = &health;
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_init(&health, MR_NULL, MR_NULL), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&n1, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_init(&n2, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &n1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_register(&health, &n2), 0);

    /* Check nested traversal */
    MR_TEST_ASSERT_EQ_INT(
        mr_xhealth_foreach(&health, test_nested_iter_cb, &ctx), 0);
    MR_TEST_ASSERT_EQ_INT(ctx.ret, -MR_EBUSY);
    MR_TEST_ASSERT_EQ_UINT(ctx.count, 2U);
    MR_TEST_ASSERT_EQ_UINT(ctx.nested_count, 0U);

    /* Check next traversal */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_foreach(&health, test_iter_cb, &iter_ctx),
                          0);
    MR_TEST_ASSERT_EQ_UINT(iter_ctx.count, 2U);

    /* Delete XHealth */
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_del(&health), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&n1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xhealth_node_del(&n2), 0);
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_MODULE_XHEALTH) */
