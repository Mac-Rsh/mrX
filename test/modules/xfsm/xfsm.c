/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_MODULE_XFSM)
#include <mrX/libc/mr_sprintf.h>
#include <mrX/libc/mr_string.h>
#include <mrX/modules/xfsm/mr_xfsm.h>

/* ==========================================================================
 * Common trace helper
 * ========================================================================== */

typedef struct test_trace {
    char buf[512];
    mr_size_t len;
    mr_bool_t choose_s12;
    mr_bool_t guard_allow;
    mr_bool_t swallow_child;
    mr_uint32_t internal_cnt;
    mr_uint32_t parent_handled_cnt;
    mr_uint32_t fallback_cnt;
    mr_err_t reenter_dispatch_ret;
    mr_err_t reenter_process_ret;
    mr_err_t reenter_stop_ret;
    mr_err_t reenter_post_ret;
    mr_bool_t busy_in_handler;
    mr_uintptr_t tx_order[8];
    mr_size_t tx_cnt;
    mr_size_t dropped_on_exit;
} test_trace_t;

static void trace_reset(test_trace_t *t) {
    t->buf[0] = '\0';
    t->len = 0U;
}

static void trace_append(test_trace_t *t, const char *tag, const char *name) {
    int n;

    if (t->len > 0U) {
        n = mr_snprintf(&t->buf[t->len], sizeof(t->buf) - t->len, ",%s:%s", tag,
                        name);
    } else {
        n = mr_snprintf(&t->buf[t->len], sizeof(t->buf) - t->len, "%s:%s", tag,
                        name);
    }
    if ((n > 0) && ((mr_size_t)n < (sizeof(t->buf) - t->len))) {
        t->len += (mr_size_t)n;
    }
}

/* ==========================================================================
 * 1. Deep 4-level hierarchy state machine (Scheme A: state IDs start at 1)
 * ========================================================================== */

enum deep_state {
    ST_ROOT = 1,
    ST_S0,
    ST_S1,
    ST_S11,
    ST_S12,
    ST_S2,
    ST_S21,
    ST_S3,
    ST_S31,
    ST_DEEP_MAX,
};

enum deep_sig {
    EVT_TO_S21 = MR_XFSM_SIG_USER,
    EVT_TO_S3,
    EVT_TO_S0,
    EVT_TO_S2_FROM_S0,
    EVT_SELF_LEAF,
    EVT_SELF_PARENT,
    EVT_SELF_ROOT,
    EVT_GUARDED,
    EVT_INTERNAL,
    EVT_INTERCEPT,
    EVT_FALLBACK,
    EVT_REENTER,
    EVT_POST_NEXT,
};

static void on_enter(mr_xfsm_t *fsm) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    trace_append(t, "E", mr_xfsm_state_name(fsm, mr_xfsm_state(fsm)));
}

static void on_exit(mr_xfsm_t *fsm) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    trace_append(t, "X", mr_xfsm_state_name(fsm, mr_xfsm_state(fsm)));
}

static mr_xfsm_state_id_t init_s0(mr_xfsm_t *fsm) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    trace_append(t, "I", "s0");
    return ST_S1;
}

static mr_xfsm_state_id_t init_s1(mr_xfsm_t *fsm) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    trace_append(t, "I", "s1");
    return t->choose_s12 ? ST_S12 : ST_S11;
}

static mr_bool_t guard_allow(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    MR_IGNORE(ev);
    return t->guard_allow;
}

static mr_bool_t guard_swallow(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    MR_IGNORE(ev);
    return t->swallow_child;
}

static void act_tran_mark(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    MR_IGNORE(ev);
    trace_append(t, "A", "tran");
}

static void act_internal(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    t->internal_cnt += (mr_uint32_t)ev->param;
}

static void act_parent_handled(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    MR_IGNORE(ev);
    t->parent_handled_cnt++;
}

static void act_reenter(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    MR_IGNORE(ev);
    t->busy_in_handler = mr_xfsm_is_busy(fsm);
    t->reenter_dispatch_ret = mr_xfsm_dispatch(fsm, EVT_INTERNAL, 1U);
    t->reenter_process_ret = mr_xfsm_process(fsm);
    t->reenter_stop_ret = mr_xfsm_stop(fsm);
    t->reenter_post_ret = mr_xfsm_post(fsm, EVT_INTERNAL, 1U);
}

