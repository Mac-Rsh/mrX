/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/modules/xrpc/mr_xrpc.h>
#if defined(MR_USE_MODULE_XRPC)
#include <mrX/kernel/mr_initcall.h>
#include <mrX/libc/mr_malloc.h>
#include <mrX/libc/mr_string.h>

/* Xrpc clazzes(static & dynamic) */
static void xrpc_statik_release(mr_object_t *obj);
static void xrpc_dynamic_release(mr_object_t *obj);
MR_CLAZZES_DEFINE(xrpc, xrpc_statik_release, xrpc_dynamic_release, MR_NULL);

/* Xrpc session operations */
static void xrpc_session_queue_response(mr_xrpc_session_t *session,
                                        mr_err_t result, void *owner);
static void xrpc_session_release(mr_xrpc_session_t *session, void *owner);
static const mr_xrpc_session_ops_t __xrpc_session_ops = {
    .complete = xrpc_session_queue_response,
    .release = xrpc_session_release,
};

/* Xrpc call section */
__MR_XRPC_EXPORT(start, MR_NULL, MR_NULL, MR_NULL, 0U, 0U, 0U, 0U, 0U, "0.end");
__MR_XRPC_EXPORT(end, MR_NULL, MR_NULL, MR_NULL, 0U, 0U, 0U, 0U, 0U, "8.end");

/* Xrpc wire format definition */
#define XRPC_SYNC_HEADER_MARKER_0       ('M')
#define XRPC_SYNC_HEADER_MARKER_1       ('R')
#define XRPC_FRAME_VERSION              (1U)
#define XRPC_CHECKSUM_SIZE              (2U)
#define XRPC_CALL_ID(_service, _method)                                        \
    ((mr_uint32_t)(_service) << 16U | (_method))

/* Xrpc session flags definition */
#define XRPC_SESSION_FLAG_REMOTE        (1U << 0U)
#define XRPC_SESSION_FLAG_BUSY          (1U << 1U)
#define XRPC_SESSION_FLAG_CANCELLED     (1U << 2U)
#define XRPC_SESSION_FLAG_OWN_REQ       (1U << 3U)
#define XRPC_SESSION_FLAG_OWN_RESP      (1U << 4U)

/* Xrpc subscription flags definition */
#define XRPC_SUB_BIT_EXTERNAL           (1U << 0U)
#define XRPC_SUB_BIT_CANCELLED          (1U << 1U)

/* Xrpc pool block definition */
#define XRPC_POOL_ALIGN                 (8U)
#define XRPC_POOL_ALIGN_UP(_n)                                                 \
    (((_n) + (XRPC_POOL_ALIGN - 1U)) & ~(XRPC_POOL_ALIGN - 1U))
#define XRPC_POOL_FLAG_USED             (1U << 0U)
#define XRPC_POOL_SIZE_MASK             (~XRPC_POOL_FLAG_USED)

/* Xrpc call table */
#if !defined(MR_CFG_XRPC_CALL_BUCKET_NUM)
#define MR_CFG_XRPC_CALL_BUCKET_NUM     (16U)
#endif /* !defined(MR_CFG_XRPC_CALL_BUCKET_NUM) */
static mr_list_t __xrpc_call_table_buckets[MR_CFG_XRPC_CALL_BUCKET_NUM];
static mr_hashmap_t __xrpc_call_table;

/* Xrpc pool block type */
typedef struct xrpc_pool_block {
    mr_uint32_t meta;
    mr_uint32_t reserved;
} xrpc_pool_block_t;

static void xrpc_pool_init(mr_xrpc_t *xrpc) {
    xrpc_pool_block_t *head;

    /* Init pool accounting */
    xrpc->pool.size = (mr_uint32_t)sizeof(xrpc->pool.buf);
    xrpc->pool.used = 0U;

    /* Init first free block */
    head = (xrpc_pool_block_t *)xrpc->pool.buf;
    head->meta = xrpc->pool.size;
    head->reserved = 0U;
}

static void xrpc_session_init(mr_xrpc_t *xrpc) {
    mr_xrpc_session_t *session;
    mr_uint32_t i;

    /* Init session queues */
    mr_list_init(&xrpc->session_pending);
    mr_list_init(&xrpc->session_free);

    /* Add free session slots */
    for (i = 0U; i < MR_ARRAY_SIZE(xrpc->sessions); i++) {
        session = &xrpc->sessions[i];
        mr_xrpc_session_init(session, &__xrpc_session_ops, MR_NULL);
        mr_list_add(&xrpc->session_free, &session->list);
    }
}

static void xrpc_recv_init(mr_xrpc_t *xrpc) {
    /* Init receive FIFO */
    mr_fifo_init(&xrpc->recv.fifo, xrpc->recv.buf, sizeof(xrpc->recv.buf), 1U);

    /* Reset receive progress */
    xrpc->recv.state = MR_XRPC_RECV_STATE_SYNC;
    xrpc->recv.session = MR_NULL;
    xrpc->recv.off = 0U;
}

static void xrpc_send_init(mr_xrpc_t *xrpc) {
    /* Init send state */
    mr_list_init(&xrpc->send.ready);
    xrpc->send.session = MR_NULL;
    xrpc->send.xfer.size = 0U;
    xrpc->send.xfer.off = 0U;
    mr_atomic_init(&xrpc->send.running, MR_FALSE);
}

#if defined(MR_USE_MODULE_XRPC_HOOK)
static void xrpc_hook_init(mr_xrpc_t *xrpc) {
    mr_uint32_t i;

    /* Init xrpc hook */
    for (i = 0U; i < MR_ARRAY_SIZE(xrpc->depth); i++) {
        mr_atomic_init(&xrpc->depth[i], 0);
    }
    xrpc->hook = MR_NULL;
}

static void xrpc_executor_wakeup(mr_xrpc_t *xrpc, mr_xrpc_event_t event) {
    const mr_xrpc_hook_t *hook;
    mr_atomic_t last;

    /* Coalesce wakeups */
    last = mr_atomic_fetch_add(&xrpc->depth[event], 1);
    if (last != 0) {
        return;
    }

    /* Wake the executor */
    hook = xrpc->hook;
    if (hook && hook->wakeup) {
        hook->wakeup(xrpc, event, hook->param);
    }
}
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

