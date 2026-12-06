/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/modules/xhealth/mr_xhealth.h>
#if defined(MR_USE_MODULE_XHEALTH)
#include <mrX/kernel/mr_spinlock.h>
#include <mrX/libc/mr_assert.h>
#include <mrX/libc/mr_malloc.h>

/* XHealth clazzes (static & dynamic) */
static void xhealth_statik_release(mr_object_t *obj);
static void xhealth_dynamic_release(mr_object_t *obj);
static void xhealth_node_statik_release(mr_object_t *obj);
static void xhealth_node_dynamic_release(mr_object_t *obj);
MR_CLAZZES_DEFINE(xhealth, xhealth_statik_release, xhealth_dynamic_release,
                  MR_NULL);
MR_CLAZZES_DEFINE(xhealth_node, xhealth_node_statik_release,
                  xhealth_node_dynamic_release, MR_NULL);

/* Tick comparison half range */
#define XHEALTH_TICK_HALF               (MR_TICK_MAX / 2U + 1U)

/* XHealth lock */
static mr_spinlock_t __xhealth_lock = MR_SPINLOCK_INIT();

static mr_err_t xhealth_init(mr_xhealth_t *health, const mr_clazz_t *clazz,
                             const mr_xhealth_ops_t *ops, void *priv) {
    /* Init xhealth */
    mr_list_init(&health->nodes);
    health->state = (mr_uint8_t)MR_XHEALTH_OK;
    health->poll_next = MR_NULL;
    health->iter_next = MR_NULL;
    health->polling = MR_FALSE;
    health->priv = priv;
    health->ops = ops;

    /* Init object */
    return mr_object_init((mr_object_t *)health, clazz);
}

mr_err_t mr_xhealth_init(mr_xhealth_t *health, const mr_xhealth_ops_t *ops,
                         void *priv) {
    const mr_clazz_t *clazz = MR_CLAZZES_STATIK(xhealth);

    /* Check parameter */
    MR_ASSERT(health != MR_NULL);

    /* Init xhealth */
    return xhealth_init(health, clazz, ops, priv);
}

mr_xhealth_t *mr_xhealth_create(const mr_xhealth_ops_t *ops, void *priv) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(xhealth);
    mr_xhealth_t *health;
    mr_err_t ret;

    /* Create xhealth */
    health = mr_malloc(sizeof(mr_xhealth_t));
    if (!health) {
        return MR_NULL;
    }

    /* Init xhealth */
    ret = xhealth_init(health, clazz, ops, priv);
    if (ret != 0) {
        mr_free(health);
        return MR_NULL;
    }
    return health;
}

static void xhealth_node_detach_locked(mr_xhealth_node_t *node) {
    mr_xhealth_t *health;

    /* Check whether node is detached */
    health = node->owner;
    if (!health) {
        return;
    }

    /* Move traversal cursors */
    if (health->poll_next == &node->list) {
        health->poll_next = node->list.next;
    }
    if (health->iter_next == &node->list) {
        health->iter_next = node->list.next;
    }

    /* Detach node */
    mr_list_del(&node->list);
    node->owner = MR_NULL;
}

static void xhealth_detach_all(mr_xhealth_t *health) {
    mr_xhealth_node_t *node;
    mr_list_t *pos, *next;
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Detach nodes */
    MR_LIST_FOR_EACH_SAFE(pos, next, &health->nodes) {
        node = MR_LIST_ENTRY(pos, mr_xhealth_node_t, list);
        xhealth_node_detach_locked(node);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
}

mr_err_t mr_xhealth_del(mr_xhealth_t *health) {
    /* Check parameter */
    MR_ASSERT((health != MR_NULL) && MR_OBJECT_IS_INITED(health));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(health, xhealth));

    /* Detach all nodes */
    xhealth_detach_all(health);

    /* Delete object */
    mr_object_del((mr_object_t *)health);
    return 0;
}

static mr_xhealth_t *xhealth_obj_release(mr_object_t *obj) {
    mr_xhealth_t *health;

    /* Get xhealth */
    health = MR_CONTAINER_OF(obj, mr_xhealth_t, parent);

    /* Detach nodes */
    xhealth_detach_all(health);

    /* Clear xhealth ops */
    health->ops = MR_NULL;
    health->priv = MR_NULL;
    return health;
}