static void act_post_next(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    MR_IGNORE(ev);
    t->reenter_post_ret = mr_xfsm_post(fsm, EVT_TO_S21, 0U);
}

static mr_xfsm_status_t fb_s11(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    if (ev->sig == EVT_FALLBACK) {
        t->fallback_cnt++;
        return mr_xfsm_tran(fsm, (mr_xfsm_state_id_t)ev->param);
    }
    return MR_XFSM_IGNORED;
}

static const mr_xfsm_state_t deep_states[ST_DEEP_MAX] = {
    [ST_ROOT] = {
        .name = "root",
        .initial = ST_S0,
        .enter = on_enter,
        .exit = on_exit,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(EVT_SELF_ROOT, MR_XFSM_GOTO(ST_ROOT)),
            MR_XFSM_ON(EVT_TO_S0,     MR_XFSM_GOTO(ST_S0)),
            MR_XFSM_ON(EVT_INTERCEPT, MR_XFSM_DO(act_parent_handled))
        ),
    },
    [ST_S0] = {
        .name = "s0",
        .parent = ST_ROOT,
        .enter = on_enter,
        .exit = on_exit,
        .init = init_s0,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(EVT_TO_S2_FROM_S0, MR_XFSM_GOTO(ST_S2)),
            MR_XFSM_ON(EVT_TO_S3,         MR_XFSM_GOTO(ST_S3)),
            MR_XFSM_ON(EVT_GUARDED,       MR_XFSM_DO(act_parent_handled))
        ),
    },
    [ST_S1] = {
        .name = "s1",
        .parent = ST_S0,
        .enter = on_enter,
        .exit = on_exit,
        .init = init_s1,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(EVT_SELF_PARENT, MR_XFSM_GOTO(ST_S1))
        ),
    },
    [ST_S11] = {
        .name = "s11",
        .parent = ST_S1,
        .enter = on_enter,
        .exit = on_exit,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(EVT_TO_S21,    MR_XFSM_DO_GOTO(act_tran_mark, ST_S21)),
            MR_XFSM_ON(EVT_SELF_LEAF, MR_XFSM_GOTO(ST_S11)),
            MR_XFSM_ON(EVT_INTERNAL,  MR_XFSM_DO(act_internal)),
            MR_XFSM_ON_IF(EVT_GUARDED,   guard_allow,   MR_XFSM_GOTO(ST_S21)),
            MR_XFSM_ON_IF(EVT_INTERCEPT, guard_swallow, MR_XFSM_SWALLOW),
            MR_XFSM_ON(EVT_REENTER,   MR_XFSM_DO(act_reenter)),
            MR_XFSM_ON(EVT_POST_NEXT, MR_XFSM_DO(act_post_next))
        ),
        .fallback = fb_s11,
    },
    [ST_S12] = {
        .name = "s12",
        .parent = ST_S1,
        .enter = on_enter,
        .exit = on_exit,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(EVT_TO_S0, MR_XFSM_GOTO(ST_S0))
        ),
    },
    [ST_S2] = {
        .name = "s2",
        .parent = ST_S0,
        .initial = ST_S21,
        .enter = on_enter,
        .exit = on_exit,
    },
    [ST_S21] = {
        .name = "s21",
        .parent = ST_S2,
        .enter = on_enter,
        .exit = on_exit,
    },
    [ST_S3] = {
        .name = "s3",
        .parent = ST_ROOT,
        .initial = ST_S31,
        .enter = on_enter,
        .exit = on_exit,
    },
    [ST_S31] = {
        .name = "s31",
        .parent = ST_S3,
        .enter = on_enter,
        .exit = on_exit,
    },
};

/* ==========================================================================
 * 2. Link management state machine (selective Defer / Recall / Drop)
 * ========================================================================== */

enum link_state {
    LINK_OFFLINE = 1,
    LINK_ONLINE,
    LINK_AUTH,
    LINK_READY,
    LINK_STATE_MAX,
};