static void xrpc_subs_timer_entry(mr_timer_t *timer, void *param) {
    mr_tick_t tickless, tick, timer_tick;
    mr_xrpc_sub_t *sub;
#if defined(MR_USE_MODULE_XRPC_HOOK)
    mr_bool_t ready;
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    mr_xrpc_t *xrpc;
    int mask;

    /* Get xrpc reference */
    xrpc = mr_xrpc_get(param);
    if (!xrpc) {
        /* Delete timer */
        mr_timer_del(timer);
        return;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Find due subscriptions */
    tickless = 0U;
#if defined(MR_USE_MODULE_XRPC_HOOK)
    ready = MR_FALSE;
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    for (tick = mr_clock_tick(); !mr_list_is_empty(&xrpc->subs.tlist);) {
        sub = MR_LIST_ENTRY(xrpc->subs.tlist.next, mr_xrpc_sub_t, list);

        /* Check deadline */
        if ((tick - sub->deadline) >= (MR_TICK_MAX / 2U)) {
            tickless = sub->deadline - tick;
            break;
        }

        /* Queue subscription */
        mr_list_move(&sub->list, &xrpc->subs.list);
#if defined(MR_USE_MODULE_XRPC_HOOK)
        ready = MR_TRUE;
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    }

    /* Schedule next deadline */
    timer_tick = mr_timer_tick(&xrpc->subs.timer) & (~MR_TIMER_PERIODIC);
    if ((tickless != 0U) && (tickless != timer_tick)) {
        mr_timer_tick_set(&xrpc->subs.timer, tickless | MR_TIMER_PERIODIC);
        mr_timer_start(&xrpc->subs.timer);
    } else if (mr_list_is_empty(&xrpc->subs.tlist)) {
        mr_timer_stop(&xrpc->subs.timer);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Wake subscription poller */
    if (ready) {
        xrpc_executor_wakeup(xrpc, MR_XRPC_EVENT_POLL);
    }
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

    /* Put xrpc reference */
    mr_xrpc_put(xrpc);
}

static mr_err_t xrpc_subs_init(mr_xrpc_t *xrpc) {
#if (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U)
    mr_uint32_t i;
#endif /* (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U) */
    mr_err_t ret;

    /* Init subscription timer */
    ret = mr_timer_init(&xrpc->subs.timer, xrpc_subs_timer_entry, xrpc, 1U);
    if (ret != 0) {
        return ret;
    }

#if (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U)
    /* Init subscription slots */
    for (i = 0U; i < MR_ARRAY_SIZE(xrpc->subs.slots); i++) {
        mr_memset(&xrpc->subs.slots[i], 0, sizeof(xrpc->subs.slots[i]));
        xrpc->subs.slots[i].state = MR_XRPC_SUB_STATE_FREE;
        mr_list_init(&xrpc->subs.slots[i].list);
    }
#endif /* (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U) */

    /* Init subscription queues */
    mr_list_init(&xrpc->subs.tlist);
    mr_list_init(&xrpc->subs.list);
    return 0;
}

static void xrpc_pool_free(mr_xrpc_t *xrpc, void *ptr) {
    xrpc_pool_block_t *blk, *cur, *next;
    mr_uint32_t off, bsize, csize;
    mr_uint8_t *base;

    /* Check buffer */
    if (!ptr) {
        return;
    }

    /* Mark block free */
    blk = (xrpc_pool_block_t *)((mr_uint8_t *)ptr - sizeof(xrpc_pool_block_t));
    bsize = blk->meta & XRPC_POOL_SIZE_MASK;
    blk->meta = bsize;
    xrpc->pool.used -= bsize;

    /* Coalesce free blocks */
    base = (mr_uint8_t *)xrpc->pool.buf;
    for (off = 0U; off < xrpc->pool.size;) {
        cur = (xrpc_pool_block_t *)(base + off);
        csize = cur->meta & XRPC_POOL_SIZE_MASK;
        if ((cur->meta & XRPC_POOL_FLAG_USED) == 0U) {
            while ((off + csize) < xrpc->pool.size) {
                next = (xrpc_pool_block_t *)(base + off + csize);
                if ((next->meta & XRPC_POOL_FLAG_USED) != 0U) {
                    break;
                }
                csize += next->meta & XRPC_POOL_SIZE_MASK;
                cur->meta = csize;
            }
        }
        off += csize;
    }
}

static void xrpc_subs_release(mr_xrpc_t *xrpc, mr_xrpc_sub_t *sub) {
    /* Unlink the subscription */
    mr_list_del(&sub->list);

    /* Free request buffer */
    if (((sub->bits & XRPC_SUB_BIT_EXTERNAL) == 0U) && sub->req_payload) {
        xrpc_pool_free(xrpc, sub->req_payload);
    }

    /* Reset subscription slot */
    sub->call = MR_NULL;
    sub->session = MR_NULL;
    sub->req_payload = MR_NULL;
    sub->deadline = 0U;
    sub->session_id = 0U;
    sub->subscribe = 0U;
    sub->flags = 0U;
    sub->state = MR_XRPC_SUB_STATE_FREE;
    sub->bits = 0U;
}

static void xrpc_subs_del(mr_xrpc_t *xrpc) {
#if (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U)
    mr_uint32_t i;
#endif /* (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U) */
    int mask;

    /* Delete subscription timer */
    mr_timer_del(&xrpc->subs.timer);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Release subscription slots */
#if (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U)
    for (i = 0U; i < MR_ARRAY_SIZE(xrpc->subs.slots); i++) {
        if (xrpc->subs.slots[i].state != MR_XRPC_SUB_STATE_FREE) {
            xrpc_subs_release(xrpc, &xrpc->subs.slots[i]);
        }
    }
#endif /* (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U) */

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
}

static mr_err_t xrpc_init(mr_xrpc_t *xrpc, const mr_clazz_t *clazz,
                          const mr_xrpc_ops_t *ops, void *priv) {
    mr_err_t ret;

    /* Init synchronization */
    mr_spinlock_init(&xrpc->lock);
    mr_atomic_init(&xrpc->dying, MR_FALSE);

    /* Set access policy */
    xrpc->access = ops ? MR_XRPC_CALL_PUBLIC : MR_XRPC_CALL_LOCAL;

    /* Init session and I/O */
    xrpc_pool_init(xrpc);
    xrpc_session_init(xrpc);
    xrpc_recv_init(xrpc);
    xrpc_send_init(xrpc);
    xrpc->ops = ops;
    xrpc->priv = priv;
#if defined(MR_USE_MODULE_XRPC_HOOK)
    xrpc_hook_init(xrpc);
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

    /* Init subscriptions */
    ret = xrpc_subs_init(xrpc);
    if (ret != 0) {
        return ret;
    }

    /* Init object */
    ret = mr_object_init((mr_object_t *)xrpc, clazz);
    if (ret != 0) {
        xrpc_subs_del(xrpc);
        return ret;
    }
    return 0;
}

mr_err_t mr_xrpc_init(mr_xrpc_t *xrpc, const mr_xrpc_ops_t *ops, void *priv) {
    const mr_clazz_t *clazz = MR_CLAZZES_STATIK(xrpc);

    /* Check parameter */
    MR_ASSERT(xrpc != MR_NULL);
    MR_ASSERT((ops == MR_NULL) || (ops->send != MR_NULL));

    /* Init xrpc */
    return xrpc_init(xrpc, clazz, ops, priv);
}

mr_xrpc_t *mr_xrpc_create(const mr_xrpc_ops_t *ops, void *priv) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(xrpc);
    mr_xrpc_t *xrpc;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((ops == MR_NULL) || (ops->send != MR_NULL));

    /* Create xrpc */
    xrpc = mr_malloc(sizeof(mr_xrpc_t));
    if (!xrpc) {
        return MR_NULL;
    }

    /* Init xrpc */
    ret = xrpc_init(xrpc, clazz, ops, priv);
    if (ret != 0) {
        mr_free(xrpc);
        return MR_NULL;
    }
    return xrpc;
}

static mr_tick_t xrpc_subs_period(mr_uint32_t subscribe) {
    mr_uint32_t msec;
    mr_tick_t period;

    /* Get subscription period */
    msec = subscribe & (~MR_XRPC_SUBSCRIBE_CONTINUOUS);
    if (msec == 0U) {
        return 0U;
    }
    period = MR_TICK_MSEC(msec);
    return (period > 0U) ? period : 1U;
}

static mr_bool_t xrpc_subs_rearm(mr_xrpc_t *xrpc, mr_xrpc_sub_t *sub,
                                 mr_bool_t repoll) {
    mr_xrpc_sub_t *current;
    mr_tick_t period;
    mr_list_t *l;

    /* Requeue subscription */
    sub->state = MR_XRPC_SUB_STATE_WAITING;
    if (repoll) {
        mr_list_move(&sub->list, &xrpc->subs.list);
        return MR_TRUE;
    }

    /* Calculate next deadline */
    period = xrpc_subs_period(sub->subscribe);
    sub->deadline = mr_clock_tick() + period;

    /* Insert by deadline */
    MR_LIST_FOR_EACH(l, &xrpc->subs.tlist) {
        current = MR_LIST_ENTRY(l, mr_xrpc_sub_t, list);
        if ((sub->deadline - current->deadline) < (MR_TICK_MAX / 2U)) {
            continue;
        }
        break;
    }
    mr_list_move(&sub->list, l);

    /* Update subscription timer */
    if (&sub->list == xrpc->subs.tlist.next) {
        period = sub->deadline - mr_clock_tick();
        if ((period == 0U) || (period >= (MR_TICK_MAX / 2U))) {
            period = 1U;
        }
        mr_timer_tick_set(&xrpc->subs.timer, period | MR_TIMER_PERIODIC);
        mr_timer_start(&xrpc->subs.timer);
    }
    return MR_FALSE;
}

static mr_bool_t xrpc_subs_step_done(mr_xrpc_t *xrpc,
                                     mr_xrpc_session_t *session,
                                     mr_bool_t empty_stream, mr_bool_t failed,
                                     mr_bool_t *wake_poll) {
    mr_xrpc_sub_t *sub;
    mr_bool_t repoll;

    /* Check subscription */
    *wake_poll = MR_FALSE;
    sub = session->sub;
    if (!sub) {
        return MR_FALSE;
    }

    /* Check subscription state */
    if (((sub->bits & XRPC_SUB_BIT_CANCELLED) != 0U)
        || ((session->flags & XRPC_SESSION_FLAG_CANCELLED) != 0U)
        || mr_atomic_load(&xrpc->dying)
        || failed) {
        xrpc_subs_release(xrpc, sub);
        session->sub = MR_NULL;
        return MR_FALSE;
    }

    /* Rearm subscription */
    repoll = ((sub->subscribe & MR_XRPC_SUBSCRIBE_CONTINUOUS) != 0U)
          && (!empty_stream);
    *wake_poll = xrpc_subs_rearm(xrpc, sub, repoll);
    if ((sub->bits & XRPC_SUB_BIT_EXTERNAL) == 0U) {
        sub->session = MR_NULL;
        session->sub = MR_NULL;
    }
    return MR_TRUE;
}

/* Called with xrpc->lock held and returns with it held. BUSY pins session
 * storage while the completion callback may re-enter xrpc APIs. */
static void xrpc_session_deliver(mr_xrpc_session_t *session, int *mask,
                                 mr_bool_t *wake_poll) {
    mr_err_t result;
    mr_xrpc_t *xrpc;

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Rearm empty stream */
    if ((session->request.type == MR_XRPC_MSG_STREAM) && (session->result == 0)
        && (session->response.size == 0U)) {
        if (xrpc_subs_step_done(xrpc, session, MR_TRUE, MR_FALSE, wake_poll)
            && ((session->flags & XRPC_SESSION_FLAG_REMOTE) == 0U)) {
            session->state = MR_XRPC_SESSION_STATE_PENDING;
        } else {
            session->state = MR_XRPC_SESSION_STATE_DONE;
        }
        return;
    }

    /* Check cancellation */
    if (((session->flags & XRPC_SESSION_FLAG_CANCELLED) != 0U)
        || mr_atomic_load(&xrpc->dying)) {
        return;
    }

    /* Pin session */
    result = session->result;
    session->flags |= XRPC_SESSION_FLAG_BUSY;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, *mask);

    /* Deliver result */
    session->ops->complete(session, result, session->owner);

    /* Lock */
    *mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Unpin session */
    session->flags &= (mr_uint8_t)(~XRPC_SESSION_FLAG_BUSY);
    if (session->request.type == MR_XRPC_MSG_ONEWAY) {
        session->state = MR_XRPC_SESSION_STATE_DONE;
    }
}

/* READY sessions may invoke completion; DONE sessions detach for release.
 * BUSY defers both paths until the current callback/dispatch unwinds. */
static void xrpc_session_progress(mr_xrpc_session_t *session) {
    mr_bool_t wake_poll, release, failed;
    mr_xrpc_t *xrpc;
    int mask;

    /* Init progress state */
    xrpc = session->xrpc;
    wake_poll = MR_FALSE;
    release = MR_FALSE;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Check session state */
    if (((session->state != MR_XRPC_SESSION_STATE_READY)
         && (session->state != MR_XRPC_SESSION_STATE_DONE))
        || ((session->flags & XRPC_SESSION_FLAG_BUSY) != 0U)) {
        goto _exit;
    }

    /* Deliver pending result */
    if (session->state == MR_XRPC_SESSION_STATE_READY) {
        xrpc_session_deliver(session, &mask, &wake_poll);
    }

    /* Check terminal state */
    if (((session->flags & XRPC_SESSION_FLAG_CANCELLED) != 0U)
        || mr_atomic_load(&xrpc->dying)) {
        session->state = MR_XRPC_SESSION_STATE_DONE;
    }
    if (session->state != MR_XRPC_SESSION_STATE_DONE) {
        goto _exit;
    }

    /* Complete subscription round */
    if (session->sub) {
        failed = (session->result < 0)
              || ((session->flags & XRPC_SESSION_FLAG_CANCELLED) != 0U);
        xrpc_subs_step_done(xrpc, session, MR_FALSE, failed, &wake_poll);
    }

    /* Claim final release */
    mr_list_del(&session->list);
    session->state = MR_XRPC_SESSION_STATE_RELEASING;
    release = MR_TRUE;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Wake subscription poller */
    if (wake_poll) {
        xrpc_executor_wakeup(xrpc, MR_XRPC_EVENT_POLL);
    }
#else
    MR_IGNORE(wake_poll);
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

    /* Release session */
    if (release) {
        session->ops->release(session, session->owner);
        mr_xrpc_put(xrpc);
    }
}

