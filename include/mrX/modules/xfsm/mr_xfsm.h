/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __MR_MODULE_XFSM_H__
#define __MR_MODULE_XFSM_H__

#include <mrX/mr_config.h>
#if defined(MR_USE_MODULE_XFSM)
#include <mrX/kernel/mr_object.h>
#endif /* defined(MR_USE_MODULE_XFSM) */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup XFSM
 * @{
 */

#if defined(MR_USE_MODULE_XFSM)
struct mr_xfsm_state;
struct mr_xfsm_event;
struct mr_xfsm;

/* Xfsm state ID type */
typedef mr_uint16_t                     mr_xfsm_state_id_t;

/* Xfsm state ID definition */
#define MR_XFSM_STATE_NONE              ((mr_xfsm_state_id_t)0U)

/* Xfsm signal type */
typedef mr_uint16_t                     mr_xfsm_sig_t;

/* Xfsm signal definition */
#define MR_XFSM_SIG_ANY                 ((mr_xfsm_sig_t)0U)
#define MR_XFSM_SIG_USER                ((mr_xfsm_sig_t)1U)

/* Xfsm status type */
typedef enum mr_xfsm_status {
    MR_XFSM_IGNORED = 0,
    MR_XFSM_HANDLED,
    MR_XFSM_TRANSITION,
    MR_XFSM_DEFER,
} mr_xfsm_status_t;

/* Xfsm rule kind type */
typedef enum mr_xfsm_rule_kind {
    MR_XFSM_RULE_INTERNAL = 0,
    MR_XFSM_RULE_GOTO,
    MR_XFSM_RULE_DEFER,
} mr_xfsm_rule_kind_t;

/* Xfsm event type */
typedef struct mr_xfsm_event {
    mr_xfsm_sig_t sig;
    mr_uint16_t flags;
    mr_uintptr_t param;
} mr_xfsm_event_t;

/* Xfsm callback type */
typedef mr_xfsm_state_id_t(mr_xfsm_init_fn_t)(struct mr_xfsm *fsm);
typedef mr_bool_t(mr_xfsm_guard_t)(struct mr_xfsm *fsm,
                                   const mr_xfsm_event_t *event);
typedef void(mr_xfsm_action_t)(struct mr_xfsm *fsm,
                               const mr_xfsm_event_t *event);
typedef void(mr_xfsm_lifecycle_t)(struct mr_xfsm *fsm);
typedef mr_xfsm_status_t(mr_xfsm_fallback_t)(struct mr_xfsm *fsm,
                                             const mr_xfsm_event_t *event);

/* Xfsm declarative transition rule type */
typedef struct mr_xfsm_rule {
    mr_xfsm_sig_t sig;
    mr_uint8_t kind;
    mr_xfsm_state_id_t target;
    mr_xfsm_guard_t *guard;
    mr_xfsm_action_t *action;
} mr_xfsm_rule_t;

/* Xfsm rule table view type */
typedef struct mr_xfsm_rules {
    const mr_xfsm_rule_t *items;
    mr_size_t count;
} mr_xfsm_rules_t;

/* Xfsm state descriptor type */
typedef struct mr_xfsm_state {
    const char *name;
    mr_xfsm_state_id_t parent;
    mr_xfsm_state_id_t initial;
    mr_xfsm_lifecycle_t *enter;
    mr_xfsm_lifecycle_t *exit;
    mr_xfsm_init_fn_t *init;
    mr_xfsm_rules_t rules;
    mr_xfsm_fallback_t *fallback;
} mr_xfsm_state_t;

/* Xfsm event ring buffer type */
typedef struct mr_xfsm_queue {
    mr_xfsm_event_t *buf;
    mr_size_t cap;
    mr_size_t head;
    mr_size_t tail;
    mr_size_t count;
    mr_bool_t owned;
} mr_xfsm_queue_t;

/* Xfsm configuration type */
typedef struct mr_xfsm_config {
    const char *name;
    const mr_xfsm_state_t *states;
    mr_size_t state_count;
    mr_xfsm_state_id_t initial;
    mr_xfsm_event_t *event_buf;
    mr_size_t event_cap;
    mr_xfsm_event_t *defer_buf;
    mr_size_t defer_cap;
    void *priv;
} mr_xfsm_config_t;

/* Xfsm type */
MR_CLAZZES_EXPORT(xfsm);
typedef struct mr_xfsm {
    mr_object_t parent;
    const char *name;
    const mr_xfsm_state_t *states;
    mr_size_t state_count;
    mr_xfsm_state_id_t initial;
    mr_xfsm_state_id_t state;
    mr_xfsm_state_id_t target;
    mr_xfsm_queue_t event_q;
    mr_xfsm_queue_t defer_q;
    mr_bool_t started;
    mr_bool_t busy;
    void *priv;
} mr_xfsm_t;

/**
 * @brief This macro defines the default XFSM configuration.
 */
#define MR_XFSM_CONFIG_DEFAULT                                                 \
    {                                                                          \
        .name = MR_NULL,                                                       \
        .states = MR_NULL,                                                     \
        .state_count = 0U,                                                     \
        .initial = MR_XFSM_STATE_NONE,                                         \
        .event_buf = MR_NULL,                                                  \
        .event_cap = 0U,                                                       \
        .defer_buf = MR_NULL,                                                  \
        .defer_cap = 0U,                                                       \
        .priv = MR_NULL,                                                       \
    }

/**
 * @brief This macro function initializes a declarative rule list.
 */
#define MR_XFSM_RULES(...)                                                     \
    {                                                                          \
        .items = (const mr_xfsm_rule_t[]){ __VA_ARGS__ },                      \
        .count = sizeof((const mr_xfsm_rule_t[]){ __VA_ARGS__ })               \
                 / sizeof(mr_xfsm_rule_t),                                     \
    }

/**
 * @brief This macro function defines an unconditional transition rule.
 *
 * @param _sig The signal.
 * @param _act The rule action.
 */
#define MR_XFSM_ON(_sig, _act)                                                 \
    {                                                                          \
        .sig = (mr_xfsm_sig_t)(_sig),                                          \
        _act,                                                                  \
    }

/**
 * @brief This macro function defines a guarded transition rule.
 *
 * @param _sig The signal.
 * @param _guard The guard predicate.
 * @param _act The rule action.
 */
#define MR_XFSM_ON_IF(_sig, _guard, _act)                                      \
    {                                                                          \
        .sig = (mr_xfsm_sig_t)(_sig),                                          \
        .guard = (_guard),                                                     \
        _act,                                                                  \
    }

/**
 * @brief This macro function defines a target transition rule action.
 *
 * @param _target The target state ID.
 */
#define MR_XFSM_GOTO(_target)                                                  \
    .kind = (mr_uint8_t)MR_XFSM_RULE_GOTO,                                     \
    .target = (mr_xfsm_state_id_t)(_target)

/**
 * @brief This macro function defines an internal transition rule action.
 *
 * @param _action The action callback.
 */
#define MR_XFSM_DO(_action)                                                    \
    .kind = (mr_uint8_t)MR_XFSM_RULE_INTERNAL,                                 \
    .action = (_action)

/**
 * @brief This macro function defines a transition rule action with callback.
 *
 * @param _action The action callback executed between EXIT and ENTRY.
 * @param _target The target state ID.
 */
#define MR_XFSM_DO_GOTO(_action, _target)                                      \
    .kind = (mr_uint8_t)MR_XFSM_RULE_GOTO,                                     \
    .target = (mr_xfsm_state_id_t)(_target),                                   \
    .action = (_action)

/**
 * @brief This macro defines an internal swallow rule action.
 */
#define MR_XFSM_SWALLOW                                                        \
    .kind = (mr_uint8_t)MR_XFSM_RULE_INTERNAL

/**
 * @brief This macro defines a defer rule action.
 */
#define MR_XFSM_DEFER_RULE                                                     \
    .kind = (mr_uint8_t)MR_XFSM_RULE_DEFER

/**
 * @brief This macro function gets the name of an XFSM instance.
 *
 * @param _fsm The XFSM instance.
 * @return The instance name string.
 */
#define MR_XFSM_NAME(_fsm)              ((_fsm)->name)

/**
 * @brief This macro function gets the user private pointer of an XFSM instance.
 *
 * @param _fsm The XFSM instance.
 * @return The user private pointer.
 */
#define MR_XFSM_PRIV(_fsm)              ((_fsm)->priv)

/**
 * @brief This function initializes an XFSM instance.
 *
 * @param fsm The XFSM instance.
 * @param config The XFSM configuration.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xfsm_init(mr_xfsm_t *fsm, const mr_xfsm_config_t *config);

/**
 * @brief This function creates an XFSM instance.
 *
 * @param config The XFSM configuration.
 * @return The XFSM instance on success, MR_NULL on failure.
 */
mr_xfsm_t *mr_xfsm_create(const mr_xfsm_config_t *config);

/**
 * @brief This function deletes an XFSM instance.
 *
 * @param fsm The XFSM instance.
 * @return 0 on success, a negative error code on failure.
 *
 * @note If the FSM is started and not currently inside an RTC step, active
 *       states are exited cleanly before releasing the object.
 */
mr_err_t mr_xfsm_del(mr_xfsm_t *fsm);

/**
 * @brief This function gets an XFSM reference.
 *
 * @param fsm The XFSM instance.
 * @return The XFSM instance on success, MR_NULL on failure.
 */
MR_INLINE mr_xfsm_t *mr_xfsm_get(mr_xfsm_t *fsm) {
    /* Get XFSM reference */
    return (mr_xfsm_t *)mr_object_get((mr_object_t *)fsm);
}

/**
 * @brief This function puts an XFSM reference.
 *
 * @param fsm The XFSM instance.
 * @return MR_TRUE on end of life cycle, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_xfsm_put(mr_xfsm_t *fsm) {
    /* Put XFSM reference */
    return mr_object_put((mr_object_t *)fsm);
}