enum link_sig {
    SIG_LINK_UP = MR_XFSM_SIG_USER,
    SIG_LINK_DOWN,
    SIG_AUTH_OK,
    SIG_AUTH_FAIL,
    SIG_SEND_REQ,
    SIG_OTA_REQ,
};

static void on_online_exit(mr_xfsm_t *fsm) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    /* Explicitly drop stale SEND_REQ on disconnect, keep OTA_REQ */
    t->dropped_on_exit = mr_xfsm_drop_defer(fsm, SIG_SEND_REQ);
}

static void on_link_ready(mr_xfsm_t *fsm) {
    /* Only recall SEND_REQ when entering READY; OTA_REQ stays deferred */
    mr_xfsm_recall(fsm, SIG_SEND_REQ);
}

static void act_send_packet(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    test_trace_t *t;

    t = (test_trace_t *)MR_XFSM_PRIV(fsm);

    if (t->tx_cnt < MR_ARRAY_SIZE(t->tx_order)) {
        t->tx_order[t->tx_cnt++] = ev->param;
    }
}

static const mr_xfsm_state_t link_states[LINK_STATE_MAX] = {
    [LINK_OFFLINE] = {
        .name = "offline",
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(SIG_LINK_UP, MR_XFSM_GOTO(LINK_ONLINE))
        ),
    },
    [LINK_ONLINE] = {
        .name = "online",
        .initial = LINK_AUTH,
        .exit = on_online_exit,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(SIG_LINK_DOWN, MR_XFSM_GOTO(LINK_OFFLINE))
        ),
    },
    [LINK_AUTH] = {
        .name = "auth",
        .parent = LINK_ONLINE,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(SIG_AUTH_OK,   MR_XFSM_GOTO(LINK_READY)),
            MR_XFSM_ON(SIG_AUTH_FAIL, MR_XFSM_GOTO(LINK_OFFLINE)),
            MR_XFSM_ON(SIG_SEND_REQ,  MR_XFSM_DEFER_RULE),
            MR_XFSM_ON(SIG_OTA_REQ,   MR_XFSM_DEFER_RULE)
        ),
    },
    [LINK_READY] = {
        .name = "ready",
        .parent = LINK_ONLINE,
        .enter = on_link_ready,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(SIG_SEND_REQ, MR_XFSM_DO(act_send_packet)),
            MR_XFSM_ON(SIG_OTA_REQ,  MR_XFSM_DEFER_RULE)
        ),
    },
};

/* ==========================================================================
 * Unit Tests
 * ========================================================================== */

MR_TEST(xfsm, lifecycle_and_validation) {
    mr_xfsm_config_t cfg;
    test_trace_t trace;
    mr_xfsm_t fsm;

    cfg = (mr_xfsm_config_t)MR_XFSM_CONFIG_DEFAULT;

    mr_memset(&trace, 0, sizeof(trace));

    /* Validate config error cases */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), -MR_EINVAL);

    /* Init XFSM */
    cfg.states = deep_states;
    cfg.state_count = 1U;
    cfg.initial = ST_S0;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), -MR_EINVAL);

    cfg.state_count = MR_ARRAY_SIZE(deep_states);
    cfg.initial = MR_XFSM_STATE_NONE;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), -MR_EINVAL);

    cfg.initial = ST_DEEP_MAX;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), -MR_EINVAL);

    cfg.initial = ST_S0;
    cfg.event_cap = 4U;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), -MR_EINVAL);

    cfg.event_cap = 0U;
    cfg.defer_cap = 4U;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), -MR_EINVAL);

    /* Valid zero-queue init */
    cfg.defer_cap = 0U;
    cfg.name = "proto";
    cfg.priv = &trace;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(MR_XFSM_NAME(&fsm), "proto"), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), MR_XFSM_STATE_NONE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_is_started(&fsm), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_is_busy(&fsm), MR_FALSE);

    /* Dispatch/stop before start rejected */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_INTERNAL, 1U), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_stop(&fsm), -MR_EINVAL);

    /* Start and duplicate start */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_is_started(&fsm), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), -MR_EEXIST);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S11);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(mr_xfsm_state_name(&fsm, mr_xfsm_state(&fsm)), "s11"), 0);
    MR_TEST_ASSERT_EQ_PTR(mr_xfsm_state_name(&fsm, MR_XFSM_STATE_NONE),
                          MR_NULL);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(trace.buf, "E:root,E:s0,I:s0,E:s1,I:s1,E:s11"), 0);

    /* Reserved signal MR_XFSM_SIG_ANY rejected on dispatch/post/defer */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, MR_XFSM_SIG_ANY, 0U),
                          -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(&fsm, MR_XFSM_SIG_ANY, 0U), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_defer(&fsm, MR_XFSM_SIG_ANY, 0U), -MR_EINVAL);

    /* Stop exits leaf to root */
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_stop(&fsm), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_is_started(&fsm), MR_FALSE);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), MR_XFSM_STATE_NONE);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, "X:s11,X:s1,X:s0,X:root"), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_stop(&fsm), -MR_EINVAL);

    /* Restart then mr_xfsm_del auto-exits */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), 0);
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(&fsm), 0);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, "X:s11,X:s1,X:s0,X:root"), 0);
}