static void xrpc_session_queue_release(mr_xrpc_t *xrpc, mr_list_t *queue) {
    mr_xrpc_session_t *session;
    int mask;

    /* Drain queued sessions */
    while (1) {
        /* Lock */
        mask = mr_spinlock_lock_irqsave(&xrpc->lock);

        /* Check queue state */
        if (mr_list_is_empty(queue)) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
            break;
        }

        /* Cancel queued session */
        session = MR_LIST_ENTRY(queue->next, mr_xrpc_session_t, list);
        mr_list_del(&session->list);
        session->flags |= XRPC_SESSION_FLAG_CANCELLED;
        session->state = MR_XRPC_SESSION_STATE_DONE;

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

        /* Release session */
        xrpc_session_progress(session);
    }
}

static mr_xrpc_session_t *xrpc_send_detach(mr_xrpc_t *xrpc,
                                           mr_bool_t cancelled) {
    mr_xrpc_session_t *session;

    /* Detach active session */
    session = xrpc->send.session;
    if (session) {
        xrpc->send.session = MR_NULL;
        if (cancelled) {
            session->flags |= XRPC_SESSION_FLAG_CANCELLED;
        }
        session->state = MR_XRPC_SESSION_STATE_DONE;
    }
    return session;
}

mr_err_t mr_xrpc_del(mr_xrpc_t *xrpc) {
    mr_xrpc_session_t *recv_session;
    mr_xrpc_session_t *send_session;
#if (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U)
    mr_xrpc_session_t *ext_session;
    mr_xrpc_sub_t *sub;
    mr_uint32_t i;
#endif /* (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U) */
    int mask;

    /* Check parameter */
    MR_ASSERT((xrpc != MR_NULL) && MR_OBJECT_IS_INITED(xrpc));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xrpc, xrpc));

    /* Stop accepting work */
    mr_atomic_store(&xrpc->dying, MR_TRUE);

    /* Release queued sessions */
    xrpc_session_queue_release(xrpc, &xrpc->session_pending);
    xrpc_session_queue_release(xrpc, &xrpc->send.ready);

#if (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U)
    /* Cancel subscriptions */
    for (i = 0U; i < MR_ARRAY_SIZE(xrpc->subs.slots); i++) {
        ext_session = MR_NULL;

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&xrpc->lock);

        /* Check subscription state */
        sub = &xrpc->subs.slots[i];
        if (sub->state == MR_XRPC_SUB_STATE_WAITING) {
            if (((sub->bits & XRPC_SUB_BIT_EXTERNAL) != 0U) && sub->session) {
                ext_session = sub->session;
                ext_session->sub = MR_NULL;
                ext_session->flags |= XRPC_SESSION_FLAG_CANCELLED;
                ext_session->state = MR_XRPC_SESSION_STATE_DONE;
            }
            xrpc_subs_release(xrpc, sub);
        } else if (sub->state == MR_XRPC_SUB_STATE_INFLIGHT) {
            sub->bits |= XRPC_SUB_BIT_CANCELLED;
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

        /* Release external session */
        if (ext_session) {
            xrpc_session_progress(ext_session);
        }
    }
#endif /* (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U) */

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Cancel receive session */
    xrpc->recv.state = MR_XRPC_RECV_STATE_SYNC;
    recv_session = xrpc->recv.session;
    xrpc->recv.session = MR_NULL;
    if (recv_session) {
        recv_session->flags |= XRPC_SESSION_FLAG_CANCELLED;
        recv_session->state = MR_XRPC_SESSION_STATE_DONE;
    }

    /* A running sender keeps its session until it drops send.running. */
    send_session = MR_NULL;
    if (!mr_atomic_load(&xrpc->send.running)) {
        send_session = xrpc_send_detach(xrpc, MR_TRUE);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Release receive session */
    if (recv_session) {
        xrpc_session_progress(recv_session);
    }

    /* Release send session */
    if (send_session) {
        xrpc_session_progress(send_session);
    }

    /* Delete object */
    mr_object_del((mr_object_t *)xrpc);
    return 0;
}

mr_ssize_t mr_xrpc_input(mr_xrpc_t *xrpc, const void *data, mr_uint32_t size) {
    mr_uint32_t written;

    /* Check parameter */
    MR_ASSERT((xrpc != MR_NULL) && MR_OBJECT_IS_INITED(xrpc));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xrpc, xrpc));
    MR_ASSERT((data != MR_NULL) || (size == 0U));

    /* Check whether xrpc is dying */
    if (mr_atomic_load(&xrpc->dying)) {
        return -MR_ENOENT;
    }

    /* Ignore empty input */
    if (size == 0U) {
        return 0;
    }

    /* Check transport */
    if (!xrpc->ops) {
        return -MR_ENOSYS;
    }

    /* Check FIFO capacity */
    if (mr_fifo_avail(&xrpc->recv.fifo) < size) {
        return -MR_EAGAIN;
    }

    /* Commit input */
    written = mr_fifo_write(&xrpc->recv.fifo, data, size);

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Wake the executor */
    xrpc_executor_wakeup(xrpc, MR_XRPC_EVENT_EXECUTE);
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    return (mr_ssize_t)written;
}

mr_err_t mr_xrpc_submit(mr_xrpc_t *xrpc, mr_xrpc_session_t *session) {
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((xrpc != MR_NULL) && MR_OBJECT_IS_INITED(xrpc));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xrpc, xrpc));
    MR_ASSERT(session != MR_NULL);

    /* Get xrpc reference */
    if (!mr_xrpc_get(xrpc)) {
        return -MR_ENOENT;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Check whether xrpc is dying */
    if (mr_atomic_load(&xrpc->dying)) {
        ret = -MR_ENOENT;
        goto _exit;
    }

    /* Check session state */
    if ((session->xrpc != MR_NULL) || (!mr_list_is_empty(&session->list))
        || (session->state != MR_XRPC_SESSION_STATE_FREE)) {
        ret = -MR_EINVAL;
        goto _exit;
    }

    /* Check request */
    if (((session->request.size > 0U)
         && ((session->request.payload == MR_NULL)
             || (session->request.size > session->request.capacity)))
        || ((session->request.type != MR_XRPC_MSG_SUBSCRIBE)
            && (session->request.type != MR_XRPC_MSG_ONEWAY)
            && (session->request.type != MR_XRPC_MSG_REQUEST))) {
        ret = -MR_EINVAL;
        goto _exit;
    }

    /* Submit local session */
    session->call = MR_NULL;
    session->sub = MR_NULL;
    session->response.size = 0U;
    session->result = 0;
    session->flags = 0U;
    mr_list_add(&xrpc->session_pending, &session->list);
    session->state = MR_XRPC_SESSION_STATE_PENDING;
    session->xrpc = xrpc;
    ret = 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Put xrpc reference */
    if (ret != 0) {
        mr_xrpc_put(xrpc);
        return ret;
    }

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Wake the executor */
    xrpc_executor_wakeup(xrpc, MR_XRPC_EVENT_EXECUTE);
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    return 0;
}

static mr_uint16_t xrpc_frame_fletcher16(const void *data, mr_uint32_t size) {
    mr_uint32_t sum1, sum2, n, x;
    const mr_uint8_t *bytes;

    /* Calculate Fletcher-16 */
    bytes = data;
    sum1 = 0U;
    sum2 = 0U;
    while (size != 0U) {
        /* Accumulate chunk */
        n = size;
        if (n > 32U) {
            n = 32U;
        }
        size -= n;
        while (n != 0U) {
            sum1 += *bytes++;
            sum2 += sum1;
            n--;
        }
        /* Reduce sums */
        x = (sum1 & 0xffU) + (sum1 >> 8U);
        x = (x & 0xffU) + (x >> 8U);
        if (x >= 255U) {
            x -= 255U;
        }
        sum1 = x;
        x = (sum2 & 0xffU) + (sum2 >> 8U);
        x = (x & 0xffU) + (x >> 8U);
        if (x >= 255U) {
            x -= 255U;
        }
        sum2 = x;
    }
    return (mr_uint16_t)((sum2 << 8U) | sum1);
}

MR_INLINE void *xrpc_session_resp_pool(const mr_xrpc_session_t *session) {
    return (mr_uint8_t *)session->response.payload - sizeof(mr_xrpc_frame_t);
}

/* Payload responses reserve frame-header space before response.payload; empty
 * responses use the sender-owned scratch frame instead. */
MR_INLINE mr_uint8_t *xrpc_send_buffer(mr_xrpc_t *xrpc,
                                       const mr_xrpc_session_t *session) {
    if ((session->response.size > 0U)
        && ((session->flags & XRPC_SESSION_FLAG_OWN_RESP) != 0U)) {
        return (mr_uint8_t *)xrpc_session_resp_pool(session);
    }
    return xrpc->send.frame;
}

/* Caller owns send.running, making shared send.frame safe here. Frame encoding
 * therefore happens only after a session is dequeued. */
