/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/kernel/mr_work.h>
#if defined(MR_USE_WORK)
#include <mrX/kernel/mr_spinlock.h>
#include <mrX/libc/mr_malloc.h>
#if defined(MR_USE_WORK_TRACE)
#define MR_TRACE_TAG                    "work"
#endif /* defined(MR_USE_WORK_TRACE) */
#include <mrX/kernel/mr_trace.h>

/* Workqueue clazzes(static & dynamic) */
static void queue_statik_release(mr_object_t *obj);
static void queue_dynamic_release(mr_object_t *obj);
MR_CLAZZES_DEFINE(workqueue, queue_statik_release, queue_dynamic_release,
                  MR_NULL);

/* Work clazzes(static & dynamic) */
static void work_statik_release(mr_object_t *obj);
static void work_dynamic_release(mr_object_t *obj);
MR_CLAZZES_DEFINE(work, work_statik_release, work_dynamic_release, MR_NULL);

/* Workqueue lock */
static mr_spinlock_t __work_lock = MR_SPINLOCK_INIT();

#if defined(MR_USE_WORKQUEUE_HOOK)
static void queue_wakeup(mr_workqueue_t *queue) {
    const mr_workqueue_hook_t *hook;
    mr_atomic_t last;

    /* Increase depth */
    last = mr_atomic_fetch_add(&queue->depth, 1);
    if (last != 0) {
        /* No need to wakeup */
        return;
    }

    /* Trace workqueue wakeup */
    MR_TRACE_EVENT("wakeup", queue);

    /* Wakeup workqueue */
    hook = queue->hook;
    if (hook && hook->wakeup) {
        hook->wakeup(queue, hook->param);
    }
}
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */

static void queue_timer_entry(mr_timer_t *timer, void *param) {
    mr_tick_t tickless, tick, timer_tick;
    mr_workqueue_t *queue;
    mr_work_t *work;
    int mask;

    /* Get workqueue */
    queue = mr_workqueue_get(param);
    if (!queue) {
        /* Delete orphan timer */
        mr_timer_del(timer);
        return;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__work_lock);

    /* Check timeout work */
    tickless = 0;
    for (tick = mr_clock_tick(); !mr_list_is_empty(&queue->tlist);) {
        work = MR_CONTAINER_OF(queue->tlist.next, mr_work_t, list);

        /* Check timeout tick */
        if ((tick - work->state.tick) >= (MR_TICK_MAX / 2)) {
            /* There will be no timeout work after that */
            tickless = work->state.tick - tick;
            break;
        }

        /* Move work to workqueue work list */
        mr_list_move(&work->list, &queue->list);
        MR_TRACE_EVENT("ready", queue, work);
    }

    /* Check whether workqueue need set timer tick */
    timer_tick = mr_timer_tick(&queue->timer) & (~MR_TIMER_PERIODIC);
    if ((tickless != 0) && (tickless != timer_tick)) {
        /* Set to optimal tick */
        mr_timer_tick_set(&queue->timer, tickless | MR_TIMER_PERIODIC);
        mr_timer_start(&queue->timer);

        /* Check whether workqueue is stopped(timing) for the last time */
    } else if (mr_list_is_empty(&queue->tlist)) {
        /* Don't need timer */
        mr_timer_stop(&queue->timer);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);

#if defined(MR_USE_WORKQUEUE_HOOK)
    /* Wakeup workqueue */
    queue_wakeup(queue);
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */

    /* Put workqueue */
    mr_workqueue_put(queue);
}

static mr_err_t workqueue_init(mr_workqueue_t *queue, const mr_clazz_t *clazz) {
    mr_err_t ret;

    /* Init workqueue timer */
    ret = mr_timer_init(&queue->timer, queue_timer_entry, queue, 1);
    if (ret != 0) {
        return ret;
    }

    /* Init workqueue */
    mr_atomic_init(&queue->dying, MR_FALSE);
    mr_list_init(&queue->tlist);
    mr_list_init(&queue->list);
    mr_list_init(&queue->idle);
#if defined(MR_USE_WORKQUEUE_HOOK)
    mr_atomic_init(&queue->depth, 0);
    queue->hook = MR_NULL;
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */

    /* Init object */
    ret = mr_object_init((mr_object_t *)queue, clazz);
    if (ret != 0) {
        mr_timer_del(&queue->timer);
        return ret;
    }
    return 0;
}