MR_TEST(xfsm, deep_hierarchy_lca_and_init) {
    mr_xfsm_config_t cfg;
    test_trace_t trace;
    mr_xfsm_t fsm;

    cfg = (mr_xfsm_config_t)MR_XFSM_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&trace, 0, sizeof(trace));
    cfg.states = deep_states;
    cfg.state_count = MR_ARRAY_SIZE(deep_states);
    cfg.initial = ST_S0;
    cfg.priv = &trace;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), 0);

    /* Hierarchical membership */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_in_state(&fsm, ST_S11), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_in_state(&fsm, ST_S1), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_in_state(&fsm, ST_S0), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_in_state(&fsm, ST_ROOT), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_in_state(&fsm, ST_S2), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_in_state(&fsm, MR_XFSM_STATE_NONE), MR_FALSE);

    /* Cross-branch DO_GOTO s11 -> s21 (LCA = s0): action runs between EXIT and ENTRY */
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_TO_S21, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S21);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, "X:s11,X:s1,A:tran,E:s2,E:s21"),
                          0);

    /* Deep cross-tree transition s21 -> s3 (handled by s0, LCA = root) */
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_TO_S3, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S31);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, "X:s21,X:s2,X:s0,E:s3,E:s31"),
                          0);

    /* Dynamic INIT selecting s12 when returning to s0 (handled by root) */
    trace.choose_s12 = MR_TRUE;
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_TO_S0, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S12);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(trace.buf, "X:s31,X:s3,E:s0,I:s0,E:s1,I:s1,E:s12"), 0);

    /* Child-to-ancestor transition s12 -> s0 (LCA = s0, s0 not exited) */
    trace.choose_s12 = MR_FALSE;
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_TO_S0, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S11);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(trace.buf, "X:s12,X:s1,I:s0,E:s1,I:s1,E:s11"), 0);

    /* Ancestor-to-descendant transition (s0 handles event -> s2, LCA = s0) */
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_TO_S2_FROM_S0, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S21);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, "X:s11,X:s1,E:s2,E:s21"), 0);

    /* Delete XFSM */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(&fsm), 0);
}

MR_TEST(xfsm, self_transitions) {
    mr_xfsm_config_t cfg;
    test_trace_t trace;
    mr_xfsm_t fsm;

    cfg = (mr_xfsm_config_t)MR_XFSM_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&trace, 0, sizeof(trace));
    cfg.states = deep_states;
    cfg.state_count = MR_ARRAY_SIZE(deep_states);
    cfg.initial = ST_S0;
    cfg.priv = &trace;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), 0);

    /* Leaf self-transition: s11 -> s11 */
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_SELF_LEAF, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S11);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, "X:s11,E:s11"), 0);

    /* Composite parent self-transition: s1 handles while in s11 -> s12 */
    trace.choose_s12 = MR_TRUE;
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_SELF_PARENT, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S12);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, "X:s11,X:s1,E:s1,I:s1,E:s12"),
                          0);

    /* Root self-transition: root handles while in s12 -> full re-entry */
    trace.choose_s12 = MR_FALSE;
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_SELF_ROOT, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S11);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(trace.buf,
                  "X:s12,X:s1,X:s0,X:root,E:root,E:s0,I:s0,E:s1,I:s1,E:s11"),
        0);

    /* Delete XFSM */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(&fsm), 0);
}

