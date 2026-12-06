/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/modules/xfsm/mr_xfsm.h>
#if defined(MR_USE_MODULE_XFSM)
#include <mrX/kernel/mr_spinlock.h>
#include <mrX/libc/mr_assert.h>
#include <mrX/libc/mr_malloc.h>
#if defined(MR_USE_MODULE_XFSM_TRACE)
#define MR_TRACE_TAG                    "xfsm"
#endif /* defined(MR_USE_MODULE_XFSM_TRACE) */
#include <mrX/kernel/mr_trace.h>

/* Xfsm max depth definition */
#if !defined(MR_CFG_XFSM_MAX_DEPTH)
#define MR_CFG_XFSM_MAX_DEPTH           (8U)
#endif /* !defined(MR_CFG_XFSM_MAX_DEPTH) */

/* Xfsm clazzes(static & dynamic) */
static void xfsm_statik_release(mr_object_t *obj);
static void xfsm_dynamic_release(mr_object_t *obj);
MR_CLAZZES_DEFINE(xfsm, xfsm_statik_release, xfsm_dynamic_release, MR_NULL);

/* Xfsm lock */
static mr_spinlock_t __xfsm_lock = MR_SPINLOCK_INIT();

static mr_bool_t xfsm_config_valid(const mr_xfsm_config_t *config) {
    /* Check state table and initial state */
    if ((!config->states) || (config->state_count <= 1U)) {
        return MR_FALSE;
    }
    if ((config->initial == MR_XFSM_STATE_NONE)
        || ((mr_size_t)config->initial >= config->state_count)) {
        return MR_FALSE;
    }
    return MR_TRUE;
}

static void xfsm_q_init(mr_xfsm_queue_t *q, mr_xfsm_event_t *buf, mr_size_t cap,
                        mr_bool_t owned) {
    /* Init queue */
    q->buf = (cap > 0U) ? buf : MR_NULL;
    q->cap = (buf != MR_NULL) ? cap : 0U;
    q->head = 0U;
    q->tail = 0U;
    q->count = 0U;
    q->owned = (q->buf != MR_NULL) ? owned : MR_FALSE;
}

static mr_err_t xfsm_init(mr_xfsm_t *fsm, const mr_clazz_t *clazz,
                          const mr_xfsm_config_t *config,
                          mr_xfsm_event_t *event_buf, mr_bool_t event_owned,
                          mr_xfsm_event_t *defer_buf, mr_bool_t defer_owned) {
    /* Init xfsm */
    fsm->name = config->name;
    fsm->states = config->states;
    fsm->state_count = config->state_count;
    fsm->initial = config->initial;
    fsm->state = MR_XFSM_STATE_NONE;
    fsm->target = MR_XFSM_STATE_NONE;
    xfsm_q_init(&fsm->event_q, event_buf, config->event_cap, event_owned);
    xfsm_q_init(&fsm->defer_q, defer_buf, config->defer_cap, defer_owned);
    fsm->priv = config->priv;
    fsm->started = MR_FALSE;
    fsm->busy = MR_FALSE;

    /* Init object */
    return mr_object_init((mr_object_t *)fsm, clazz);
}

mr_err_t mr_xfsm_init(mr_xfsm_t *fsm, const mr_xfsm_config_t *config) {
    const mr_clazz_t *clazz = MR_CLAZZES_STATIK(xfsm);

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && (config != MR_NULL));
    if (!xfsm_config_valid(config)) {
        return -MR_EINVAL;
    }
    if ((config->event_cap > 0U) && (config->event_buf == MR_NULL)) {
        return -MR_EINVAL;
    }
    if ((config->defer_cap > 0U) && (config->defer_buf == MR_NULL)) {
        return -MR_EINVAL;
    }

    /* Init xfsm */
    return xfsm_init(fsm, clazz, config, config->event_buf, MR_FALSE,
                     config->defer_buf, MR_FALSE);
}