static void xhealth_statik_release(mr_object_t *obj) {
    /* Release xhealth */
    xhealth_obj_release(obj);
}

static void xhealth_dynamic_release(mr_object_t *obj) {
    mr_xhealth_t *health;

    /* Release xhealth */
    health = xhealth_obj_release(obj);

    /* Free xhealth */
    mr_free(health);
}

static mr_err_t xhealth_node_init(mr_xhealth_node_t *node,
                                  const mr_clazz_t *clazz,
                                  const mr_xhealth_node_config_t *config) {
    /* Init node */
    mr_list_init(&node->list);
    node->fault_flags = MR_XHEALTH_FAULT_NONE;
    node->state = (mr_uint8_t)MR_XHEALTH_OK;
    node->fatal_latched = MR_FALSE;
    node->enabled = MR_TRUE;
    node->config = *config;
    node->owner = MR_NULL;
    node->recover_cnt = 0U;
    node->last_feed = 0U;
    node->fail_cnt = 0U;
    node->last_err = 0;

    /* Limit failure threshold */
    if (node->config.fail_threshold == 0U) {
        node->config.fail_threshold = 1U;
    }

    /* Init object */
    return mr_object_init((mr_object_t *)node, clazz);
}

mr_err_t mr_xhealth_node_init(mr_xhealth_node_t *node,
                              const mr_xhealth_node_config_t *config) {
    const mr_clazz_t *clazz = MR_CLAZZES_STATIK(xhealth_node);

    /* Check parameter */
    MR_ASSERT((node != MR_NULL) && (config != MR_NULL));

    /* Init node */
    return xhealth_node_init(node, clazz, config);
}

mr_xhealth_node_t *
    mr_xhealth_node_create(const mr_xhealth_node_config_t *config) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(xhealth_node);
    mr_xhealth_node_t *node;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(config != MR_NULL);

    /* Create node */
    node = mr_malloc(sizeof(mr_xhealth_node_t));
    if (!node) {
        return MR_NULL;
    }

    /* Init node */
    ret = xhealth_node_init(node, clazz, config);
    if (ret != 0) {
        mr_free(node);
        return MR_NULL;
    }
    return node;
}

static void xhealth_node_detach(mr_xhealth_node_t *node) {
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Detach node */
    xhealth_node_detach_locked(node);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
}

mr_err_t mr_xhealth_node_del(mr_xhealth_node_t *node) {
    /* Check parameter */
    MR_ASSERT((node != MR_NULL) && MR_OBJECT_IS_INITED(node));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(node, xhealth_node));

    /* Detach node */
    xhealth_node_detach(node);

    /* Delete object */
    mr_object_del((mr_object_t *)node);
    return 0;
}

static mr_xhealth_node_t *xhealth_node_obj_release(mr_object_t *obj) {
    mr_xhealth_node_t *node;

    /* Get node */
    node = MR_CONTAINER_OF(obj, mr_xhealth_node_t, parent);

    /* Detach node */
    xhealth_node_detach(node);
    return node;
}

static void xhealth_node_statik_release(mr_object_t *obj) {
    /* Release node */
    xhealth_node_obj_release(obj);
}

static void xhealth_node_dynamic_release(mr_object_t *obj) {
    mr_xhealth_node_t *node;

    /* Release node */
    node = xhealth_node_obj_release(obj);

    /* Free node */
    mr_free(node);
}

static mr_tick_t xhealth_get_tick(const mr_xhealth_ops_t *ops, void *priv) {
    /* Get xhealth tick */
    if (ops && ops->get_tick) {
        return ops->get_tick(priv);
    }
    return mr_clock_tick();
}