/**
 * @brief This function starts an XFSM instance.
 *
 * @param fsm The XFSM instance.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xfsm_start(mr_xfsm_t *fsm);

/**
 * @brief This function stops an XFSM instance.
 *
 * @param fsm The XFSM instance.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xfsm_stop(mr_xfsm_t *fsm);

/**
 * @brief This function synchronously dispatches an event to an XFSM instance.
 *
 * @param fsm The XFSM instance.
 * @param sig The user signal (>= MR_XFSM_SIG_USER).
 * @param param The event parameter.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xfsm_dispatch(mr_xfsm_t *fsm, mr_xfsm_sig_t sig,
                          mr_uintptr_t param);

/**
 * @brief This function enqueues an event at the back of the XFSM event queue.
 *
 * @param fsm The XFSM instance.
 * @param sig The user signal (>= MR_XFSM_SIG_USER).
 * @param param The event parameter.
 * @return 0 on success, a negative error code on failure.
 *
 * @note Safe to call from ISR context, RTOS tasks, or inside state callbacks.
 */
mr_err_t mr_xfsm_post(mr_xfsm_t *fsm, mr_xfsm_sig_t sig, mr_uintptr_t param);

/**
 * @brief This function enqueues an event at the front of the XFSM event queue.
 *
 * @param fsm The XFSM instance.
 * @param sig The user signal (>= MR_XFSM_SIG_USER).
 * @param param The event parameter.
 * @return 0 on success, a negative error code on failure.
 *
 * @note Safe to call from ISR context, RTOS tasks, or inside state callbacks.
 */