static mr_err_t xfsm_q_alloc(mr_xfsm_event_t *buf, mr_size_t cap,
                             mr_xfsm_event_t **out_buf, mr_bool_t *out_owned) {
    mr_xfsm_event_t *alloc_buf;

    /* Use caller buffer if provided or capacity is zero */
    if ((cap == 0U) || (buf != MR_NULL)) {
        *out_buf = buf;
        *out_owned = MR_FALSE;
        return 0;
    }

    /* Check multiplication overflow */
    if (cap > (((mr_size_t)-1) / sizeof(mr_xfsm_event_t))) {
        return -MR_EINVAL;
    }

    /* Allocate queue buffer */
    alloc_buf = mr_malloc(cap * sizeof(mr_xfsm_event_t));
    if (!alloc_buf) {
        return -MR_ENOMEM;
    }
    *out_buf = alloc_buf;
    *out_owned = MR_TRUE;
    return 0;
}

mr_xfsm_t *mr_xfsm_create(const mr_xfsm_config_t *config) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(xfsm);
    mr_bool_t event_owned, defer_owned;
    mr_xfsm_event_t *event_buf;
    mr_xfsm_event_t *defer_buf;
    mr_xfsm_t *fsm;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(config != MR_NULL);
    if (!xfsm_config_valid(config)) {
        return MR_NULL;
    }

    /* Allocate queue buffers */
    ret = xfsm_q_alloc(config->event_buf, config->event_cap, &event_buf,
                       &event_owned);
    if (ret != 0) {
        return MR_NULL;
    }
    ret = xfsm_q_alloc(config->defer_buf, config->defer_cap, &defer_buf,
                       &defer_owned);
    if (ret != 0) {
        goto _err_event;
    }

    /* Create xfsm */
    fsm = mr_malloc(sizeof(mr_xfsm_t));
    if (!fsm) {
        goto _err_defer;
    }

    /* Init xfsm */
    ret = xfsm_init(fsm, clazz, config, event_buf, event_owned, defer_buf,
                    defer_owned);
    if (ret != 0) {
        mr_free(fsm);
        goto _err_defer;
    }
    return fsm;
_err_defer:
    if (defer_owned) {
        mr_free(defer_buf);
    }
_err_event:
    if (event_owned) {
        mr_free(event_buf);
    }
    return MR_NULL;
}

mr_err_t mr_xfsm_del(mr_xfsm_t *fsm) {
    mr_bool_t should_stop;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Check whether active states can be exited */
    should_stop = (fsm->started && (!fsm->busy));

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Exit active states if started outside RTC step */
    if (should_stop) {
        mr_xfsm_stop(fsm);
    }

    /* Delete object */
    mr_object_del((mr_object_t *)fsm);
    return 0;
}

static mr_size_t xfsm_q_flush(mr_xfsm_queue_t *q) {
    mr_size_t discarded;

    /* Flush queue */
    discarded = q->count;
    q->head = 0U;
    q->tail = 0U;
    q->count = 0U;
    return discarded;
}

static mr_xfsm_t *xfsm_obj_release(mr_object_t *obj) {
    mr_xfsm_t *fsm;
    int mask;

    /* Get XFSM */
    fsm = MR_CONTAINER_OF(obj, mr_xfsm_t, parent);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Clear queues and state */
    xfsm_q_flush(&fsm->event_q);
    xfsm_q_flush(&fsm->defer_q);
    fsm->started = MR_FALSE;
    fsm->busy = MR_FALSE;
    fsm->state = MR_XFSM_STATE_NONE;
    fsm->target = MR_XFSM_STATE_NONE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    return fsm;
}

static void xfsm_statik_release(mr_object_t *obj) {
    /* Release XFSM */
    xfsm_obj_release(obj);
}

static void xfsm_dynamic_release(mr_object_t *obj) {
    mr_xfsm_t *fsm;

    /* Release XFSM */
    fsm = xfsm_obj_release(obj);

    /* Free owned buffers */
    if (fsm->event_q.owned) {
        mr_free(fsm->event_q.buf);
        fsm->event_q.buf = MR_NULL;
    }
    if (fsm->defer_q.owned) {
        mr_free(fsm->defer_q.buf);
        fsm->defer_q.buf = MR_NULL;
    }

    /* Free XFSM */
    mr_free(fsm);
}

static mr_bool_t xfsm_state_valid(const mr_xfsm_t *fsm, mr_xfsm_state_id_t id) {
    /* Check whether state ID is in range */
    return (id != MR_XFSM_STATE_NONE) && ((mr_size_t)id < fsm->state_count);
}