mr_err_t mr_workqueue_derive_init(mr_workqueue_t *queue,
                                  const mr_clazz_t *clazz) {
    /* Check parameter */
    MR_ASSERT(queue != MR_NULL);
    MR_ASSERT(clazz != MR_NULL);

    /* Check clazz */
    if (!mr_clazz_is_kind_of(clazz, MR_CLAZZES_STATIK(workqueue))) {
        return -MR_EINVAL;
    }

    /* Init workqueue */
    return workqueue_init(queue, clazz);
}

mr_workqueue_t *mr_workqueue_create(void) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(workqueue);
    mr_workqueue_t *queue;
    mr_err_t ret;

    /* Create workqueue */
    queue = mr_malloc(sizeof(mr_workqueue_t));
    if (!queue) {
        return MR_NULL;
    }

    /* Init workqueue */
    ret = workqueue_init(queue, clazz);
    if (ret != 0) {
        mr_free(queue);
        return MR_NULL;
    }
    return queue;
}

mr_err_t mr_workqueue_del(mr_workqueue_t *queue) {
    /* Check parameter */
    MR_ASSERT((queue != MR_NULL) && MR_OBJECT_IS_INITED(queue));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(queue, workqueue));

    /* Mark workqueue as dying */
    mr_atomic_store(&queue->dying, MR_TRUE);

    /* Delete object */
    mr_object_del((mr_object_t *)queue);
    return 0;
}

#if defined(MR_USE_WORKQUEUE_HOOK)
static void queue_suspend(mr_workqueue_t *queue) {
    const mr_workqueue_hook_t *hook;
    mr_atomic_t last;

    /* Decrease depth */
    last = mr_atomic_fetch_sub(&queue->depth, 1);
    if (last != 1) {
        /* No need to suspend */
        return;
    }

    /* Trace workqueue suspend */
    MR_TRACE_EVENT("suspend", queue);

    /* Suspend workqueue */
    hook = queue->hook;
    if (hook && hook->suspend) {
        hook->suspend(queue, hook->param);
    }
}
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */

static void work_unbind(mr_work_t *work) {
#if defined(MR_USE_WORK_TRACE)
    if (work->pending) {
        MR_TRACE_EVENT("cancel", work->pending, work);
    }
#endif /* defined(MR_USE_WORK_TRACE) */

    /* Unbind work */
    work->state.queue = MR_NULL;
    work->pending = MR_NULL;
    mr_list_del(&work->list);
}

static void queue_unbind_all(mr_list_t *list) {
    mr_work_t *work;

    /* Unbind all work */
    while (!mr_list_is_empty(list)) {
        work = MR_LIST_ENTRY(list->next, mr_work_t, list);
        work_unbind(work);
    }
}

static void work_bind(mr_work_t *work, mr_workqueue_t *queue) {
    /* Bind work */
    work->pending = MR_NULL;
    work->state.queue = queue;
    mr_list_move(&work->list, &queue->idle);
}

mr_err_t mr_workqueue_execute(mr_workqueue_t *queue) {
#if defined(MR_USE_WORKQUEUE_HOOK)
    const mr_workqueue_hook_t *hook;
    mr_bool_t pending;
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */
    mr_work_entry_t *entry;
    mr_list_t oplist;
    mr_work_t *work;
    void *param;
    int mask;

    /* Check parameter */
    MR_ASSERT((queue != MR_NULL) && MR_OBJECT_IS_INITED(queue));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(queue, workqueue));

    /* Reduce unnecessary lock operations */