MR_TEST(xfsm, guard_internal_swallow_and_fallback) {
    mr_xfsm_config_t cfg;
    test_trace_t trace;
    mr_xfsm_t fsm;

    cfg = (mr_xfsm_config_t)MR_XFSM_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&trace, 0, sizeof(trace));
    cfg.states = deep_states;
    cfg.state_count = MR_ARRAY_SIZE(deep_states);
    cfg.initial = ST_S0;
    cfg.priv = &trace;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), 0);

    /* Internal transition (MR_XFSM_DO): action runs, zero EXIT/ENTRY */
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_INTERNAL, 7U), 0);
    MR_TEST_ASSERT_EQ_UINT(trace.internal_cnt, 7U);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S11);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, ""), 0);

    /* Child swallows event (MR_XFSM_SWALLOW): parent does not see it */
    trace.swallow_child = MR_TRUE;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_INTERCEPT, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(trace.parent_handled_cnt, 0U);

    /* Guard false on swallow -> event bubbles up to root */
    trace.swallow_child = MR_FALSE;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_INTERCEPT, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(trace.parent_handled_cnt, 1U);

    /* Guard fails on transition -> bubbles to s0 */
    trace.guard_allow = MR_FALSE;
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_GUARDED, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S11);
    MR_TEST_ASSERT_EQ_UINT(trace.parent_handled_cnt, 2U);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, ""), 0);

    /* Dynamic fallback escape hatch transitions to runtime-chosen target */
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_FALLBACK, ST_S12), 0);
    MR_TEST_ASSERT_EQ_UINT(trace.fallback_cnt, 1U);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S12);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, "X:s11,E:s12"), 0);

    /* Return to s11 and verify guard pass executes transition */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_TO_S0, 0U), 0);
    trace.guard_allow = MR_TRUE;
    trace_reset(&trace);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_GUARDED, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S21);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(trace.buf, "X:s11,X:s1,E:s2,E:s21"), 0);

    /* Delete XFSM */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(&fsm), 0);
}

MR_TEST(xfsm, queue_priority_and_reentrancy) {
    mr_xfsm_event_t ev_buf[3];
    mr_xfsm_config_t cfg;
    test_trace_t trace;
    mr_xfsm_t fsm;

    cfg = (mr_xfsm_config_t)MR_XFSM_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&trace, 0, sizeof(trace));
    cfg.states = deep_states;
    cfg.state_count = MR_ARRAY_SIZE(deep_states);
    cfg.initial = ST_S0;
    cfg.priv = &trace;

    /* Unconfigured queue returns -MR_ENOSYS */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(&fsm, EVT_INTERNAL, 1U), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_process(&fsm), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_process_one(&fsm), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(&fsm), 0);

    /* Configured static ring buffer */
    cfg.event_buf = ev_buf;
    cfg.event_cap = MR_ARRAY_SIZE(ev_buf);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), 0);

    /* Non-reentrant safety: nested dispatch/process/stop -> -MR_EBUSY, post ok */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, EVT_REENTER, 0U), 0);
    MR_TEST_ASSERT_EQ_INT(trace.busy_in_handler, MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(trace.reenter_dispatch_ret, -MR_EBUSY);
    MR_TEST_ASSERT_EQ_INT(trace.reenter_process_ret, -MR_EBUSY);
    MR_TEST_ASSERT_EQ_INT(trace.reenter_stop_ret, -MR_EBUSY);
    MR_TEST_ASSERT_EQ_INT(trace.reenter_post_ret, 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_queue_count(&fsm), 1U);

    /* Process the event posted from inside callback */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_process_one(&fsm), 1);
    MR_TEST_ASSERT_EQ_UINT(trace.internal_cnt, 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_process_one(&fsm), 0);

    /* Priority post_front + capacity limit + chained post drain */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(&fsm, EVT_POST_NEXT, 0U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post_front(&fsm, EVT_INTERNAL, 10U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(&fsm, EVT_INTERNAL, 5U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(&fsm, EVT_INTERNAL, 9U), -MR_ENOMEM);

    /* Order: INTERNAL(10) -> POST_NEXT (posts TO_S21) -> INTERNAL(5) -> TO_S21 */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_process(&fsm), 4);
    MR_TEST_ASSERT_EQ_UINT(trace.internal_cnt, 16U);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), ST_S21);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_queue_count(&fsm), 0U);

    /* Delete XFSM */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(&fsm), 0);
}