static mr_err_t xfsm_collect_chain(const mr_xfsm_t *fsm,
                                   mr_xfsm_state_id_t from,
                                   mr_xfsm_state_id_t stop_ancestor,
                                   mr_xfsm_state_id_t *buf,
                                   mr_size_t *out_len) {
    mr_xfsm_state_id_t cur;
    mr_size_t len;

    /* Walk ancestor chain up to stop_ancestor */
    for (len = 0U, cur = from; cur != stop_ancestor;
         cur = fsm->states[cur].parent) {
        if (!xfsm_state_valid(fsm, cur)) {
            return -MR_EINVAL;
        }
        if (len >= (mr_size_t)MR_CFG_XFSM_MAX_DEPTH) {
            return -MR_ELOOP;
        }
        buf[len++] = cur;
    }
    *out_len = len;
    return 0;
}

static void xfsm_enter_state(mr_xfsm_t *fsm, mr_xfsm_state_id_t state) {
    const mr_xfsm_state_t *desc;

    /* Update active state and invoke enter callback */
    desc = &fsm->states[state];
    fsm->state = state;
    MR_TRACE_EVENT("entry", fsm, state);
    if (desc->enter != MR_NULL) {
        desc->enter(fsm);
    }
}

static mr_err_t xfsm_enter_init(mr_xfsm_t *fsm) {
    mr_xfsm_state_id_t entry_path[MR_CFG_XFSM_MAX_DEPTH];
    mr_size_t entry_len, step, i;
    const mr_xfsm_state_t *desc;
    mr_xfsm_state_id_t next;
    mr_err_t ret;

    /* Drill down through nested initial substates */
    for (step = 0U; step < (mr_size_t)MR_CFG_XFSM_MAX_DEPTH; step++) {
        desc = &fsm->states[fsm->state];
        next = MR_XFSM_STATE_NONE;

        /* Get next initial state */
        if (desc->init != MR_NULL) {
            next = desc->init(fsm);
        }
        if (next == MR_XFSM_STATE_NONE) {
            next = desc->initial;
        }
        if (next == MR_XFSM_STATE_NONE) {
            return 0;
        }
        if (next == fsm->state) {
            return -MR_ELOOP;
        }

        /* Collect top-down entry path for descendant */
        ret = xfsm_collect_chain(fsm, next, fsm->state, entry_path, &entry_len);
        if (ret != 0) {
            return ret;
        }

        /* Enter collected substates top-down */
        for (i = entry_len; i > 0U; i--) {
            xfsm_enter_state(fsm, entry_path[i - 1U]);
        }
    }
    return -MR_ELOOP;
}

static void xfsm_exit_state(mr_xfsm_t *fsm, mr_xfsm_state_id_t state) {
    const mr_xfsm_state_t *desc;

    /* Invoke exit callback and unwind to parent */
    desc = &fsm->states[state];
    fsm->state = state;
    MR_TRACE_EVENT("exit", fsm, state);
    if (desc->exit != MR_NULL) {
        desc->exit(fsm);
    }
    fsm->state = desc->parent;
}

mr_err_t mr_xfsm_start(mr_xfsm_t *fsm) {
    mr_xfsm_state_id_t entry_path[MR_CFG_XFSM_MAX_DEPTH];
    mr_size_t entry_len, i;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Get reference */
    if (!mr_xfsm_get(fsm)) {
        return -MR_EINVAL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Acquire RTC ownership */
    if (fsm->busy) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EBUSY;
    }
    if (fsm->started) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EEXIST;
    }
    fsm->busy = MR_TRUE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Collect top-down initial entry path */
    ret = xfsm_collect_chain(fsm, fsm->initial, MR_XFSM_STATE_NONE, entry_path,
                             &entry_len);
    if (ret != 0) {
        goto _exit;
    }

    /* Enter initial hierarchy top-down */
    for (i = entry_len; i > 0U; i--) {
        xfsm_enter_state(fsm, entry_path[i - 1U]);
    }

    /* Drill down through initial substates */
    ret = xfsm_enter_init(fsm);
    if (ret == 0) {
        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

        /* Mark started */
        fsm->started = MR_TRUE;

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        MR_TRACE_EVENT("start", fsm, fsm->state);
    } else {
        /* Roll back partially entered states */
        while (fsm->state != MR_XFSM_STATE_NONE) {
            xfsm_exit_state(fsm, fsm->state);
        }
    }