#if defined(MR_USE_WORKQUEUE_HOOK)
    hook = queue->hook;
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */
    if (mr_list_is_empty(&queue->list)
#if defined(MR_USE_WORKQUEUE_HOOK)
        && ((!hook) || (!hook->suspend))
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */
    ) {
        return 0;
    }

    /* Init operation list */
    mr_list_init(&oplist);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__work_lock);

    /* Replace the running list with the operation list (to prevent node removal
     * in the middle) */
    mr_list_replace(&oplist, &queue->list);

#if defined(MR_USE_WORKQUEUE_HOOK)
    /* Mark workqueue as running(reset depth) */
    mr_atomic_store(&queue->depth, 1);
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */

    /* Check workqueue work list */
    while (!mr_list_is_empty(&oplist)) {
        work = MR_LIST_ENTRY(oplist.next, mr_work_t, list);

        /* Bind work */
        work_bind(work, queue);

        /* Get work run-time */
        if (!mr_work_get(work)) {
            continue;
        }

        /* Save work entry and param */
        entry = (mr_work_entry_t *)work->entry;
        param = (void *)work->param;

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__work_lock, mask);

        /* Call work entry */
        MR_TRACE_BEGIN("exec", queue, work, entry, param);
        entry(work, param);
        MR_TRACE_END("exec", queue, work, entry, param);

        /* Put work run-time */
        mr_work_put(work);

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__work_lock);
    }

#if defined(MR_USE_WORKQUEUE_HOOK)
    /* Check whether the callback commits the next batch */
    pending = !mr_list_is_empty(&queue->list);
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);

#if defined(MR_USE_WORKQUEUE_HOOK)
    /* Suspend workqueue */
    if (!pending) {
        queue_suspend(queue);
    }
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */
    return 0;
}

mr_err_t mr_workqueue_work(mr_workqueue_t *queue, mr_work_t *work) {
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((queue != MR_NULL) && MR_OBJECT_IS_INITED(queue));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(queue, workqueue));
    MR_ASSERT((work != MR_NULL) && MR_OBJECT_IS_INITED(work));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(work, work));

    /* Check whether workqueue is dying */
    if (mr_atomic_load(&queue->dying)) {
        MR_TRACE_EVENT("queue_fail", queue, work, -MR_ENOENT);
        return -MR_ENOENT;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__work_lock);

    /* Check whether work is running */
    if (MR_WORK_IS_RUNNING(work)) {
        ret = -MR_EBUSY;
        goto _exit;
    }

    /* Add work to running list */
    mr_list_move(&work->list, &queue->list);
    work->pending = queue;
    MR_TRACE_EVENT("queue", queue, work, work->entry, work->param);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);

#if defined(MR_USE_WORKQUEUE_HOOK)
    /* Wakeup workqueue */
    queue_wakeup(queue);
#endif /* defined(MR_USE_WORKQUEUE_HOOK) */

    return 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);

    /* Trace work queue failure */
    MR_TRACE_EVENT("queue_fail", queue, work, ret);
    return ret;
}