mr_err_t mr_xfsm_post_front(mr_xfsm_t *fsm, mr_xfsm_sig_t sig,
                            mr_uintptr_t param);

/**
 * @brief This function dequeues and dispatches one event from the event queue.
 *
 * @param fsm The XFSM instance.
 * @return 1 if one event was processed, 0 if queue was empty, or a negative
 *         error code on failure.
 */
mr_err_t mr_xfsm_process_one(mr_xfsm_t *fsm);

/**
 * @brief This function drains and dispatches all pending events in the queue.
 *
 * @param fsm The XFSM instance.
 * @return Number of processed events (>= 0) on success, or a negative error
 *         code on failure.
 */
mr_err_t mr_xfsm_process(mr_xfsm_t *fsm);

/**
 * @brief This function defers an event into the XFSM defer queue.
 *
 * @param fsm The XFSM instance.
 * @param sig The user signal (>= MR_XFSM_SIG_USER).
 * @param param The event parameter.
 * @return 0 on success, a negative error code on failure.
 *
 * @note Safe to call from state callbacks, tasks, or ISR context.
 */
mr_err_t mr_xfsm_defer(mr_xfsm_t *fsm, mr_xfsm_sig_t sig, mr_uintptr_t param);

/**
 * @brief This function recalls matching deferred events to the event queue.
 *
 * @param fsm The XFSM instance.
 * @param sig The signal filter (MR_XFSM_SIG_ANY to recall all deferred events).
 * @return Number of recalled events (>= 0) on success, or a negative error
 *         code on failure.
 *
 * @note When event_q has limited free space, only as many oldest matching
 *       events as fit are recalled; remaining deferred events are preserved.
 *       Safe to call from state enter/exit callbacks, tasks, or ISR context.
 */