_exit:
    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Release RTC ownership */
    fsm->busy = MR_FALSE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Put reference */
    mr_xfsm_put(fsm);
    return ret;
}

mr_err_t mr_xfsm_stop(mr_xfsm_t *fsm) {
    mr_xfsm_state_id_t prev_state;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Get reference */
    if (!mr_xfsm_get(fsm)) {
        return -MR_EINVAL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Acquire RTC ownership and flush queues */
    if (fsm->busy) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EBUSY;
    }
    if (!fsm->started) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EINVAL;
    }
    fsm->busy = MR_TRUE;
    fsm->started = MR_FALSE;
    xfsm_q_flush(&fsm->event_q);
    xfsm_q_flush(&fsm->defer_q);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Exit all active states from leaf to root */
    prev_state = fsm->state;
    while (fsm->state != MR_XFSM_STATE_NONE) {
        xfsm_exit_state(fsm, fsm->state);
    }
    MR_TRACE_EVENT("stop", fsm, prev_state);
    MR_IGNORE(prev_state);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Release RTC ownership */
    fsm->busy = MR_FALSE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Put reference */
    mr_xfsm_put(fsm);
    return 0;
}

static mr_err_t xfsm_find_lca(const mr_xfsm_t *fsm, mr_xfsm_state_id_t source,
                              mr_xfsm_state_id_t target,
                              mr_xfsm_state_id_t *out_lca) {
    mr_xfsm_state_id_t src_chain[MR_CFG_XFSM_MAX_DEPTH];
    mr_xfsm_state_id_t dst_chain[MR_CFG_XFSM_MAX_DEPTH];
    mr_size_t src_len, dst_len;
    mr_xfsm_state_id_t lca;
    mr_err_t ret;

    /* Self-transition uses parent as LCA */
    if (source == target) {
        if (!xfsm_state_valid(fsm, source)) {
            return -MR_EINVAL;
        }
        *out_lca = fsm->states[source].parent;
        return 0;
    }

    /* Collect source and target ancestor chains */
    ret = xfsm_collect_chain(fsm, source, MR_XFSM_STATE_NONE, src_chain,
                             &src_len);
    if (ret != 0) {
        return ret;
    }
    ret = xfsm_collect_chain(fsm, target, MR_XFSM_STATE_NONE, dst_chain,
                             &dst_len);
    if (ret != 0) {
        return ret;
    }

    /* Walk from root down until chains diverge */
    lca = MR_XFSM_STATE_NONE;
    while ((src_len > 0U) && (dst_len > 0U)
           && (src_chain[src_len - 1U] == dst_chain[dst_len - 1U])) {
        lca = src_chain[src_len - 1U];
        src_len--;
        dst_len--;
    }

    *out_lca = lca;
    return 0;
}

static mr_err_t xfsm_transition(mr_xfsm_t *fsm, mr_xfsm_state_id_t source,
                                mr_xfsm_state_id_t target,
                                mr_xfsm_action_t *action,
                                const mr_xfsm_event_t *event) {
    mr_xfsm_state_id_t entry_path[MR_CFG_XFSM_MAX_DEPTH];
    mr_xfsm_state_id_t exit_path[MR_CFG_XFSM_MAX_DEPTH];
    mr_size_t exit_len, entry_len, i;
    mr_xfsm_state_id_t lca;
    mr_err_t ret;

    /* Compute LCA and validate chains before mutating */
    lca = MR_XFSM_STATE_NONE;
    ret = xfsm_find_lca(fsm, source, target, &lca);
    if (ret != 0) {
        return ret;
    }
    ret = xfsm_collect_chain(fsm, fsm->state, lca, exit_path, &exit_len);
    if (ret != 0) {
        return ret;
    }
    ret = xfsm_collect_chain(fsm, target, lca, entry_path, &entry_len);
    if (ret != 0) {
        return ret;
    }

    MR_TRACE_EVENT("tran", fsm, fsm->state, target, lca);

    /* Exit active states bottom-up */
    for (i = 0U; i < exit_len; i++) {
        xfsm_exit_state(fsm, exit_path[i]);
    }

    /* Execute transition action */
    if (action != MR_NULL) {
        action(fsm, event);
    }

    /* Enter target states top-down */
    for (i = entry_len; i > 0U; i--) {
        xfsm_enter_state(fsm, entry_path[i - 1U]);
    }

    /* Drill down through initial substates */
    return xfsm_enter_init(fsm);
}