mr_err_t mr_workqueue_delayed_work(mr_workqueue_t *queue, mr_work_t *work,
                                   mr_tick_t tick) {
    mr_tick_t timer_tick;
    mr_work_t *w;
    mr_list_t *l;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((queue != MR_NULL) && MR_OBJECT_IS_INITED(queue));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(queue, workqueue));
    MR_ASSERT((work != MR_NULL) && MR_OBJECT_IS_INITED(work));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(work, work));
    MR_ASSERT(tick < (MR_TICK_MAX / 2));

    /* Check whether tick is zero */
    if (tick == 0) {
        /* No delay */
        return mr_workqueue_work(queue, work);
    }

    /* Check whether workqueue is dying */
    if (mr_atomic_load(&queue->dying)) {
        MR_TRACE_EVENT("delay_fail", queue, work, -MR_ENOENT);
        return -MR_ENOENT;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__work_lock);

    /* Check whether work is running */
    if (MR_WORK_IS_RUNNING(work)) {
        ret = -MR_EBUSY;
        goto _exit;
    }

    /* Set timeout tick */
    tick = tick & (~MR_TIMER_PERIODIC);
    work->state.tick = mr_clock_tick() + tick;

    /* Insert work into workqueue delayed list */
    MR_LIST_FOR_EACH(l, &queue->tlist) {
        w = MR_LIST_ENTRY(l, mr_work_t, list);

        /* Compare timeout tick */
        if ((work->state.tick - w->state.tick) < (MR_TICK_MAX / 2)) {
            continue;
        }

        /* Move work into position */
        mr_list_move(&work->list, &w->list);
        break;
    }
    if (l == &queue->tlist) {
        /* Append work */
        mr_list_move(&work->list, &queue->tlist);
    }

    /* Check whether work is first */
    if (&work->list == queue->tlist.next) {
        /* Set to optimal tick */
        timer_tick = work->state.tick - mr_clock_tick();
        mr_timer_tick_set(&queue->timer, timer_tick | MR_TIMER_PERIODIC);
        mr_timer_start(&queue->timer);
    }

    /* Mark work as in workqueue */
    work->pending = queue;
    MR_TRACE_EVENT("delay", queue, work, work->entry, work->param, tick);
    ret = 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);

    /* Trace delayed work queue failure */
    if (ret != 0) {
        MR_TRACE_EVENT("delay_fail", queue, work, ret);
    }
    return ret;
}

static void queue_del(mr_workqueue_t *queue) {
    int mask;

    /* Mark workqueue as dying */
    mr_atomic_store(&queue->dying, MR_TRUE);

    /* Delete workqueue timer */
    mr_timer_del(&queue->timer);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__work_lock);

    /* Clear all work bindings */
    queue_unbind_all(&queue->tlist);
    queue_unbind_all(&queue->list);
    queue_unbind_all(&queue->idle);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);
}

static mr_workqueue_t *workqueue_obj_release(mr_object_t *obj) {
    mr_workqueue_t *queue;

    /* Get workqueue */
    queue = MR_CONTAINER_OF(obj, mr_workqueue_t, parent);

    /* Delete workqueue */
    queue_del(queue);
    return queue;
}

static void queue_statik_release(mr_object_t *obj) {
    /* Release workqueue */
    workqueue_obj_release(obj);
}

static void queue_dynamic_release(mr_object_t *obj) {
    mr_workqueue_t *queue;

    /* Release workqueue */
    queue = workqueue_obj_release(obj);

    /* Free workqueue */
    mr_free(queue);
}

static mr_err_t work_init(mr_work_t *work, const mr_clazz_t *clazz,
                          mr_ptr_t entry, mr_ptr_t param) {
#if defined(MR_USE_WORK_MULTIUSER)
    mr_workqueue_t *queue;
#endif /* defined(MR_USE_WORK_MULTIUSER) */
    mr_err_t ret;

    /* Init work */
    mr_list_init(&work->list);
    work->state.queue = MR_NULL;
    work->pending = MR_NULL;
    work->entry = entry;
    work->param = param;

    /* Init object */
    ret = mr_object_init((mr_object_t *)work, clazz);
#if defined(MR_USE_WORK_MULTIUSER)
    /* Bind to current workqueue if available */
    if (ret == 0) {
        queue = mr_workqueue_current();
        if (queue) {
            mr_work_bind(work, queue);
        }
    }
#endif /* defined(MR_USE_WORK_MULTIUSER) */
    return ret;
}

mr_err_t mr_work_derive_init(mr_work_t *work, const mr_clazz_t *clazz,
                             mr_work_entry_t *entry, void *param) {
    /* Check parameter */
    MR_ASSERT(work != MR_NULL);
    MR_ASSERT(clazz != MR_NULL);
    MR_ASSERT(entry != MR_NULL);

    /* Check clazz */
    if (!mr_clazz_is_kind_of(clazz, MR_CLAZZES_STATIK(work))) {
        return -MR_EINVAL;
    }

    /* Init work */
    return work_init(work, clazz, entry, param);
}