static void xrpc_send_encode_frame(mr_xrpc_t *xrpc,
                                   mr_xrpc_session_t *session) {
    mr_uint32_t payload_size;
    mr_xrpc_msg_type_t type;
    mr_uint16_t checksum;
    mr_xrpc_frame_t wire;
    mr_uint8_t *buf;

    /* Get payload size */
    payload_size = session->response.size;

    /* Select frame type */
    if ((session->request.type == MR_XRPC_MSG_STREAM)
        && (session->result >= 0)) {
        type = MR_XRPC_MSG_STREAM;
    } else {
        type = MR_XRPC_MSG_RESPONSE;
    }

    /* Encode frame header */
    wire.header[0] = XRPC_SYNC_HEADER_MARKER_0;
    wire.header[1] = XRPC_SYNC_HEADER_MARKER_1;
    wire.version = XRPC_FRAME_VERSION;
    wire.type = (mr_uint8_t)type;
    wire.flags = MR_XRPC_LE16(session->request.flags);
    wire.hdr_checksum = 0U;
    wire.session = MR_XRPC_LE32(session->request.session);
    wire.service = MR_XRPC_LE16(session->request.service);
    wire.method = MR_XRPC_LE16(session->request.method);
    wire.payload_size = MR_XRPC_LE32(payload_size);
    wire.value.result = (mr_int32_t)MR_XRPC_LE32((mr_uint32_t)session->result);
    wire.hdr_checksum
        = MR_XRPC_LE16(xrpc_frame_fletcher16(&wire, sizeof(wire)));

    /* Build send buffer */
    buf = xrpc_send_buffer(xrpc, session);
    mr_memcpy(buf, &wire, sizeof(wire));
    xrpc->send.xfer.size = (mr_uint32_t)sizeof(wire) + payload_size;

    /* Encode payload checksum */
    if (session->request.flags & MR_XRPC_FRAME_FLAG_CHECKSUM) {
        checksum = MR_XRPC_LE16(
            xrpc_frame_fletcher16(session->response.payload, payload_size));
        mr_memcpy(buf + xrpc->send.xfer.size, &checksum, sizeof(checksum));
        xrpc->send.xfer.size += XRPC_CHECKSUM_SIZE;
    }
    xrpc->send.xfer.off = 0U;
}

/* Caller owns send.running. Complete sessions outside xrpc->lock. */
static mr_err_t xrpc_send_next(mr_xrpc_t *xrpc, mr_xrpc_session_t **active) {
    mr_xrpc_session_t *finished, *session;
    mr_bool_t encode;
    mr_err_t ret;
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Select next session */
    finished = MR_NULL;
    encode = MR_FALSE;
    if (mr_atomic_load(&xrpc->dying)) {
        finished = xrpc_send_detach(xrpc, MR_TRUE);
        ret = -MR_ENOENT;
    } else {
        if (xrpc->send.session
            && (xrpc->send.xfer.off == xrpc->send.xfer.size)) {
            finished = xrpc_send_detach(xrpc, MR_FALSE);
        }
        if ((!mr_list_is_empty(&xrpc->send.ready)) && (!xrpc->send.session)) {
            session
                = MR_LIST_ENTRY(xrpc->send.ready.next, mr_xrpc_session_t, list);
            session->state = MR_XRPC_SESSION_STATE_SENDING;
            mr_list_del(&session->list);
            xrpc->send.session = session;
            encode = MR_TRUE;
        }
        ret = 0;
    }
    session = xrpc->send.session;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Complete previous session */
    if (finished) {
        xrpc_session_progress(finished);
    }

    /* Encode response */
    if (encode) {
        xrpc_send_encode_frame(xrpc, session);
    }
    *active = session;
    return ret;
}

static mr_err_t xrpc_send_bytes(mr_xrpc_t *xrpc, mr_xrpc_session_t *session) {
    mr_uint32_t remain;
    mr_uint8_t *buf;
    mr_ssize_t sent;

    /* Get send buffer */
    buf = xrpc_send_buffer(xrpc, session) + xrpc->send.xfer.off;
    remain = xrpc->send.xfer.size - xrpc->send.xfer.off;

    /* Send data */
    sent = xrpc->ops->send(xrpc->priv, buf, remain);
    if (sent <= 0) {
        return (sent < 0) ? (mr_err_t)sent : -MR_EAGAIN;
    }
    if ((mr_uint64_t)sent > remain) {
        return -MR_EIO;
    }
    xrpc->send.xfer.off += (mr_uint32_t)sent;
    return 0;
}

/* send.running serializes shared frame/cursor state and rejects concurrent
 * sender entry. Transport callbacks run without xrpc->lock. */
static mr_err_t xrpc_send_execute(mr_xrpc_t *xrpc, mr_bool_t flush) {
    mr_xrpc_session_t *finished, *session;
    mr_err_t flush_ret, ret;
    int mask;

    /* Check transport */
    if (!xrpc->ops) {
        return 0;
    }

    /* Acquire sender */
    if (mr_atomic_exchange(&xrpc->send.running, MR_TRUE)) {
        return 0;
    }

    /* Process send queue */
    while (1) {
        ret = xrpc_send_next(xrpc, &session);
        if (ret < 0) {
            break;
        }
        if (session) {
            ret = xrpc_send_bytes(xrpc, session);
            if (ret < 0) {
                break;
            }
            continue;
        }

        /* Flush transport */
        ret = (flush && xrpc->ops->flush) ? xrpc->ops->flush(xrpc->priv) : 0;

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&xrpc->lock);

        /* Check send queue */
        if ((ret < 0) || mr_list_is_empty(&xrpc->send.ready)) {
            mr_atomic_store(&xrpc->send.running, MR_FALSE);

            /* Unlock */
            mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
            return ret;
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
    }

    /* Flush blocked transport */
    if ((ret == -MR_EAGAIN) && flush && xrpc->ops->flush) {
        flush_ret = xrpc->ops->flush(xrpc->priv);
        if (flush_ret < 0) {
            ret = flush_ret;
        }
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Cancel active session */
    finished = MR_NULL;
    if (mr_atomic_load(&xrpc->dying) && xrpc->send.session) {
        finished = xrpc_send_detach(xrpc, MR_TRUE);
        ret = -MR_ENOENT;
    }

    /* Release sender */
    mr_atomic_store(&xrpc->send.running, MR_FALSE);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Complete cancelled session */
    if (finished) {
        xrpc_session_progress(finished);
    }
    return ret;
}

static const mr_xrpc_call_t *xrpc_call_find(mr_uint32_t call_id) {
    mr_hashnode_t *node;

    /* Find xrpc call by ID */
    node = mr_hashmap_find(&__xrpc_call_table, call_id);
    return node ? (const mr_xrpc_call_t *)mr_hashnode_value(node) : MR_NULL;
}

MR_INLINE mr_uint16_t xrpc_session_origin(const mr_xrpc_session_t *session) {
    return (session->flags & XRPC_SESSION_FLAG_REMOTE) ? MR_XRPC_CALL_REMOTE
                                                       : MR_XRPC_CALL_LOCAL;
}

static mr_bool_t xrpc_call_allowed(const mr_xrpc_t *xrpc,
                                   const mr_xrpc_call_t *call,
                                   mr_uint16_t origin) {
    return (call != MR_NULL) && ((call->flags & origin & xrpc->access) != 0U);
}

static mr_err_t xrpc_session_decode_request(mr_xrpc_session_t *session) {
    mr_uint16_t origin;
    mr_uint32_t id;

    /* Check decode requirement */
    if ((session->request.type == MR_XRPC_MSG_UNSUBSCRIBE)
        || (session->request.type == MR_XRPC_MSG_STREAM)) {
        return 0;
    }

    /* Look up method */
    if (!session->call) {
        id = XRPC_CALL_ID(session->request.service, session->request.method);
        session->call = xrpc_call_find(id);
    }
    origin = xrpc_session_origin(session);
    if (!xrpc_call_allowed(session->xrpc, session->call, origin)) {
        return -MR_ENOSYS;
    }
    if ((session->call->req_size > 0U)
        && ((session->request.payload == MR_NULL)
            || (session->request.capacity < session->call->req_size))) {
        return -MR_ENOMEM;
    }

    /* Decode request payload */
    return session->call->decode(session);
}

static mr_uint32_t xrpc_pool_alloc_max(const mr_xrpc_t *xrpc) {
    return xrpc->pool.size - (mr_uint32_t)sizeof(xrpc_pool_block_t);
}

static void *xrpc_pool_alloc(mr_xrpc_t *xrpc, mr_uint32_t size) {
    xrpc_pool_block_t *blk, *next;
    mr_uint32_t need, off, bsize;
    mr_uint8_t *base;

    /* Check allocation size */
    if ((size == 0U) || (size > xrpc_pool_alloc_max(xrpc))) {
        return MR_NULL;
    }

    /* Allocate pool block */
    need = (mr_uint32_t)sizeof(xrpc_pool_block_t) + XRPC_POOL_ALIGN_UP(size);
    base = (mr_uint8_t *)xrpc->pool.buf;
    for (off = 0U; off < xrpc->pool.size;) {
        blk = (xrpc_pool_block_t *)(base + off);
        bsize = blk->meta & XRPC_POOL_SIZE_MASK;
        if (((blk->meta & XRPC_POOL_FLAG_USED) == 0U) && (bsize >= need)) {
            if (bsize >= (need + (mr_uint32_t)sizeof(xrpc_pool_block_t)
                          + XRPC_POOL_ALIGN)) {
                /* Split pool block */
                next = (xrpc_pool_block_t *)(base + off + need);
                next->meta = bsize - need;
                next->reserved = 0U;
                blk->meta = need | XRPC_POOL_FLAG_USED;
                xrpc->pool.used += need;
            } else {
                blk->meta = bsize | XRPC_POOL_FLAG_USED;
                xrpc->pool.used += bsize;
            }
            return (void *)(base + off + sizeof(xrpc_pool_block_t));
        }
        off += bsize;
    }
    return MR_NULL;
}

static mr_err_t xrpc_session_reserve_response(mr_xrpc_session_t *session) {
    mr_uint32_t alloc_size;
    void *resp_buf;

    /* Check response payload */
    if (session->call->resp_size == 0U) {
        return 0;
    }

    /* Check response buffer */
    if ((session->flags & XRPC_SESSION_FLAG_REMOTE) == 0U) {
        if ((session->response.payload == MR_NULL)
            || (session->response.capacity < session->call->resp_size)) {
            return -MR_ENOMEM;
        }
        return 0;
    }

    /* Allocate response buffer */
    alloc_size = (mr_uint32_t)sizeof(mr_xrpc_frame_t) + session->call->resp_size
               + XRPC_CHECKSUM_SIZE;
    resp_buf = xrpc_pool_alloc(session->xrpc, alloc_size);
    if (!resp_buf) {
        return -MR_ENOMEM;
    }
    session->flags |= XRPC_SESSION_FLAG_OWN_RESP;
    session->response.payload
        = (mr_uint8_t *)resp_buf + sizeof(mr_xrpc_frame_t);
    session->response.capacity = session->call->resp_size;
    return 0;
}

/* Atomically claim response encoding. Automatic completion only accepts the
 * active dispatch; an explicit reply may also claim a HELD session. */
static mr_bool_t xrpc_session_response_begin(mr_xrpc_session_t *session,
                                             mr_bool_t automatic,
                                             mr_bool_t *cancelled) {
    mr_xrpc_t *xrpc;
    int mask;

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Claim response storage */
    if ((session->state != MR_XRPC_SESSION_STATE_DISPATCHING)
        && (automatic || (session->state != MR_XRPC_SESSION_STATE_HELD))) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
        return MR_FALSE;
    }
    *cancelled = ((session->flags & XRPC_SESSION_FLAG_CANCELLED) != 0U)
              || mr_atomic_load(&xrpc->dying);
    session->state = MR_XRPC_SESSION_STATE_ENCODING;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
    return MR_TRUE;
}