static mr_err_t xfsm_q_push_back(mr_xfsm_queue_t *q,
                                 const mr_xfsm_event_t *event) {
    /* Check queue */
    if ((!q->buf) || (q->cap == 0U)) {
        return -MR_ENOSYS;
    }
    if (q->count >= q->cap) {
        return -MR_ENOMEM;
    }

    /* Push event at back */
    q->buf[q->tail] = *event;
    q->tail++;
    if (q->tail >= q->cap) {
        q->tail = 0U;
    }
    q->count++;
    return 0;
}

static mr_err_t xfsm_dispatch_rtc(mr_xfsm_t *fsm,
                                  const mr_xfsm_event_t *event) {
    const mr_xfsm_state_t *desc;
    const mr_xfsm_rule_t *rule;
    mr_xfsm_action_t *tran_action;
    mr_xfsm_state_id_t target;
    mr_xfsm_status_t status;
    mr_xfsm_state_id_t cur;
    mr_size_t depth, i;
    mr_err_t ret;
    int mask;

    /* Init dispatch state */
    tran_action = MR_NULL;
    target = MR_XFSM_STATE_NONE;
    status = MR_XFSM_IGNORED;
    cur = fsm->state;
    depth = 0U;
    ret = 0;

    MR_TRACE_BEGIN("dispatch", fsm, cur, event->sig);

    /* Bubble event from active leaf state up through ancestor states */
    while (cur != MR_XFSM_STATE_NONE) {
        if (!xfsm_state_valid(fsm, cur)) {
            ret = -MR_EINVAL;
            goto _exit;
        }
        if (depth >= (mr_size_t)MR_CFG_XFSM_MAX_DEPTH) {
            ret = -MR_ELOOP;
            goto _exit;
        }
        depth++;

        /* Evaluate declarative rule table */
        desc = &fsm->states[cur];
        for (i = 0U; i < desc->rules.count; i++) {
            rule = &desc->rules.items[i];
            if ((rule->sig != MR_XFSM_SIG_ANY) && (rule->sig != event->sig)) {
                continue;
            }
            if ((rule->guard != MR_NULL) && (!rule->guard(fsm, event))) {
                continue;
            }

            /* Apply matched transition rule */
            if (rule->kind == (mr_uint8_t)MR_XFSM_RULE_GOTO) {
                target = rule->target;
                tran_action = rule->action;
                status = MR_XFSM_TRANSITION;
            } else if (rule->kind == (mr_uint8_t)MR_XFSM_RULE_DEFER) {
                status = MR_XFSM_DEFER;
            } else {
                if (rule->action != MR_NULL) {
                    rule->action(fsm, event);
                }
                status = MR_XFSM_HANDLED;
            }
            break;
        }

        /* Call fallback handler */
        if ((status == MR_XFSM_IGNORED) && (desc->fallback != MR_NULL)) {
            fsm->target = MR_XFSM_STATE_NONE;
            status = desc->fallback(fsm, event);
            if (status == MR_XFSM_TRANSITION) {
                target = fsm->target;
                fsm->target = MR_XFSM_STATE_NONE;
            }
        }

        /* Bubble up to parent state if event remains ignored */
        if (status != MR_XFSM_IGNORED) {
            break;
        }
        cur = desc->parent;
    }

    /* Process matched disposition */
    if (status == MR_XFSM_TRANSITION) {
        if (!xfsm_state_valid(fsm, target)) {
            ret = -MR_EINVAL;
            goto _exit;
        }
        ret = xfsm_transition(fsm, cur, target, tran_action, event);
    } else if (status == MR_XFSM_DEFER) {
        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

        /* Push event into defer queue */
        ret = xfsm_q_push_back(&fsm->defer_q, event);

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        if (ret == 0) {
            MR_TRACE_EVENT("defer", fsm, fsm->state, event->sig);
        }
    }
_exit:
    MR_TRACE_END("dispatch", fsm, fsm->state, status);
    return ret;
}