MR_TEST(xfsm, selective_defer_recall_and_drop) {
    mr_xfsm_event_t defer_buf[4];
    mr_xfsm_event_t ev_buf[4];
    mr_xfsm_config_t cfg;
    test_trace_t trace;
    mr_xfsm_t fsm;

    cfg = (mr_xfsm_config_t)MR_XFSM_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&trace, 0, sizeof(trace));
    cfg.name = "link";
    cfg.states = link_states;
    cfg.state_count = MR_ARRAY_SIZE(link_states);
    cfg.initial = LINK_OFFLINE;
    cfg.event_buf = ev_buf;
    cfg.event_cap = MR_ARRAY_SIZE(ev_buf);
    cfg.defer_buf = defer_buf;
    cfg.defer_cap = MR_ARRAY_SIZE(defer_buf);
    cfg.priv = &trace;

    /* Init XFSM */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), LINK_OFFLINE);

    /* Go ONLINE -> enters AUTH via .initial */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, SIG_LINK_UP, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), LINK_AUTH);

    /* During AUTH, defer mixed SEND_REQ and OTA_REQ events */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, SIG_SEND_REQ, 10U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, SIG_OTA_REQ, 1U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, SIG_SEND_REQ, 20U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, SIG_OTA_REQ, 2U), 0);
    /* Defer queue full -> -MR_ENOMEM */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, SIG_SEND_REQ, 30U),
                          -MR_ENOMEM);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_defer_count(&fsm), 4U);

    /* Queue one new SEND_REQ(99) before AUTH_OK */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(&fsm, SIG_AUTH_OK, 0U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(&fsm, SIG_SEND_REQ, 99U), 0);

    /* Process: AUTH_OK enters READY, on_link_ready recalls ONLY SEND_REQ(10, 20) ahead of 99 */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_process(&fsm), 4);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), LINK_READY);
    MR_TEST_ASSERT_EQ_UINT(trace.tx_cnt, 3U);
    MR_TEST_ASSERT_EQ_UINT(trace.tx_order[0], 10U);
    MR_TEST_ASSERT_EQ_UINT(trace.tx_order[1], 20U);
    MR_TEST_ASSERT_EQ_UINT(trace.tx_order[2], 99U);
    /* Both OTA_REQ events remain untouched in defer queue */
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_defer_count(&fsm), 2U);

    /* Also test explicit defer + selective drop on ONLINE exit */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_defer(&fsm, SIG_SEND_REQ, 55U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_defer_count(&fsm), 3U);

    /* Disconnect: ONLINE exit drops SEND_REQ(55), keeping the 2 OTA_REQ events */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(&fsm, SIG_LINK_DOWN, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), LINK_OFFLINE);
    MR_TEST_ASSERT_EQ_UINT(trace.dropped_on_exit, 1U);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_defer_count(&fsm), 2U);

    /* Recall one OTA_REQ, then drop remaining via MR_XFSM_SIG_ANY */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_recall_one(&fsm, SIG_SEND_REQ), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_recall_one(&fsm, SIG_OTA_REQ), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_queue_count(&fsm), 1U);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_defer_count(&fsm), 1U);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_drop_defer(&fsm, MR_XFSM_SIG_ANY), 1U);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_flush_queue(&fsm), 1U);

    /* Delete XFSM */
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(&fsm), 0);
}

/* Malformed hierarchy test states */
enum bad_state {
    BAD_SELF_INIT = 1,
    BAD_UNRELATED,
    BAD_INIT_TARGET,
    BAD_MAX,
};

static const mr_xfsm_state_t bad_states[BAD_MAX] = {
    [BAD_SELF_INIT] = {
        .name = "bad_self",
        .initial = BAD_SELF_INIT,
    },
    [BAD_UNRELATED] = {
        .name = "unrelated",
    },
    [BAD_INIT_TARGET] = {
        .name = "bad_init",
        .initial = BAD_UNRELATED,
    },
};