mr_work_t *mr_work_create(mr_work_entry_t *entry, void *param) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(work);
    mr_work_t *work;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(entry != MR_NULL);

    /* Create work */
    work = mr_malloc(sizeof(mr_work_t));
    if (!work) {
        return MR_NULL;
    }

    /* Init work */
    ret = work_init(work, clazz, entry, param);
    if (ret != 0) {
        mr_free(work);
        return MR_NULL;
    }
    return work;
}

static void work_remove(mr_work_t *work) {
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__work_lock);

    /* Unbind work */
    work_unbind(work);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);
}

mr_err_t mr_work_del(mr_work_t *work) {
    /* Check parameter */
    MR_ASSERT((work != MR_NULL) && MR_OBJECT_IS_INITED(work));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(work, work));

    /* Cancel and unbind work */
    work_remove(work);

    /* Delete object */
    mr_object_del((mr_object_t *)work);
    return 0;
}

static mr_workqueue_t *work_queue_get(mr_work_t *work) {
    mr_workqueue_t *queue;
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__work_lock);

    /* Get workqueue reference */
    queue = work->pending ? work->pending : work->state.queue;
    queue = mr_workqueue_get(queue);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);
    return queue;
}

mr_err_t mr_work_schedule(mr_work_t *work) {
    mr_workqueue_t *queue;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((work != MR_NULL) && MR_OBJECT_IS_INITED(work));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(work, work));

    /* Get workqueue */
    queue = work_queue_get(work);
    if (!queue) {
        return -MR_ENOENT;
    }

    /* Schedule work to the used workqueue */
    ret = mr_workqueue_work(queue, work);

    /* Put workqueue */
    mr_workqueue_put(queue);
    return ret;
}

mr_err_t mr_work_delayed_schedule(mr_work_t *work, mr_tick_t tick) {
    mr_workqueue_t *queue;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((work != MR_NULL) && MR_OBJECT_IS_INITED(work));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(work, work));
    MR_ASSERT(tick < (MR_TICK_MAX / 2));

    /* Get workqueue */
    queue = work_queue_get(work);
    if (!queue) {
        return -MR_ENOENT;
    }

    /* Schedule work to the used workqueue */
    ret = mr_workqueue_delayed_work(queue, work, tick);

    /* Put workqueue */
    mr_workqueue_put(queue);
    return ret;
}

mr_err_t mr_work_cancel(mr_work_t *work) {
    int mask;

    /* Check parameter */
    MR_ASSERT((work != MR_NULL) && MR_OBJECT_IS_INITED(work));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(work, work));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__work_lock);

    /* Restore idle binding */
    if (MR_WORK_IS_RUNNING(work)) {
        MR_TRACE_EVENT("cancel", work->pending, work);
        work_bind(work, work->pending);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);

    return 0;
}

mr_err_t mr_work_bind(mr_work_t *work, mr_workqueue_t *queue) {
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((work != MR_NULL) && MR_OBJECT_IS_INITED(work));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(work, work));
    MR_ASSERT((queue != MR_NULL) && MR_OBJECT_IS_INITED(queue));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(queue, workqueue));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__work_lock);

    /* Bind idle work */
    if (mr_atomic_load(&queue->dying)) {
        ret = -MR_ENOENT;
    } else if (MR_WORK_IS_RUNNING(work)) {
        ret = -MR_EBUSY;
    } else {
        work_bind(work, queue);
        ret = 0;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__work_lock, mask);
    return ret;
}

static mr_work_t *work_obj_release(mr_object_t *obj) {
    mr_work_t *work;

    /* Get work */
    work = MR_CONTAINER_OF(obj, mr_work_t, parent);

    /* Unbind work */
    work_remove(work);
    return work;
}

static void work_statik_release(mr_object_t *obj) {
    /* Release work */
    work_obj_release(obj);
}

static void work_dynamic_release(mr_object_t *obj) {
    mr_work_t *work;

    /* Release work */
    work = work_obj_release(obj);

    /* Free work */
    mr_free(work);
}
#endif /* defined(MR_USE_WORK) */