mr_err_t mr_xhealth_register(mr_xhealth_t *health, mr_xhealth_node_t *node) {
    const mr_xhealth_ops_t *ops;
    mr_tick_t now;
    mr_err_t ret;
    void *priv;
    int mask;

    /* Check parameter */
    MR_ASSERT((health != MR_NULL) && MR_OBJECT_IS_INITED(health));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(health, xhealth));
    MR_ASSERT((node != MR_NULL) && MR_OBJECT_IS_INITED(node));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(node, xhealth_node));

    /* Get xhealth reference */
    if (!mr_xhealth_get(health)) {
        return -MR_EINVAL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Get xhealth ops */
    ops = health->ops;
    priv = health->priv;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Get timestamp */
    now = xhealth_get_tick(ops, priv);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Check node registration */
    if (node->owner) {
        ret = -MR_EEXIST;
        goto _exit;
    }

    /* Reset node state */
    node->fault_flags = MR_XHEALTH_FAULT_NONE;
    node->state = (mr_uint8_t)MR_XHEALTH_OK;
    node->fatal_latched = MR_FALSE;
    node->enabled = MR_TRUE;
    node->recover_cnt = 0U;
    node->last_feed = now;
    node->owner = health;
    node->fail_cnt = 0U;
    node->last_err = 0;

    /* Register node */
    mr_list_add(&health->nodes, &node->list);
    ret = 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Put xhealth reference */
    mr_xhealth_put(health);
    return ret;
}

mr_err_t mr_xhealth_unregister(mr_xhealth_node_t *node) {
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((node != MR_NULL) && MR_OBJECT_IS_INITED(node));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(node, xhealth_node));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Check node owner */
    if (!node->owner) {
        ret = -MR_EINVAL;
        goto _exit;
    }

    /* Detach node */
    xhealth_node_detach_locked(node);
    ret = 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
    return ret;
}

mr_err_t mr_xhealth_enable(mr_xhealth_node_t *node, mr_bool_t enable) {
    const mr_xhealth_ops_t *ops;
    mr_xhealth_t *health;
    mr_tick_t now;
    mr_err_t ret;
    void *priv;
    int mask;

    /* Check parameter */
    MR_ASSERT((node != MR_NULL) && MR_OBJECT_IS_INITED(node));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(node, xhealth_node));

    /* Get enable timestamp */
    if (enable) {
        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

        /* Get xhealth reference */
        health = node->owner;
        if ((!health) || (!mr_xhealth_get(health))) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
            return -MR_EINVAL;
        }

        /* Get xhealth ops */
        ops = health->ops;
        priv = health->priv;

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

        /* Get timestamp */
        now = xhealth_get_tick(ops, priv);
    } else {
        health = MR_NULL;
        now = 0U;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Check node owner */
    if ((!node->owner) || (enable && (node->owner != health))) {
        ret = -MR_EINVAL;
        goto _exit;
    }

    /* Update monitor state */
    if ((!node->enabled) && enable) {
        node->last_feed = now;
    }
    node->enabled = enable;
    ret = 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Put xhealth reference */
    if (enable) {
        mr_xhealth_put(health);
    }
    return ret;
}

mr_err_t mr_xhealth_feed(mr_xhealth_node_t *node) {
    const mr_xhealth_ops_t *ops;
    mr_xhealth_t *health;
    mr_tick_t now;
    mr_err_t ret;
    void *priv;
    int mask;

    /* Check parameter */
    MR_ASSERT((node != MR_NULL) && MR_OBJECT_IS_INITED(node));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(node, xhealth_node));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Get xhealth reference */
    health = node->owner;
    if ((!health) || (!mr_xhealth_get(health))) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
        return -MR_EINVAL;
    }

    /* Get xhealth ops */
    ops = health->ops;
    priv = health->priv;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Get timestamp */
    now = xhealth_get_tick(ops, priv);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Check node owner */
    if (node->owner != health) {
        ret = -MR_EINVAL;
        goto _exit;
    }

    /* Feed node */
    node->last_feed = now;
    ret = 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Put xhealth reference */
    mr_xhealth_put(health);
    return ret;
}

mr_err_t mr_xhealth_report(mr_xhealth_node_t *node, mr_err_t err) {
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((node != MR_NULL) && MR_OBJECT_IS_INITED(node));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(node, xhealth_node));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Check node owner */
    if (!node->owner) {
        ret = -MR_EINVAL;
        goto _exit;
    }

    /* Update fault state */
    if (err == 0) {
        node->recover_cnt = 0U;
        node->fail_cnt = 0U;

        /* Clear recoverable error */
        if (!node->fatal_latched) {
            node->last_err = 0;
        }
    } else {
        node->last_err = err;
        if (node->fail_cnt < MR_UINT16_MAX) {
            node->fail_cnt++;
        }
    }
    ret = 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
    return ret;
}