MR_TEST(xfsm, malformed_hierarchy_protection) {
    mr_xfsm_config_t cfg;
    mr_xfsm_t fsm;

    cfg = (mr_xfsm_config_t)MR_XFSM_CONFIG_DEFAULT;

    /* Prepare test data */
    cfg.states = bad_states;
    cfg.state_count = MR_ARRAY_SIZE(bad_states);

    /* Self-INIT loop rejected deterministically */
    cfg.initial = BAD_SELF_INIT;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), -MR_ELOOP);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_is_started(&fsm), MR_FALSE);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), MR_XFSM_STATE_NONE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(&fsm), 0);

    /* Non-descendant INIT target rejected and rolled back cleanly */
    cfg.initial = BAD_INIT_TARGET;
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_init(&fsm, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(&fsm), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_is_started(&fsm), MR_FALSE);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(&fsm), MR_XFSM_STATE_NONE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(&fsm), 0);
}

MR_TEST(xfsm, dynamic_create_and_delete) {
    mr_xfsm_event_t static_evt[4];
    mr_xfsm_event_t static_def[2];
    mr_xfsm_config_t cfg;
    test_trace_t trace;
    mr_xfsm_t *fsm;

    cfg = (mr_xfsm_config_t)MR_XFSM_CONFIG_DEFAULT;

    /* Invalid configuration returns MR_NULL */
    MR_TEST_ASSERT_EQ_PTR(mr_xfsm_create(&cfg), MR_NULL);

    /* Create XFSM */
    cfg.name = "dyn_link";
    cfg.states = link_states;
    cfg.state_count = MR_ARRAY_SIZE(link_states);
    cfg.initial = LINK_STATE_MAX;
    MR_TEST_ASSERT_EQ_PTR(mr_xfsm_create(&cfg), MR_NULL);

    /* Dynamic creation with auto-allocated event and defer queues */
    mr_memset(&trace, 0, sizeof(trace));
    cfg.initial = LINK_OFFLINE;
    cfg.event_cap = 4U;
    cfg.defer_cap = 4U;
    cfg.priv = &trace;
    fsm = mr_xfsm_create(&cfg);
    MR_TEST_ASSERT_NE_PTR(fsm, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(fsm), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(fsm), LINK_OFFLINE);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(fsm, SIG_LINK_UP, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(fsm), LINK_AUTH);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(fsm, SIG_SEND_REQ, 7U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_defer_count(fsm), 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(fsm, SIG_AUTH_OK, 0U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_process(fsm), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(fsm), LINK_READY);
    MR_TEST_ASSERT_EQ_UINT(trace.tx_cnt, 1U);
    MR_TEST_ASSERT_EQ_UINT(trace.tx_order[0], 7U);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(fsm), 0);

    /* Dynamic creation with caller-supplied static buffers */
    mr_memset(&trace, 0, sizeof(trace));
    cfg.event_buf = static_evt;
    cfg.event_cap = MR_ARRAY_SIZE(static_evt);
    cfg.defer_buf = static_def;
    cfg.defer_cap = MR_ARRAY_SIZE(static_def);
    fsm = mr_xfsm_create(&cfg);
    MR_TEST_ASSERT_NE_PTR(fsm, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(fsm), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(fsm, SIG_LINK_UP, 0U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_process_one(fsm), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(fsm), LINK_AUTH);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(fsm), 0);

    /* Dynamic creation without queues */
    cfg.event_buf = MR_NULL;
    cfg.event_cap = 0U;
    cfg.defer_buf = MR_NULL;
    cfg.defer_cap = 0U;
    fsm = mr_xfsm_create(&cfg);
    MR_TEST_ASSERT_NE_PTR(fsm, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_start(fsm), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_post(fsm, SIG_LINK_UP, 0U), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_dispatch(fsm, SIG_LINK_UP, 0U), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_xfsm_state(fsm), LINK_AUTH);
    MR_TEST_ASSERT_EQ_INT(mr_xfsm_del(fsm), 0);
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_MODULE_XFSM) */