mr_err_t mr_xfsm_dispatch(mr_xfsm_t *fsm, mr_xfsm_sig_t sig,
                          mr_uintptr_t param) {
    mr_xfsm_event_t event;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));
    if (sig < MR_XFSM_SIG_USER) {
        return -MR_EINVAL;
    }

    /* Get reference */
    if (!mr_xfsm_get(fsm)) {
        return -MR_EINVAL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Acquire RTC ownership (strictly non-reentrant) */
    if (fsm->busy) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EBUSY;
    }
    if (!fsm->started) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EINVAL;
    }
    fsm->busy = MR_TRUE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Build event */
    event.sig = sig;
    event.flags = 0U;
    event.param = param;

    /* Execute RTC dispatch step */
    ret = xfsm_dispatch_rtc(fsm, &event);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Release RTC ownership */
    fsm->busy = MR_FALSE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Put reference */
    mr_xfsm_put(fsm);
    return ret;
}

mr_err_t mr_xfsm_post(mr_xfsm_t *fsm, mr_xfsm_sig_t sig, mr_uintptr_t param) {
    mr_xfsm_event_t event;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));
    if (sig < MR_XFSM_SIG_USER) {
        return -MR_EINVAL;
    }

    /* Build event */
    event.sig = sig;
    event.flags = 0U;
    event.param = param;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Enqueue event at back */
    ret = xfsm_q_push_back(&fsm->event_q, &event);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    return ret;
}

static mr_err_t xfsm_q_push_front(mr_xfsm_queue_t *q,
                                  const mr_xfsm_event_t *event) {
    /* Check queue */
    if ((!q->buf) || (q->cap == 0U)) {
        return -MR_ENOSYS;
    }
    if (q->count >= q->cap) {
        return -MR_ENOMEM;
    }

    /* Push event at front */
    if (q->head == 0U) {
        q->head = q->cap - 1U;
    } else {
        q->head--;
    }
    q->buf[q->head] = *event;
    q->count++;
    return 0;
}

mr_err_t mr_xfsm_post_front(mr_xfsm_t *fsm, mr_xfsm_sig_t sig,
                            mr_uintptr_t param) {
    mr_xfsm_event_t event;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));
    if (sig < MR_XFSM_SIG_USER) {
        return -MR_EINVAL;
    }

    /* Build event */
    event.sig = sig;
    event.flags = 0U;
    event.param = param;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Enqueue event at front */
    ret = xfsm_q_push_front(&fsm->event_q, &event);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    return ret;
}

static mr_bool_t xfsm_q_pop_front(mr_xfsm_queue_t *q, mr_xfsm_event_t *event) {
    /* Check queue */
    if (q->count == 0U) {
        return MR_FALSE;
    }

    /* Pop event from front */
    *event = q->buf[q->head];
    q->head++;
    if (q->head >= q->cap) {
        q->head = 0U;
    }
    q->count--;
    return MR_TRUE;
}

mr_err_t mr_xfsm_process_one(mr_xfsm_t *fsm) {
    mr_xfsm_event_t event;
    mr_bool_t has_event;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Get reference */
    if (!mr_xfsm_get(fsm)) {
        return -MR_EINVAL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Acquire RTC ownership and pop one event */
    if (fsm->busy) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EBUSY;
    }
    if (!fsm->started) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EINVAL;
    }
    if ((!fsm->event_q.buf) || (fsm->event_q.cap == 0U)) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_ENOSYS;
    }
    has_event = xfsm_q_pop_front(&fsm->event_q, &event);
    if (!has_event) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return 0;
    }
    fsm->busy = MR_TRUE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Execute RTC dispatch step */
    ret = xfsm_dispatch_rtc(fsm, &event);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Release RTC ownership */
    fsm->busy = MR_FALSE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Put reference */
    mr_xfsm_put(fsm);
    return (ret == 0) ? 1 : ret;
}