static mr_err_t xrpc_subs_cancel_remote(mr_xrpc_t *xrpc,
                                        mr_xrpc_session_t *request) {
#if (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U)
    mr_xrpc_session_t *released;
    mr_xrpc_sub_t *sub;
    mr_uint32_t i;
    mr_err_t ret;
    int mask;

    /* Init cancellation result */
    released = MR_NULL;
    ret = -MR_ENOENT;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Find remote subscription */
    for (i = 0U; i < MR_ARRAY_SIZE(xrpc->subs.slots); i++) {
        sub = &xrpc->subs.slots[i];
        if ((sub->state == MR_XRPC_SUB_STATE_FREE)
            || ((sub->bits & XRPC_SUB_BIT_EXTERNAL) != 0U)) {
            continue;
        }
        if (sub->session_id != request->request.session) {
            continue;
        }

        /* Cancel subscription */
        if (sub->state == MR_XRPC_SUB_STATE_WAITING) {
            xrpc_subs_release(xrpc, sub);
        } else {
            sub->bits |= XRPC_SUB_BIT_CANCELLED;
            if (sub->session) {
                sub->session->flags |= XRPC_SESSION_FLAG_CANCELLED;
                if ((sub->session->state == MR_XRPC_SESSION_STATE_READY)
                    && ((sub->session->flags & XRPC_SESSION_FLAG_BUSY) == 0U)) {
                    mr_list_del(&sub->session->list);
                    sub->session->state = MR_XRPC_SESSION_STATE_DONE;
                    released = sub->session;
                }
            }
        }
        ret = 0;
        break;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Release cancelled session */
    if (released) {
        xrpc_session_progress(released);
    }
    return ret;
#else
    MR_IGNORE(xrpc);
    MR_IGNORE(request);
    return -MR_ENOENT;
#endif /* (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U) */
}

/* Remote subscriptions own the request payload; external subscriptions keep
 * caller-owned storage attached to the session. */
static mr_err_t xrpc_subs_add(mr_xrpc_t *xrpc, mr_xrpc_session_t *session,
                              mr_bool_t external) {
#if (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U)
    mr_xrpc_sub_t *free_slot, *slot;
    mr_uint32_t i;

    /* Check session state */
    if (((session->flags & XRPC_SESSION_FLAG_CANCELLED) != 0U)
        || mr_atomic_load(&xrpc->dying)) {
        return -MR_ENOENT;
    }

    /* Find subscription slot */
    free_slot = MR_NULL;
    for (i = 0U; i < MR_ARRAY_SIZE(xrpc->subs.slots); i++) {
        slot = &xrpc->subs.slots[i];
        if (slot->state == MR_XRPC_SUB_STATE_FREE) {
            if (!free_slot) {
                free_slot = slot;
            }
            continue;
        }
        if ((!external) && ((slot->bits & XRPC_SUB_BIT_EXTERNAL) == 0U)
            && (slot->session_id == session->request.session)) {
            return -MR_EEXIST;
        }
    }
    if (!free_slot) {
        return -MR_ENOMEM;
    }

    /* Init subscription */
    free_slot->call = session->call;
    free_slot->session = session;
    free_slot->deadline = 0U;
    free_slot->session_id = session->request.session;
    free_slot->subscribe = session->request.value.subscribe;
    free_slot->flags = session->request.flags;
    free_slot->state = MR_XRPC_SUB_STATE_INFLIGHT;
    free_slot->bits = external ? XRPC_SUB_BIT_EXTERNAL : 0U;
    if (!external) {
        /* Transfer request buffer */
        free_slot->req_payload = (session->flags & XRPC_SESSION_FLAG_OWN_REQ)
                                   ? session->request.payload
                                   : MR_NULL;
        session->flags &= (mr_uint8_t)(~XRPC_SESSION_FLAG_OWN_REQ);
        session->request.payload = MR_NULL;
        session->request.capacity = 0U;
    } else {
        free_slot->req_payload = MR_NULL;
    }
    session->sub = free_slot;
    return 0;
#else
    MR_IGNORE(xrpc);
    MR_IGNORE(session);
    MR_IGNORE(external);
    return -MR_ENOMEM;
#endif /* (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U) */
}

static void xrpc_session_release_req_buf(mr_xrpc_t *xrpc,
                                         mr_xrpc_session_t *session) {
    /* Release request buffer */
    if (session->flags & XRPC_SESSION_FLAG_OWN_REQ) {
        xrpc_pool_free(xrpc, session->request.payload);
        session->flags &= (mr_uint8_t)(~XRPC_SESSION_FLAG_OWN_REQ);
        session->request.payload = MR_NULL;
        session->request.capacity = 0U;
    }
}

static void xrpc_session_release_resp_buf(mr_xrpc_t *xrpc,
                                          mr_xrpc_session_t *session) {
    /* Release response buffer */
    if (session->flags & XRPC_SESSION_FLAG_OWN_RESP) {
        xrpc_pool_free(xrpc, xrpc_session_resp_pool(session));
        session->flags &= (mr_uint8_t)(~XRPC_SESSION_FLAG_OWN_RESP);
        session->response.payload = MR_NULL;
        session->response.capacity = 0U;
    }
}

/* Publish under xrpc->lock, atomically with subscription admission. */
static void xrpc_session_publish_result(mr_xrpc_session_t *session,
                                        mr_err_t result,
                                        mr_uint32_t payload_size) {
    mr_xrpc_t *xrpc;

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Release unused buffers */
    xrpc_session_release_req_buf(xrpc, session);
    if (payload_size == 0U) {
        xrpc_session_release_resp_buf(xrpc, session);
    }

    /* Publish result */
    session->result = result;
    session->response.size = payload_size;
    session->state = ((session->flags & XRPC_SESSION_FLAG_CANCELLED) == 0U)
                       ? MR_XRPC_SESSION_STATE_READY
                       : MR_XRPC_SESSION_STATE_DONE;
}

static void xrpc_session_dispatch_control(mr_xrpc_session_t *session,
                                          mr_err_t result) {
    mr_bool_t external, cancelled;
    mr_xrpc_t *xrpc;
    mr_err_t ret;
    int mask;

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Claim response */
    if (!xrpc_session_response_begin(session, MR_TRUE, &cancelled)) {
        return;
    }

    /* Execute subscription */
    if ((!cancelled) && (result >= 0)) {
        if (session->request.type == MR_XRPC_MSG_UNSUBSCRIBE) {
            result = xrpc_subs_cancel_remote(xrpc, session);
        } else if (xrpc_subs_period(session->request.value.subscribe) == 0U) {
            result = -MR_EINVAL;
        }
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Register subscription */
    if ((session->request.type == MR_XRPC_MSG_SUBSCRIBE) && (result >= 0)
        && ((session->flags & XRPC_SESSION_FLAG_CANCELLED) == 0U)
        && (!mr_atomic_load(&xrpc->dying))) {
        external = ((session->flags & XRPC_SESSION_FLAG_REMOTE) == 0U);
        ret = xrpc_subs_add(xrpc, session, external);
        if (ret < 0) {
            result = ret;
        }
    }

    /* Publish result */
    xrpc_session_publish_result(session, result, 0U);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
}

static mr_err_t xrpc_session_encode_result(mr_xrpc_session_t *session,
                                           mr_err_t result,
                                           mr_uint32_t *payload_size) {
    mr_err_t ret;

    /* Encode method response */
    if ((session->request.type == MR_XRPC_MSG_REQUEST)
        || (session->request.type == MR_XRPC_MSG_STREAM)) {
        ret = session->call->encode(session);
        if (ret < 0) {
            return ret;
        }
        *payload_size = (mr_uint32_t)ret;
    }
    return result;
}

static mr_err_t xrpc_session_respond(mr_xrpc_session_t *session,
                                     mr_err_t result, mr_bool_t automatic) {
    mr_uint32_t payload_size;
    mr_bool_t cancelled;
    mr_xrpc_t *xrpc;
    int mask;

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Claim response */
    if (!xrpc_session_response_begin(session, automatic, &cancelled)) {
        return automatic ? 0 : -MR_EPERM;
    }

    /* Encode response */
    payload_size = 0U;
    if ((!cancelled) && (result >= 0)) {
        result = xrpc_session_encode_result(session, result, &payload_size);
    }
    if (payload_size > session->response.capacity) {
        result = -MR_ENOMEM;
    }
    if (result < 0) {
        payload_size = 0U;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Publish result */
    xrpc_session_publish_result(session, result, payload_size);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Explicit reply advances the session; automatic completion runs in
     * xrpc_session_dispatch() once BUSY is cleared. */
    if (!automatic) {
        xrpc_session_progress(session);
    }
    return 0;
}

/* BUSY pins session storage across unlocked decode/invoke/respond work. Any
 * completion reached inside that work is deferred until dispatch unwinds. */
static void xrpc_session_dispatch(mr_xrpc_session_t *session, mr_err_t result) {
    mr_bool_t invoke;
    mr_xrpc_t *xrpc;
    int mask;

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Enter dispatch */
    session->state = MR_XRPC_SESSION_STATE_DISPATCHING;
    session->flags |= XRPC_SESSION_FLAG_BUSY;

    /* Check whether xrpc is dying */
    if (mr_atomic_load(&xrpc->dying)) {
        result = -MR_ENOENT;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Decode request */
    if (result >= 0) {
        result = xrpc_session_decode_request(session);
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Check invoke state */
    invoke = (result >= 0)
          && (session->state == MR_XRPC_SESSION_STATE_DISPATCHING)
          && ((session->flags & XRPC_SESSION_FLAG_CANCELLED) == 0U)
          && ((session->request.type == MR_XRPC_MSG_REQUEST)
              || (session->request.type == MR_XRPC_MSG_ONEWAY)
              || (session->request.type == MR_XRPC_MSG_STREAM));

    /* Reserve response buffer */
    if (invoke) {
        result = xrpc_session_reserve_response(session);
        invoke = (result >= 0);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Invoke call */
    if (invoke) {
        result = session->call->invoke(session);
    }

    /* Respond session */
    if ((session->request.type == MR_XRPC_MSG_SUBSCRIBE)
        || (session->request.type == MR_XRPC_MSG_UNSUBSCRIBE)) {
        xrpc_session_dispatch_control(session, result);
    } else {
        xrpc_session_respond(session, result, MR_TRUE);
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Unpin session */
    session->flags &= (mr_uint8_t)(~XRPC_SESSION_FLAG_BUSY);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Advance session */
    xrpc_session_progress(session);
}

static mr_bool_t xrpc_frame_header_validate_and_decode(mr_xrpc_frame_t *frame) {
    mr_uint16_t checksum;

    /* Check header checksum */
    checksum = MR_XRPC_LE16(frame->hdr_checksum);
    frame->hdr_checksum = 0U;
    if (xrpc_frame_fletcher16(frame, sizeof(*frame)) != checksum) {
        return MR_FALSE;
    }

    /* Decode frame header */
    frame->flags = MR_XRPC_LE16(frame->flags);
    frame->session = MR_XRPC_LE32(frame->session);
    frame->service = MR_XRPC_LE16(frame->service);
    frame->method = MR_XRPC_LE16(frame->method);
    frame->payload_size = MR_XRPC_LE32(frame->payload_size);
    frame->value.subscribe = MR_XRPC_LE32(frame->value.subscribe);

    /* Check protocol */
    if ((frame->version != XRPC_FRAME_VERSION)
        || ((frame->type != MR_XRPC_MSG_REQUEST)
            && (frame->type != MR_XRPC_MSG_ONEWAY)
            && (frame->type != MR_XRPC_MSG_SUBSCRIBE)
            && (frame->type != MR_XRPC_MSG_UNSUBSCRIBE))) {
        return MR_FALSE;
    }
    return MR_TRUE;
}

static mr_bool_t xrpc_frame_header_decode(mr_xrpc_t *xrpc,
                                          mr_xrpc_frame_t *frame) {
    const mr_uint8_t *match;
    mr_uint32_t avail, skip;
    void *ptr;

    /* Find a frame header */
    while (mr_fifo_len(&xrpc->recv.fifo) >= sizeof(*frame)) {
        /* Scan a contiguous span */
        avail = mr_fifo_read_claim(&xrpc->recv.fifo, 0U, &ptr,
                                   mr_fifo_len(&xrpc->recv.fifo));
        if (avail == 0U) {
            return MR_FALSE;
        }
        match = mr_memchr(ptr, XRPC_SYNC_HEADER_MARKER_0, avail);
        if (!match) {
            mr_fifo_read_finish(&xrpc->recv.fifo, avail);
            continue;
        }
        skip = (mr_uint32_t)(match - (const mr_uint8_t *)ptr);
        if (skip > 0U) {
            mr_fifo_read_finish(&xrpc->recv.fifo, skip);
            continue;
        }

        /* Check candidate header */
        if (mr_fifo_peek(&xrpc->recv.fifo, frame, sizeof(*frame))
            != sizeof(*frame)) {
            return MR_FALSE;
        }
        if (frame->header[1] != XRPC_SYNC_HEADER_MARKER_1) {
            mr_fifo_skip(&xrpc->recv.fifo, 1U);
            continue;
        }
        if (!xrpc_frame_header_validate_and_decode(frame)) {
            mr_fifo_skip(&xrpc->recv.fifo, 2U);
            continue;
        }
        return MR_TRUE;
    }
    return MR_FALSE;
}

static void xrpc_session_reset(mr_xrpc_session_t *session) {
    /* Reset runtime state */
    session->call = MR_NULL;
    session->sub = MR_NULL;
    session->request.size = 0U;
    session->response.size = 0U;
    session->result = 0;
    session->flags = 0U;
}

/* The session keeps a reference to xrpc. */
static mr_xrpc_session_t *xrpc_session_acquire(mr_xrpc_t *xrpc) {
    mr_xrpc_session_t *session;

    /* Check pool availability */
    if (mr_atomic_load(&xrpc->dying)) {
        return MR_NULL;
    }
    if (mr_list_is_empty(&xrpc->session_free)) {
        return MR_NULL;
    }

    /* Get xrpc reference */
    if (!mr_xrpc_get(xrpc)) {
        return MR_NULL;
    }

    /* Take a free session */
    session = MR_LIST_ENTRY(xrpc->session_free.next, mr_xrpc_session_t, list);
    mr_list_del(&session->list);
    session->state = MR_XRPC_SESSION_STATE_PENDING;
    session->xrpc = xrpc;
    xrpc_session_reset(session);
    session->flags = XRPC_SESSION_FLAG_REMOTE;
    return session;
}

static mr_xrpc_session_t *xrpc_session_recv_prepare(
    mr_xrpc_t *xrpc, const mr_xrpc_frame_t *frame, mr_err_t *error) {
    const mr_xrpc_call_t *call;
    mr_xrpc_session_t *session;
    mr_uint32_t id;
    void *req_buf;
    int mask;

    /* Validate request header */
    call = MR_NULL;
    *error = 0;
    if (frame->type != MR_XRPC_MSG_UNSUBSCRIBE) {
        id = XRPC_CALL_ID(frame->service, frame->method);
        call = xrpc_call_find(id);
        if (!xrpc_call_allowed(xrpc, call, MR_XRPC_CALL_REMOTE)) {
            call = MR_NULL;
            *error = -MR_ENOSYS;
        } else if (frame->payload_size
                   > (mr_uint32_t)sizeof(mr_xrpc_idl_request_t)) {
            *error = -MR_ENOMEM;
        } else if (frame->payload_size > call->req_size) {
            *error = -MR_EINVAL;
        }
    } else if (frame->payload_size != 0U) {
        *error = -MR_EINVAL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Acquire a receive slot */
    session = xrpc_session_acquire(xrpc);
    if (!session) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
        return MR_NULL;
    }

    /* Allocate request buffer */
    req_buf = MR_NULL;
    if ((*error == 0) && call && (call->req_size > 0U)) {
        req_buf = xrpc_pool_alloc(xrpc, call->req_size);
        if (!req_buf) {
            *error = -MR_ENOMEM;
        }
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Store request */
    session->call = call;
    session->request.type = frame->type;
    session->request.flags = frame->flags;
    session->request.session = frame->session;
    session->request.service = frame->service;
    session->request.method = frame->method;
    session->request.size = frame->payload_size;
    session->request.value = frame->value;
    if (req_buf) {
        session->flags |= XRPC_SESSION_FLAG_OWN_REQ;
    }
    session->request.payload = req_buf;
    session->request.capacity = req_buf ? call->req_size : 0U;
    return session;
}

static mr_xrpc_session_t *xrpc_frame_header_parse(mr_xrpc_t *xrpc,
                                                  mr_err_t *error) {
    mr_xrpc_session_t *session;
    mr_xrpc_frame_t frame;

    /* Peek frame header */
    if (!xrpc_frame_header_decode(xrpc, &frame)) {
        return MR_NULL;
    }

    /* Reserve receive session */
    session = xrpc_session_recv_prepare(xrpc, &frame, error);
    if (!session) {
        return MR_NULL;
    }

    /* Consume the header */
    mr_fifo_skip(&xrpc->recv.fifo, sizeof(frame));
    if (*error < 0) {
        /* Do not trust the rejected frame's payload length for resync. */
        return session;
    }

    /* Start receiving payload */
    xrpc->recv.session = session;
    xrpc->recv.off = 0U;
    xrpc->recv.state = MR_XRPC_RECV_STATE_PAYLOAD;
    return MR_NULL;
}

static mr_bool_t xrpc_frame_payload_parse(mr_xrpc_t *xrpc) {
    mr_xrpc_session_t *session;
    mr_uint32_t remain, ret;
    mr_uint8_t *payload;

    /* Read payload */
    session = xrpc->recv.session;
    remain = session->request.size - xrpc->recv.off;
    if (remain > 0U) {
        payload = (mr_uint8_t *)session->request.payload + xrpc->recv.off;
        ret = mr_fifo_read(&xrpc->recv.fifo, payload, remain);
        xrpc->recv.off += ret;
        if (ret < remain) {
            return MR_FALSE;
        }
    }

    /* Wait for checksum trailer */
    if (session->request.flags & MR_XRPC_FRAME_FLAG_CHECKSUM) {
        xrpc->recv.state = MR_XRPC_RECV_STATE_CHECKSUM;
        return MR_FALSE;
    }
    return MR_TRUE;
}

static mr_xrpc_session_t *xrpc_frame_complete(mr_xrpc_t *xrpc) {
    mr_xrpc_session_t *session;

    /* Get receive session */
    session = xrpc->recv.session;

    /* Reset receive progress */
    xrpc->recv.state = MR_XRPC_RECV_STATE_SYNC;
    xrpc->recv.session = MR_NULL;
    xrpc->recv.off = 0U;
    return session;
}

static mr_bool_t xrpc_frame_checksum_parse(mr_xrpc_t *xrpc, mr_err_t *error) {
    mr_uint16_t checksum, expected;
    mr_xrpc_session_t *session;

    /* Peek checksum trailer */
    if (mr_fifo_peek(&xrpc->recv.fifo, &checksum, sizeof(checksum))
        != sizeof(checksum)) {
        return MR_FALSE;
    }

    /* Check payload checksum */
    session = xrpc->recv.session;
    checksum = MR_XRPC_LE16(checksum);
    expected = xrpc_frame_fletcher16(session->request.payload,
                                     session->request.size);
    *error = (checksum != expected) ? -MR_EINVAL : 0;

    /* Consume checksum trailer */
    mr_fifo_skip(&xrpc->recv.fifo, sizeof(checksum));
    return MR_TRUE;
}

static mr_xrpc_session_t *xrpc_frame_parse(mr_xrpc_t *xrpc, mr_err_t *error) {
    mr_xrpc_recv_state_t last_state;
    mr_xrpc_session_t *session;

    do {
        /* Save receive state */
        last_state = xrpc->recv.state;

        /* Advance frame receiver state machine */
        switch (xrpc->recv.state) {
            case MR_XRPC_RECV_STATE_SYNC: {
                /* Parse header */
                session = xrpc_frame_header_parse(xrpc, error);
                if (session) {
                    return session;
                }
                break;
            }
            case MR_XRPC_RECV_STATE_PAYLOAD: {
                /* Parse payload */
                if (xrpc_frame_payload_parse(xrpc)) {
                    *error = 0;
                    return xrpc_frame_complete(xrpc);
                }
                break;
            }
            case MR_XRPC_RECV_STATE_CHECKSUM: {
                /* Check payload trailer */
                if (xrpc_frame_checksum_parse(xrpc, error)) {
                    return xrpc_frame_complete(xrpc);
                }
                break;
            }
        }

        /* Check state change */
    } while (xrpc->recv.state != last_state);
    return MR_NULL;
}

#if defined(MR_USE_MODULE_XRPC_HOOK)
static void xrpc_executor_suspend(mr_xrpc_t *xrpc, mr_xrpc_event_t event) {
    const mr_xrpc_hook_t *hook;
    mr_atomic_t last;

    /* Consume pending wakeup */
    last = mr_atomic_fetch_sub(&xrpc->depth[event], 1);
    if (last != 1) {
        return;
    }

    /* Suspend xrpc executor */
    hook = xrpc->hook;
    if (hook && hook->suspend) {
        hook->suspend(xrpc, event, hook->param);
    }
}
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

mr_err_t mr_xrpc_execute(mr_xrpc_t *xrpc) {
    mr_xrpc_session_t *session;
    mr_err_t error, ret;
#if defined(MR_USE_MODULE_XRPC_HOOK)
    mr_bool_t pending;
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    mr_list_t oplist;
    int mask;

    /* Check parameter */
    MR_ASSERT((xrpc != MR_NULL) && MR_OBJECT_IS_INITED(xrpc));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xrpc, xrpc));

    /* Check whether xrpc is dying */
    if (mr_atomic_load(&xrpc->dying)) {
        return -MR_ENOENT;
    }

    /* Send pending responses */
    ret = xrpc_send_execute(xrpc, MR_FALSE);

    /* Init operation list */
    mr_list_init(&oplist);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Snapshot pending sessions */
    mr_list_replace(&oplist, &xrpc->session_pending);

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Set execute running */
    mr_atomic_store(&xrpc->depth[MR_XRPC_EVENT_EXECUTE], 1);
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

    /* Dispatch pending sessions */
    while (!mr_list_is_empty(&oplist)) {
        session = MR_LIST_ENTRY(oplist.next, mr_xrpc_session_t, list);
        session->state = MR_XRPC_SESSION_STATE_DISPATCHING;
        mr_list_del(&session->list);

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

        /* Dispatch session */
        xrpc_session_dispatch(session, 0);

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&xrpc->lock);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Dispatch remote frames */
    while (1) {
        session = xrpc_frame_parse(xrpc, &error);
        if (!session) {
            break;
        }
        xrpc_session_dispatch(session, error);

        /* Drain completed remote work before parsing the next frame so fixed
         * session storage can be reused. Preserve hard transport errors. */
        if ((ret >= 0) || (ret == -MR_EAGAIN)) {
            ret = xrpc_send_execute(xrpc, MR_FALSE);
        }
    }

    /* Flush responses */
    if ((ret == 0) || (ret == -MR_EAGAIN)) {
        ret = xrpc_send_execute(xrpc, MR_TRUE);
    }

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Check next execute batch */
    pending = !mr_list_is_empty(&xrpc->session_pending);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Suspend execute */
    if (!pending) {
        xrpc_executor_suspend(xrpc, MR_XRPC_EVENT_EXECUTE);
    }
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    return ret;
}

mr_err_t mr_xrpc_flush(mr_xrpc_t *xrpc) {
    /* Check parameter */
    MR_ASSERT((xrpc != MR_NULL) && MR_OBJECT_IS_INITED(xrpc));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xrpc, xrpc));

    /* Flush responses */
    return xrpc_send_execute(xrpc, MR_TRUE);
}

/* A remote stream borrows the subscription-owned decoded request; an external
 * stream reuses the caller-owned session. */
static mr_xrpc_session_t *xrpc_subs_prepare_stream(mr_xrpc_t *xrpc,
                                                   mr_xrpc_sub_t *sub) {
    mr_xrpc_session_t *session;

    /* Prepare stream session */
    if ((sub->bits & XRPC_SUB_BIT_EXTERNAL) != 0U) {
        session = sub->session;
    } else {
        session = xrpc_session_acquire(xrpc);
        if (!session) {
            return MR_NULL;
        }

        /* Bind remote request */
        sub->session = session;
        session->sub = sub;
        session->call = sub->call;
        session->request.flags = sub->flags;
        session->request.session = sub->session_id;
        session->request.service = sub->call->service;
        session->request.method = sub->call->method;
        session->request.value.subscribe = sub->subscribe;
        session->request.payload = sub->req_payload;
        session->request.capacity = sub->call->req_size;
    }

    /* Start subscription round */
    sub->state = MR_XRPC_SUB_STATE_INFLIGHT;
    session->request.type = MR_XRPC_MSG_STREAM;
    session->state = MR_XRPC_SESSION_STATE_DISPATCHING;
    return session;
}

mr_err_t mr_xrpc_poll(mr_xrpc_t *xrpc) {
    mr_xrpc_session_t *session;
    mr_xrpc_sub_t *sub;
#if defined(MR_USE_MODULE_XRPC_HOOK)
    mr_bool_t pending;
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    mr_list_t oplist;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((xrpc != MR_NULL) && MR_OBJECT_IS_INITED(xrpc));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xrpc, xrpc));

    /* Check whether xrpc is dying */
    if (mr_atomic_load(&xrpc->dying)) {
        return -MR_ENOENT;
    }

    /* Init operation list */
    mr_list_init(&oplist);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Snapshot ready subscriptions */
    mr_list_replace(&oplist, &xrpc->subs.list);

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Set poll running */
    mr_atomic_store(&xrpc->depth[MR_XRPC_EVENT_POLL], 1);
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

    /* Process subscriptions */
    while (!mr_list_is_empty(&oplist)) {
        sub = MR_LIST_ENTRY(oplist.next, mr_xrpc_sub_t, list);
        mr_list_del(&sub->list);

        /* Drop cancelled subscription */
        if (((sub->bits & XRPC_SUB_BIT_CANCELLED) != 0U)
            || mr_atomic_load(&xrpc->dying)) {
            if (((sub->bits & XRPC_SUB_BIT_EXTERNAL) != 0U) && sub->session) {
                session = sub->session;
                session->sub = MR_NULL;
                session->flags |= XRPC_SESSION_FLAG_CANCELLED;
                session->state = MR_XRPC_SESSION_STATE_DONE;
                xrpc_subs_release(xrpc, sub);

                /* Unlock */
                mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

                /* Advance session */
                xrpc_session_progress(session);

                /* Lock */
                mask = mr_spinlock_lock_irqsave(&xrpc->lock);
            } else {
                xrpc_subs_release(xrpc, sub);
            }
            continue;
        }

        /* Prepare subscription round */
        session = xrpc_subs_prepare_stream(xrpc, sub);
        if (!session) {
            /* Requeue pending subscriptions */
            mr_list_add(&xrpc->subs.list, &sub->list);
            while (!mr_list_is_empty(&oplist)) {
                sub = MR_LIST_ENTRY(oplist.next, mr_xrpc_sub_t, list);
                mr_list_move(&sub->list, &xrpc->subs.list);
            }
            break;
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

        /* Dispatch stream */
        xrpc_session_dispatch(session, 0);

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&xrpc->lock);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Send streams */
    ret = xrpc_send_execute(xrpc, MR_TRUE);

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Check pending batch */
    pending = !mr_list_is_empty(&xrpc->subs.list);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Suspend poll */
    if (!pending) {
        xrpc_executor_suspend(xrpc, MR_XRPC_EVENT_POLL);
    }
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    return ret;
}

void mr_xrpc_session_init(mr_xrpc_session_t *session,
                          const mr_xrpc_session_ops_t *ops, void *owner) {
    /* Check parameter */
    MR_ASSERT(session != MR_NULL);
    MR_ASSERT(ops != MR_NULL);
    MR_ASSERT(ops->complete != MR_NULL);
    MR_ASSERT(ops->release != MR_NULL);

    /* Init session */
    mr_memset(session, 0, sizeof(*session));
    session->state = MR_XRPC_SESSION_STATE_FREE;
    session->ops = ops;
    session->owner = owner;
    mr_list_init(&session->list);
}

mr_err_t mr_xrpc_session_hold(mr_xrpc_session_t *session) {
    mr_uint32_t held, i;
    mr_xrpc_t *xrpc;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT(session != MR_NULL);
    MR_ASSERT(session->xrpc != MR_NULL);

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Check session state */
    if ((session->state != MR_XRPC_SESSION_STATE_DISPATCHING)
        || ((session->flags & XRPC_SESSION_FLAG_CANCELLED) != 0U)) {
        ret = -MR_EPERM;
        goto _exit;
    }

    /* Check whether xrpc is dying */
    if (mr_atomic_load(&xrpc->dying)) {
        ret = -MR_ENOENT;
        goto _exit;
    }

    /* Check remote hold capacity */
    if ((session->flags & XRPC_SESSION_FLAG_REMOTE) != 0U) {
        held = 0U;
        for (i = 0U; i < MR_ARRAY_SIZE(xrpc->sessions); i++) {
            if (xrpc->sessions[i].state == MR_XRPC_SESSION_STATE_HELD) {
                held++;
            }
        }
        if ((held + 1U) >= MR_ARRAY_SIZE(xrpc->sessions)) {
            ret = -MR_EBUSY;
            goto _exit;
        }
    }

    /* Hold session */
    session->state = MR_XRPC_SESSION_STATE_HELD;
    ret = 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
    return ret;
}

mr_err_t mr_xrpc_session_reply(mr_xrpc_session_t *session, mr_err_t result) {
    /* Check parameter */
    MR_ASSERT(session != MR_NULL);
    MR_ASSERT(session->xrpc != MR_NULL);

    /* Check request type */
    if ((session->request.type != MR_XRPC_MSG_REQUEST)
        && (session->request.type != MR_XRPC_MSG_STREAM)
        && (session->request.type != MR_XRPC_MSG_ONEWAY)) {
        return -MR_EPERM;
    }

    /* Complete reply */
    return xrpc_session_respond(session, result, MR_FALSE);
}

mr_err_t mr_xrpc_session_consume(mr_xrpc_session_t *session) {
    mr_bool_t wake_poll, finish, failed;
    mr_xrpc_t *xrpc;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT(session != MR_NULL);
    MR_ASSERT(session->xrpc != MR_NULL);

    /* Init completion state */
    xrpc = session->xrpc;
    wake_poll = MR_FALSE;
    finish = MR_FALSE;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Check session state */
    if (session->state == MR_XRPC_SESSION_STATE_READY) {
        if (session->sub) {
            failed = (session->result < 0);
            if (xrpc_subs_step_done(xrpc, session, MR_FALSE, failed,
                                    &wake_poll)) {
                /* Continue subscription */
                session->state = MR_XRPC_SESSION_STATE_PENDING;
            } else {
                session->state = MR_XRPC_SESSION_STATE_DONE;
                finish = MR_TRUE;
            }
        } else {
            session->state = MR_XRPC_SESSION_STATE_DONE;
            finish = MR_TRUE;
        }
        ret = 0;
    } else {
        ret = -MR_EPERM;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Wake subscription poller */
    if (wake_poll) {
        xrpc_executor_wakeup(xrpc, MR_XRPC_EVENT_POLL);
    }
#else
    MR_IGNORE(wake_poll);
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

    /* Advance session */
    if (finish) {
        xrpc_session_progress(session);
    }
    return ret;
}

mr_err_t mr_xrpc_session_cancel(mr_xrpc_session_t *session) {
    mr_xrpc_t *xrpc;
    int mask;

    /* Check parameter */
    MR_ASSERT(session != MR_NULL);
    MR_ASSERT(session->xrpc != MR_NULL);

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Check session state */
    switch (session->state) {
        case MR_XRPC_SESSION_STATE_FREE:
        case MR_XRPC_SESSION_STATE_DONE:
        case MR_XRPC_SESSION_STATE_RELEASING: {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
            return -MR_EPERM;
        }
        case MR_XRPC_SESSION_STATE_PENDING:
        case MR_XRPC_SESSION_STATE_READY: {
            /* Detach queued session */
            mr_list_del(&session->list);
            if (session->sub) {
                xrpc_subs_release(xrpc, session->sub);
                session->sub = MR_NULL;
            }
            session->state = MR_XRPC_SESSION_STATE_DONE;
            break;
        }
        default: {
            /* Defer active cancellation */
            if (session->sub) {
                session->sub->bits |= XRPC_SUB_BIT_CANCELLED;
            }
            break;
        }
    }

    /* Mark session cancelled */
    session->flags |= XRPC_SESSION_FLAG_CANCELLED;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Advance session */
    xrpc_session_progress(session);
    return 0;
}

mr_err_t mr_xrpc_session_drop(mr_xrpc_session_t *session) {
    mr_xrpc_t *xrpc;
    int mask;

    /* Check parameter */
    MR_ASSERT(session != MR_NULL);
    MR_ASSERT(session->xrpc != MR_NULL);

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Check session state */
    if (session->state != MR_XRPC_SESSION_STATE_HELD) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
        return -MR_EPERM;
    }

    /* Drop held session */
    session->flags |= XRPC_SESSION_FLAG_CANCELLED;
    session->state = MR_XRPC_SESSION_STATE_DONE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

    /* Advance session */
    xrpc_session_progress(session);
    return 0;
}

/* Internal-session completion callback: keep READY responses alive by moving
 * them to the transport queue; local/external sessions use caller callbacks. */
static void xrpc_session_queue_response(mr_xrpc_session_t *session,
                                        mr_err_t result, void *owner) {
    mr_xrpc_t *xrpc;
    int mask;

    MR_IGNORE(owner);
    MR_IGNORE(result);

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Queue session for transport */
    if (((session->flags & XRPC_SESSION_FLAG_CANCELLED) == 0U)
        && (session->request.type != MR_XRPC_MSG_ONEWAY)
        && (session->state == MR_XRPC_SESSION_STATE_READY)) {
        mr_list_add(&xrpc->send.ready, &session->list);
    } else {
        session->state = MR_XRPC_SESSION_STATE_DONE;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);
}

/* Internal-session release callback. Returning a slot may unblock a paused
 * receive frame or a subscription waiting for session capacity. */
static void xrpc_session_release(mr_xrpc_session_t *session, void *owner) {
#if defined(MR_USE_MODULE_XRPC_HOOK)
    mr_bool_t wake_poll;
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    mr_xrpc_t *xrpc;
    int mask;

    MR_IGNORE(owner);

    /* Get xrpc */
    xrpc = session->xrpc;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&xrpc->lock);

    /* Release owned buffers */
    xrpc_session_release_req_buf(xrpc, session);
    xrpc_session_release_resp_buf(xrpc, session);

    /* Release session back to pool */
    session->request.payload = MR_NULL;
    session->request.capacity = 0U;
    session->response.payload = MR_NULL;
    session->response.capacity = 0U;
    session->response.size = 0U;
    session->xrpc = MR_NULL;
    session->state = MR_XRPC_SESSION_STATE_FREE;
    mr_list_add(&xrpc->session_free, &session->list);
#if defined(MR_USE_MODULE_XRPC_HOOK)
    wake_poll = !mr_list_is_empty(&xrpc->subs.list);
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&xrpc->lock, mask);

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Wake the executor */
    if (!mr_fifo_is_empty(&xrpc->recv.fifo)) {
        xrpc_executor_wakeup(xrpc, MR_XRPC_EVENT_EXECUTE);
    }

    /* Wake the subscription poller */
    if (wake_poll) {
        xrpc_executor_wakeup(xrpc, MR_XRPC_EVENT_POLL);
    }
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
}

static void xrpc_del(mr_xrpc_t *xrpc) {
    /* Stop accepting work */
    mr_atomic_store(&xrpc->dying, MR_TRUE);

    /* Delete subscriptions */
    xrpc_subs_del(xrpc);

    /* Clear xrpc */
#if defined(MR_USE_MODULE_XRPC_HOOK)
    xrpc->hook = MR_NULL;
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    xrpc->ops = MR_NULL;
    xrpc->priv = MR_NULL;
}

static mr_xrpc_t *xrpc_obj_release(mr_object_t *obj) {
    mr_xrpc_t *xrpc;

    /* Get xrpc */
    xrpc = MR_CONTAINER_OF(obj, mr_xrpc_t, parent);

    /* Delete xrpc */
    xrpc_del(xrpc);
    return xrpc;
}

static void xrpc_statik_release(mr_object_t *obj) {
    /* Release xrpc */
    xrpc_obj_release(obj);
}

static void xrpc_dynamic_release(mr_object_t *obj) {
    mr_xrpc_t *xrpc;

    /* Release xrpc */
    xrpc = xrpc_obj_release(obj);

    /* Free xrpc */
    mr_free(xrpc);
}

/* Xrpc call table initialization */
static void xrpc_module_init(void) {
    mr_uintptr_t start, end, addr;
    const mr_xrpc_call_t *call;
    mr_uint32_t key;
    mr_err_t ret;

    /* Check call section */
    start = (mr_uintptr_t)&__mr_xrpc_call_start;
    end = (mr_uintptr_t)&__mr_xrpc_call_end;
    MR_ASSERT(start < end);

    /* Init call table */
    mr_hashmap_init(&__xrpc_call_table, __xrpc_call_table_buckets,
                    MR_ARRAY_SIZE(__xrpc_call_table_buckets));

    /* Add xrpc calls */
    for (addr = start + sizeof(*call); addr < end; addr += sizeof(*call)) {
        call = (const mr_xrpc_call_t *)addr;
        MR_ASSERT(call->decode != MR_NULL);
        MR_ASSERT(call->invoke != MR_NULL);
        MR_ASSERT(call->encode != MR_NULL);

        /* Add call */
        key = XRPC_CALL_ID(call->service, call->method);
        mr_hashnode_init(call->hashnode, key, (void *)call);
        ret = mr_hashmap_add(&__xrpc_call_table, call->hashnode);
        MR_ASSERT(ret == 0);
        MR_IGNORE(ret);
    }
}
MR_INIT_EXPORT(xrpc_module_init, MR_INIT_LEVEL_MODULE);
#endif /* defined(MR_USE_MODULE_XRPC) */