mr_err_t mr_xhealth_report_fatal(mr_xhealth_node_t *node, mr_err_t err) {
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((node != MR_NULL) && MR_OBJECT_IS_INITED(node));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(node, xhealth_node));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Check node owner */
    if (!node->owner) {
        ret = -MR_EINVAL;
        goto _exit;
    }

    /* Latch fatal fault */
    node->last_err = (err != 0) ? err : -MR_EIO;
    node->fatal_latched = MR_TRUE;
    ret = 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
    return ret;
}

static mr_xhealth_state_t xhealth_clamp_state(mr_xhealth_state_t state) {
    if ((mr_uint32_t)state > (mr_uint32_t)MR_XHEALTH_FATAL) {
        /* Map invalid state to error */
        return MR_XHEALTH_ERROR;
    }
    return state;
}

static mr_xhealth_state_t xhealth_max_state(mr_xhealth_state_t a,
                                            mr_xhealth_state_t b) {
    return (a >= b) ? a : b;
}

static mr_bool_t xhealth_tick_after(mr_tick_t a, mr_tick_t b) {
    mr_tick_t diff;

    /* Check tick order */
    diff = (mr_tick_t)(a - b);
    return (diff != 0U) && (diff < XHEALTH_TICK_HALF);
}

mr_xhealth_state_t mr_xhealth_poll(mr_xhealth_t *health) {
    mr_bool_t enabled, fatal_latched, hb_timeout, attached;
    mr_xhealth_state_t old_state, candidate, sys_state;
    mr_xhealth_state_t rep_state, chk_state, hb_state;
    mr_tick_t last_feed, now, rec_now, elapsed;
    mr_xhealth_node_t *node, *culprit;
    mr_xhealth_state_t old_sys_state;
    mr_xhealth_node_config_t config;
    mr_uint8_t recover_cnt, faults;
    const mr_xhealth_ops_t *ops;
    mr_uint16_t fail_cnt;
    mr_err_t rec_ret;
    void *priv;
    int mask;

    /* Check parameter */
    MR_ASSERT((health != MR_NULL) && MR_OBJECT_IS_INITED(health));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(health, xhealth));

    /* Get xhealth reference */
    if (!mr_xhealth_get(health)) {
        return MR_XHEALTH_OK;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Check polling state */
    if (health->polling) {
        old_sys_state = (mr_xhealth_state_t)health->state;

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

        /* Put xhealth reference */
        mr_xhealth_put(health);
        return old_sys_state;
    }

    /* Start polling */
    health->polling = MR_TRUE;
    health->poll_next = health->nodes.next;
    ops = health->ops;
    priv = health->priv;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Get timestamp */
    now = xhealth_get_tick(ops, priv);

    /* Init poll state */
    sys_state = MR_XHEALTH_OK;
    culprit = MR_NULL;
    while (1) {
        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

        /* Get poll node */
        if ((!health->poll_next) || (health->poll_next == &health->nodes)) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
            break;
        }
        node = MR_LIST_ENTRY(health->poll_next, mr_xhealth_node_t, list);
        health->poll_next = node->list.next;

        /* Get node reference */
        if (!mr_xhealth_node_get(node)) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
            continue;
        }

        /* Snapshot node state */
        old_state = (mr_xhealth_state_t)node->state;
        fatal_latched = node->fatal_latched;
        recover_cnt = node->recover_cnt;
        last_feed = node->last_feed;
        enabled = node->enabled;
        fail_cnt = node->fail_cnt;
        config = node->config;

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

        /* Check monitor state */
        if (!enabled) {
            /* Put node reference */
            mr_xhealth_node_put(node);
            continue;
        }

        /* Init node state */
        rep_state = MR_XHEALTH_OK;
        chk_state = MR_XHEALTH_OK;
        hb_state = MR_XHEALTH_OK;
        hb_timeout = MR_FALSE;
        faults = MR_XHEALTH_FAULT_NONE;

        /* Check heartbeat */
        elapsed = (mr_tick_t)(now - last_feed);
        if ((config.timeout > 0U) && (elapsed < XHEALTH_TICK_HALF)
            && (elapsed >= config.timeout)) {
            hb_state = MR_XHEALTH_ERROR;
            hb_timeout = MR_TRUE;
            faults |= MR_XHEALTH_FAULT_HEARTBEAT;
        }

        /* Check reported fault */
        if (fatal_latched) {
            rep_state = MR_XHEALTH_FATAL;
            faults |= MR_XHEALTH_FAULT_REPORT;
        } else if (fail_cnt >= config.fail_threshold) {
            rep_state = MR_XHEALTH_ERROR;
            faults |= MR_XHEALTH_FAULT_REPORT;
        } else if (fail_cnt > 0U) {
            rep_state = MR_XHEALTH_WARN;
            faults |= MR_XHEALTH_FAULT_REPORT;
        }

        /* Call active check */
        if (config.ops && config.ops->check) {
            chk_state
                = xhealth_clamp_state(config.ops->check(node, config.priv));
            if (chk_state != MR_XHEALTH_OK) {
                faults |= MR_XHEALTH_FAULT_CHECK;
            }
        }

        /* Calculate node state */
        candidate = xhealth_max_state(hb_state, rep_state);
        candidate = xhealth_max_state(candidate, chk_state);

        /* Handle node state */
        if (candidate == MR_XHEALTH_OK) {
            /* Lock */
            mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

            /* Clear recovery */
            if (node->owner == health) {
                node->recover_cnt = 0U;
                if ((node->fail_cnt == 0U) && (!node->fatal_latched)
                    && (node->last_err == -MR_ETIMEDOUT)) {
                    node->last_err = 0;
                }
            }

            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
        } else if (candidate == MR_XHEALTH_ERROR) {
            if (config.ops && config.ops->recover
                && (config.max_recoveries > 0U)
                && (recover_cnt < config.max_recoveries)) {
                /* Call recovery */
                rec_ret = config.ops->recover(node, config.priv);
                rec_now = (rec_ret == 0) ? xhealth_get_tick(ops, priv) : 0U;

                /* Lock */
                mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

                /* Update recovery */
                if (node->owner == health) {
                    if (rec_ret == 0) {
                        node->recover_cnt = 0U;
                        if (xhealth_tick_after(rec_now, node->last_feed)) {
                            node->last_feed = rec_now;
                        }
                        /* Preserve concurrent reports */
                        if (node->fail_cnt >= fail_cnt) {
                            node->fail_cnt -= fail_cnt;
                        } else {
                            node->fail_cnt = 0U;
                        }
                        hb_timeout = MR_FALSE;
                        faults &= (mr_uint8_t)(~MR_XHEALTH_FAULT_HEARTBEAT);

                        /* Re-evaluate node state */
                        if (node->fatal_latched) {
                            candidate = MR_XHEALTH_FATAL;
                            faults |= MR_XHEALTH_FAULT_REPORT;
                        } else if (node->fail_cnt >= config.fail_threshold) {
                            candidate = MR_XHEALTH_ERROR;
                            faults |= MR_XHEALTH_FAULT_REPORT;
                        } else if (node->fail_cnt > 0U) {
                            candidate = MR_XHEALTH_WARN;
                            faults |= MR_XHEALTH_FAULT_REPORT;
                        } else {
                            node->last_err = 0;
                            candidate = MR_XHEALTH_OK;
                            faults = MR_XHEALTH_FAULT_NONE;
                        }
                    } else {
                        node->recover_cnt++;
                        if ((node->recover_cnt >= config.max_recoveries)
                            && ((config.flags & MR_XHEALTH_FLAG_CRITICAL)
                                != 0U)) {
                            candidate = MR_XHEALTH_FATAL;
                        }
                    }
                }

                /* Unlock */
                mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
            } else if ((config.flags & MR_XHEALTH_FLAG_CRITICAL) != 0U) {
                candidate = MR_XHEALTH_FATAL;
            }
        }

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

        /* Commit node state */
        attached = (node->owner == health);
        if (attached) {
            if ((node->last_err == 0) && hb_timeout) {
                node->last_err = -MR_ETIMEDOUT;
            }
            node->fault_flags = faults;
            node->state = (mr_uint8_t)candidate;
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

        /* Check node attachment */
        if (!attached) {
            /* Put node reference */
            mr_xhealth_node_put(node);
            continue;
        }

        /* Notify node state */
        if ((candidate != old_state) && ops && ops->on_state_change) {
            ops->on_state_change(priv, node, old_state, candidate);
        }

        /* Aggregate system state */
        if (candidate > sys_state) {
            sys_state = candidate;
        }
        if ((candidate == MR_XHEALTH_FATAL) && (!culprit)) {
            culprit = mr_xhealth_node_get(node);
        }

        /* Put node reference */
        mr_xhealth_node_put(node);
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Commit system state */
    old_sys_state = (mr_xhealth_state_t)health->state;
    health->state = (mr_uint8_t)sys_state;
    health->poll_next = MR_NULL;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Notify system state */
    if ((sys_state != old_sys_state) && ops && ops->on_state_change) {
        ops->on_state_change(priv, MR_NULL, old_sys_state, sys_state);
    }

    /* Service xhealth */
    if (sys_state < MR_XHEALTH_FATAL) {
        if (ops && ops->wdt_feed) {
            ops->wdt_feed(priv);
        }
    } else if ((old_sys_state != MR_XHEALTH_FATAL) && ops && ops->on_fatal) {
        ops->on_fatal(priv, culprit);
    }

    /* Put culprit reference */
    if (culprit) {
        mr_xhealth_node_put(culprit);
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Clear polling state */
    health->polling = MR_FALSE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Put xhealth reference */
    mr_xhealth_put(health);
    return sys_state;
}

mr_xhealth_state_t mr_xhealth_get_state(const mr_xhealth_t *health) {
    /* Check parameter */
    MR_ASSERT((health != MR_NULL) && MR_OBJECT_IS_INITED(health));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(health, xhealth));
    return (mr_xhealth_state_t)health->state;
}