mr_err_t mr_xfsm_recall(mr_xfsm_t *fsm, mr_xfsm_sig_t sig);

/**
 * @brief This function recalls at most one oldest matching deferred event.
 *
 * @param fsm The XFSM instance.
 * @param sig The signal filter (MR_XFSM_SIG_ANY for oldest deferred event).
 * @return 1 if an event was recalled, 0 if no matching deferred event existed,
 *         or a negative error code on failure.
 */
mr_err_t mr_xfsm_recall_one(mr_xfsm_t *fsm, mr_xfsm_sig_t sig);

/**
 * @brief This function drops matching deferred events from the defer queue.
 *
 * @param fsm The XFSM instance.
 * @param sig The signal filter (MR_XFSM_SIG_ANY to flush all deferred events).
 * @return Number of dropped events.
 *
 * @note Safe to call from state exit/enter callbacks, tasks, or ISR context.
 */
mr_size_t mr_xfsm_drop_defer(mr_xfsm_t *fsm, mr_xfsm_sig_t sig);

/**
 * @brief This function flushes all pending events from the event queue.
 *
 * @param fsm The XFSM instance.
 * @return Number of discarded events.
 */
mr_size_t mr_xfsm_flush_queue(mr_xfsm_t *fsm);

/**
 * @brief This function requests a dynamic transition from a fallback handler.
 *
 * @param fsm The XFSM instance.
 * @param target The target state ID.
 * @return MR_XFSM_TRANSITION.
 */
MR_INLINE mr_xfsm_status_t mr_xfsm_tran(mr_xfsm_t *fsm,
                                        mr_xfsm_state_id_t target) {
    /* Check parameter */
    MR_ASSERT((fsm != MR_NULL) && MR_OBJECT_IS_INITED(fsm));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(fsm, xfsm));

    /* Record dynamic transition target */
    fsm->target = target;
    return MR_XFSM_TRANSITION;
}

/**
 * @brief This function gets the current active leaf state ID of the XFSM.
 *
 * @param fsm The XFSM instance.
 * @return Current active state ID, or MR_XFSM_STATE_NONE if not started.
 */
mr_xfsm_state_id_t mr_xfsm_state(const mr_xfsm_t *fsm);

/**
 * @brief This function gets the name of a state ID in the XFSM state table.
 *
 * @param fsm The XFSM instance.
 * @param state The state ID.
 * @return The state name string on success, MR_NULL otherwise.
 */
const char *mr_xfsm_state_name(const mr_xfsm_t *fsm, mr_xfsm_state_id_t state);

/**
 * @brief This function checks whether the XFSM is in a state or its substates.
 *
 * @param fsm The XFSM instance.
 * @param state The state ID.
 * @return MR_TRUE if active, MR_FALSE otherwise.
 */
mr_bool_t mr_xfsm_in_state(const mr_xfsm_t *fsm, mr_xfsm_state_id_t state);

/**
 * @brief This function checks whether the XFSM has been started.
 *
 * @param fsm The XFSM instance.
 * @return MR_TRUE if started, MR_FALSE otherwise.
 */
mr_bool_t mr_xfsm_is_started(const mr_xfsm_t *fsm);

/**
 * @brief This function checks whether the XFSM is executing an RTC step.
 *
 * @param fsm The XFSM instance.
 * @return MR_TRUE if busy, MR_FALSE otherwise.
 */
mr_bool_t mr_xfsm_is_busy(const mr_xfsm_t *fsm);

/**
 * @brief This function gets the number of pending events in the event queue.
 *
 * @param fsm The XFSM instance.
 * @return The pending event count.
 */
mr_size_t mr_xfsm_queue_count(const mr_xfsm_t *fsm);

/**
 * @brief This function gets the number of deferred events in the defer queue.
 *
 * @param fsm The XFSM instance.
 * @return The deferred event count.
 */
mr_size_t mr_xfsm_defer_count(const mr_xfsm_t *fsm);
#endif /* defined(MR_USE_MODULE_XFSM) */

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_MODULE_XFSM_H__ */