mr_err_t mr_xfsm_process(mr_xfsm_t *fsm) {
    mr_xfsm_event_t event;
    mr_err_t processed, ret;
    mr_bool_t has_event;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Get reference */
    if (!mr_xfsm_get(fsm)) {
        return -MR_EINVAL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Acquire RTC ownership for drain loop */
    if (fsm->busy) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EBUSY;
    }
    if (!fsm->started) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_EINVAL;
    }
    if ((!fsm->event_q.buf) || (fsm->event_q.cap == 0U)) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        mr_xfsm_put(fsm);
        return -MR_ENOSYS;
    }
    fsm->busy = MR_TRUE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Drain queued events in strict RTC order */
    processed = 0;
    ret = 0;
    while (1) {
        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

        /* Check running state and pop next queued event */
        if (!fsm->started) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
            break;
        }
        has_event = xfsm_q_pop_front(&fsm->event_q, &event);

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
        if (!has_event) {
            break;
        }

        /* Dispatch popped event in RTC step */
        ret = xfsm_dispatch_rtc(fsm, &event);
        if (ret != 0) {
            break;
        }
        processed++;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Release RTC ownership */
    fsm->busy = MR_FALSE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);

    /* Put reference */
    mr_xfsm_put(fsm);
    return (ret != 0) ? ret : processed;
}

mr_err_t mr_xfsm_defer(mr_xfsm_t *fsm, mr_xfsm_sig_t sig, mr_uintptr_t param) {
    mr_xfsm_event_t event;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));
    if (sig < MR_XFSM_SIG_USER) {
        return -MR_EINVAL;
    }

    /* Build event */
    event.sig = sig;
    event.flags = 0U;
    event.param = param;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Push event into defer queue */
    ret = xfsm_q_push_back(&fsm->defer_q, &event);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    if (ret == 0) {
        MR_TRACE_EVENT("defer", fsm, fsm->state, sig);
    }
    return ret;
}

static mr_bool_t xfsm_sig_match(mr_xfsm_sig_t filter, mr_xfsm_sig_t sig) {
    /* Match wildcard or exact signal */
    return (filter == MR_XFSM_SIG_ANY) || (filter == sig);
}

static mr_err_t xfsm_q_recall(mr_xfsm_queue_t *event_q,
                              mr_xfsm_queue_t *defer_q, mr_xfsm_sig_t sig,
                              mr_size_t max_count, mr_bool_t error_if_full) {
    mr_size_t i, idx, write_pos, kept, skipped;
    mr_size_t avail, limit, to_recall, last_off;

    /* Check queues */
    if ((!event_q->buf) || (event_q->cap == 0U) || (!defer_q->buf)
        || (defer_q->cap == 0U)) {
        return -MR_ENOSYS;
    }
    if (defer_q->count == 0U) {
        return 0;
    }

    /* Check whether any deferred event matches */
    avail = event_q->cap - event_q->count;
    limit = (avail < max_count) ? avail : max_count;
    for (to_recall = 0U, last_off = 0U, i = 0U; i < defer_q->count; i++) {
        idx = (defer_q->head + i) % defer_q->cap;
        if (xfsm_sig_match(sig, defer_q->buf[idx].sig)) {
            if (avail == 0U) {
                return error_if_full ? -MR_ENOMEM : 0;
            }
            if (to_recall < limit) {
                to_recall++;
                last_off = i;
            }
        }
    }
    if (to_recall == 0U) {
        return 0;
    }

    /* Push recalled events in reverse */
    i = last_off + 1U;
    while (i > 0U) {
        i--;
        idx = (defer_q->head + i) % defer_q->cap;
        if (xfsm_sig_match(sig, defer_q->buf[idx].sig)) {
            xfsm_q_push_front(event_q, &defer_q->buf[idx]);
        }
    }

    /* Compact remaining deferred events */
    write_pos = defer_q->head;
    for (skipped = 0U, kept = 0U, i = 0U; i < defer_q->count; i++) {
        idx = (defer_q->head + i) % defer_q->cap;
        if ((skipped < to_recall)
            && xfsm_sig_match(sig, defer_q->buf[idx].sig)) {
            skipped++;
            continue;
        }
        if (write_pos != idx) {
            defer_q->buf[write_pos] = defer_q->buf[idx];
        }
        write_pos++;
        if (write_pos >= defer_q->cap) {
            write_pos = 0U;
        }
        kept++;
    }
    defer_q->tail = write_pos;
    defer_q->count = kept;
    return (mr_err_t)to_recall;
}

mr_err_t mr_xfsm_recall(mr_xfsm_t *fsm, mr_xfsm_sig_t sig) {
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Recall matching deferred events in FIFO order */
    ret = xfsm_q_recall(&fsm->event_q, &fsm->defer_q, sig, fsm->defer_q.cap,
                        MR_FALSE);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    if (ret > 0) {
        MR_TRACE_EVENT("recall", fsm, sig, (mr_size_t)ret);
    }
    return ret;
}