mr_xhealth_state_t mr_xhealth_node_get_state(const mr_xhealth_node_t *node) {
    /* Check parameter */
    MR_ASSERT((node != MR_NULL) && MR_OBJECT_IS_INITED(node));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(node, xhealth_node));
    return (mr_xhealth_state_t)node->state;
}

mr_err_t mr_xhealth_node_get_err(const mr_xhealth_node_t *node) {
    /* Check parameter */
    MR_ASSERT((node != MR_NULL) && MR_OBJECT_IS_INITED(node));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(node, xhealth_node));
    return node->last_err;
}

mr_err_t mr_xhealth_foreach(mr_xhealth_t *health, mr_xhealth_iter_t *iter,
                            void *param) {
    mr_xhealth_node_t *node;
    int mask, stop;

    /* Check parameter */
    MR_ASSERT((health != MR_NULL) && MR_OBJECT_IS_INITED(health));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(health, xhealth));
    MR_ASSERT(iter != MR_NULL);

    /* Get xhealth reference */
    if (!mr_xhealth_get(health)) {
        return -MR_EINVAL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Check iteration state */
    if (health->iter_next) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

        /* Put xhealth reference */
        mr_xhealth_put(health);
        return -MR_EBUSY;
    }

    /* Start iteration */
    health->iter_next = health->nodes.next;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Iterate nodes */
    stop = 0;
    while (stop == 0) {
        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

        /* Get iteration node */
        if ((!health->iter_next) || (health->iter_next == &health->nodes)) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
            break;
        }
        node = MR_LIST_ENTRY(health->iter_next, mr_xhealth_node_t, list);
        health->iter_next = node->list.next;

        /* Get node reference */
        if (!mr_xhealth_node_get(node)) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);
            continue;
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

        /* Call iterator */
        stop = iter(node, param);

        /* Put node reference */
        mr_xhealth_node_put(node);
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xhealth_lock);

    /* Clear iteration state */
    health->iter_next = MR_NULL;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xhealth_lock, mask);

    /* Put xhealth reference */
    mr_xhealth_put(health);
    return 0;
}

const char *mr_xhealth_state_name(mr_xhealth_state_t state) {
    /* Get state name */
    switch (state) {
        case MR_XHEALTH_OK:
            return "OK";
        case MR_XHEALTH_WARN:
            return "WARN";
        case MR_XHEALTH_ERROR:
            return "ERROR";
        case MR_XHEALTH_FATAL:
            return "FATAL";
        default:
            return "UNKNOWN";
    }
}
#endif /* defined(MR_USE_MODULE_XHEALTH) */