mr_err_t mr_xfsm_recall_one(mr_xfsm_t *fsm, mr_xfsm_sig_t sig) {
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Recall oldest matching deferred event */
    ret = xfsm_q_recall(&fsm->event_q, &fsm->defer_q, sig, 1U, MR_TRUE);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    if (ret > 0) {
        MR_TRACE_EVENT("recall", fsm, sig, (mr_size_t)ret);
    }
    return ret;
}

static mr_size_t xfsm_q_drop(mr_xfsm_queue_t *defer_q, mr_xfsm_sig_t sig) {
    mr_size_t i, idx, write_pos, kept, dropped;

    /* Check queue */
    if ((!defer_q->buf) || (defer_q->cap == 0U) || (defer_q->count == 0U)) {
        return 0U;
    }
    if (sig == MR_XFSM_SIG_ANY) {
        return xfsm_q_flush(defer_q);
    }

    /* Compact remaining deferred events */
    write_pos = defer_q->head;
    kept = 0U;
    dropped = 0U;
    for (i = 0U; i < defer_q->count; i++) {
        idx = (defer_q->head + i) % defer_q->cap;
        if (defer_q->buf[idx].sig == sig) {
            dropped++;
            continue;
        }
        if (write_pos != idx) {
            defer_q->buf[write_pos] = defer_q->buf[idx];
        }
        write_pos++;
        if (write_pos >= defer_q->cap) {
            write_pos = 0U;
        }
        kept++;
    }
    defer_q->tail = write_pos;
    defer_q->count = kept;
    return dropped;
}

mr_size_t mr_xfsm_drop_defer(mr_xfsm_t *fsm, mr_xfsm_sig_t sig) {
    mr_size_t dropped;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Drop matching deferred events */
    dropped = xfsm_q_drop(&fsm->defer_q, sig);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    if (dropped > 0U) {
        MR_TRACE_EVENT("drop_defer", fsm, sig, dropped);
    }
    return dropped;
}

mr_size_t mr_xfsm_flush_queue(mr_xfsm_t *fsm) {
    mr_size_t discarded;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Flush event queue */
    discarded = xfsm_q_flush(&fsm->event_q);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    return discarded;
}

mr_xfsm_state_id_t mr_xfsm_state(const mr_xfsm_t *fsm) {
    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Return active state */
    return fsm->state;
}

const char *mr_xfsm_state_name(const mr_xfsm_t *fsm, mr_xfsm_state_id_t state) {
    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Check state */
    if (!xfsm_state_valid(fsm, state)) {
        return MR_NULL;
    }
    return fsm->states[state].name;
}

mr_bool_t mr_xfsm_in_state(const mr_xfsm_t *fsm, mr_xfsm_state_id_t state) {
    mr_xfsm_state_id_t cur;
    mr_size_t depth;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));
    if (!xfsm_state_valid(fsm, state)) {
        return MR_FALSE;
    }

    /* Walk ancestor chain from active state */
    cur = fsm->state;
    depth = 0U;
    while (xfsm_state_valid(fsm, cur)
           && (depth < (mr_size_t)MR_CFG_XFSM_MAX_DEPTH)) {
        if (cur == state) {
            return MR_TRUE;
        }
        cur = fsm->states[cur].parent;
        depth++;
    }
    return MR_FALSE;
}

mr_bool_t mr_xfsm_is_started(const mr_xfsm_t *fsm) {
    mr_bool_t started;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Get started state */
    started = fsm->started;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    return started;
}

mr_bool_t mr_xfsm_is_busy(const mr_xfsm_t *fsm) {
    mr_bool_t busy;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Get busy state */
    busy = fsm->busy;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    return busy;
}

mr_size_t mr_xfsm_queue_count(const mr_xfsm_t *fsm) {
    mr_size_t count;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Get event queue count */
    count = fsm->event_q.count;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    return count;
}

mr_size_t mr_xfsm_defer_count(const mr_xfsm_t *fsm) {
    mr_size_t count;
    int mask;

    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xfsm_lock);

    /* Get defer queue count */
    count = fsm->defer_q.count;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xfsm_lock, mask);
    return count;
}
#endif /* defined(MR_USE_MODULE_XFSM) */
