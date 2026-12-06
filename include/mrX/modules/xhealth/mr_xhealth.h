/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __MR_MODULE_XHEALTH_H__
#define __MR_MODULE_XHEALTH_H__

#include <mrX/mr_config.h>
#if defined(MR_USE_MODULE_XHEALTH)
#include <mrX/kernel/mr_object.h>
#include <mrX/kernel/mr_clock.h>
#include <mrX/kernel/mr_list.h>
#endif /* defined(MR_USE_MODULE_XHEALTH) */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup XHealth
 * @{
 */

#if defined(MR_USE_MODULE_XHEALTH)
struct mr_xhealth_node;
struct mr_xhealth;

/* XHealth node flag definition */
#define MR_XHEALTH_FLAG_CRITICAL        (1U << 0)

/* XHealth fault source flag definition */
#define MR_XHEALTH_FAULT_NONE           (0U)
#define MR_XHEALTH_FAULT_HEARTBEAT      (1U << 0)
#define MR_XHEALTH_FAULT_REPORT         (1U << 1)
#define MR_XHEALTH_FAULT_CHECK          (1U << 2)

/* XHealth state definition */
typedef enum mr_xhealth_state {
    MR_XHEALTH_OK = 0,
    MR_XHEALTH_WARN,
    MR_XHEALTH_ERROR,
    MR_XHEALTH_FATAL,
} mr_xhealth_state_t;

/* XHealth operations type */
typedef struct mr_xhealth_ops {
    mr_tick_t (*get_tick)(void *priv);
    void (*wdt_feed)(void *priv);
    void (*on_fatal)(void *priv, const struct mr_xhealth_node *culprit);
    void (*on_state_change)(void *priv, const struct mr_xhealth_node *node,
                            mr_xhealth_state_t old_state,
                            mr_xhealth_state_t new_state);
} mr_xhealth_ops_t;

/* XHealth node operations type */
typedef struct mr_xhealth_node_ops {
    mr_xhealth_state_t (*check)(struct mr_xhealth_node *node, void *priv);
    mr_err_t (*recover)(struct mr_xhealth_node *node, void *priv);
} mr_xhealth_node_ops_t;

/* XHealth node configuration type */
typedef struct mr_xhealth_node_config {
    const char *name;
    mr_tick_t timeout;
    mr_uint16_t fail_threshold;
    mr_uint8_t max_recoveries;
    mr_uint8_t flags;
    const mr_xhealth_node_ops_t *ops;
    void *priv;
} mr_xhealth_node_config_t;

/* XHealth node configuration default */
#define MR_XHEALTH_NODE_CONFIG_DEFAULT                                         \
    {                                                                          \
        .name = MR_NULL,                                                       \
        .timeout = 0U,                                                         \
        .fail_threshold = 1U,                                                  \
        .max_recoveries = 0U,                                                  \
        .flags = 0U,                                                           \
        .ops = MR_NULL,                                                        \
        .priv = MR_NULL,                                                       \
    }

/* XHealth node iteration callback type */
typedef int(mr_xhealth_iter_t)(const struct mr_xhealth_node *node, void *param);

/* XHealth node type */
MR_CLAZZES_EXPORT(xhealth_node);
typedef struct mr_xhealth_node {
    mr_object_t parent;
    mr_list_t list;
    struct mr_xhealth *owner;
    mr_xhealth_node_config_t config;
    mr_tick_t last_feed;
    mr_err_t last_err;
    mr_uint16_t fail_cnt;
    mr_uint8_t recover_cnt;
    mr_uint8_t state;
    mr_uint8_t fault_flags;
    mr_bool_t enabled;
    mr_bool_t fatal_latched;
} mr_xhealth_node_t;

/* XHealth type */
MR_CLAZZES_EXPORT(xhealth);
typedef struct mr_xhealth {
    mr_object_t parent;
    mr_list_t nodes;
    mr_list_t *poll_next;
    mr_list_t *iter_next;
    const mr_xhealth_ops_t *ops;
    void *priv;
    mr_uint8_t state;
    mr_bool_t polling;
} mr_xhealth_t;

/**
 * @brief This macro function gets the name of an xhealth node.
 *
 * @param _node The xhealth node.
 * @return The node name string.
 */
#define MR_XHEALTH_NODE_NAME(_node)     ((_node)->config.name)

/**
 * @brief This macro function gets the current state of an xhealth node.
 *
 * @param _node The xhealth node.
 * @return The node health state.
 */
#define MR_XHEALTH_NODE_STATE(_node)    ((mr_xhealth_state_t)((_node)->state))

/**
 * @brief This macro function gets the last error of an xhealth node.
 *
 * @param _node The xhealth node.
 * @return The last error code.
 */
#define MR_XHEALTH_NODE_ERR(_node)      ((_node)->last_err)

/**
 * @brief This macro function gets the fault source bitmask of an xhealth node.
 *
 * @param _node The xhealth node.
 * @return Bitmask of MR_XHEALTH_FAULT_* flags.
 */
#define MR_XHEALTH_NODE_FAULTS(_node)   ((_node)->fault_flags)

/**
 * @brief This macro function gets the consecutive failure count of a node.
 *
 * @param _node The xhealth node.
 * @return The consecutive failure count.
 */
#define MR_XHEALTH_NODE_FAIL_CNT(_node) ((_node)->fail_cnt)

/**
 * @brief This macro function gets the recovery attempt count of a node.
 *
 * @param _node The xhealth node.
 * @return The recovery attempt count.
 */
#define MR_XHEALTH_NODE_RECOVER_CNT(_node)                                     \
    ((_node)->recover_cnt)

/**
 * @brief This function initializes an xhealth.
 *
 * @param health The xhealth.
 * @param ops The xhealth operations (optional, may be MR_NULL).
 * @param priv The private data passed to ops callbacks.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xhealth_init(mr_xhealth_t *health, const mr_xhealth_ops_t *ops,
                         void *priv);

/**
 * @brief This function creates an xhealth.
 *
 * @param ops The xhealth operations (optional, may be MR_NULL).
 * @param priv The private data passed to ops callbacks.
 * @return The xhealth on success, MR_NULL on failure.
 */
mr_xhealth_t *mr_xhealth_create(const mr_xhealth_ops_t *ops, void *priv);

/**
 * @brief This function deletes an xhealth.
 *
 * @param health The xhealth.
 * @return 0 on success, a negative error code on failure.
 *
 * @note All registered nodes are detached automatically.
 */
mr_err_t mr_xhealth_del(mr_xhealth_t *health);

/**
 * @brief This function gets an xhealth reference.
 *
 * @param health The xhealth.
 * @return The xhealth on success, MR_NULL on failure.
 */
MR_INLINE mr_xhealth_t *mr_xhealth_get(mr_xhealth_t *health) {
    /* Get xhealth reference */
    return (mr_xhealth_t *)mr_object_get((mr_object_t *)health);
}

/**
 * @brief This function puts an xhealth reference.
 *
 * @param health The xhealth.
 * @return MR_TRUE on end of life cycle, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_xhealth_put(mr_xhealth_t *health) {
    /* Put xhealth reference */
    return mr_object_put((mr_object_t *)health);
}

/**
 * @brief This function initializes an xhealth node.
 *
 * @param node The xhealth node.
 * @param config The node configuration.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xhealth_node_init(mr_xhealth_node_t *node,
                              const mr_xhealth_node_config_t *config);

/**
 * @brief This function creates an xhealth node.
 *
 * @param config The node configuration.
 * @return The xhealth node on success, MR_NULL on failure.
 */
mr_xhealth_node_t *mr_xhealth_node_create(
    const mr_xhealth_node_config_t *config);

/**
 * @brief This function deletes an xhealth node.
 *
 * @param node The xhealth node.
 * @return 0 on success, a negative error code on failure.
 *
 * @note If registered, the node is unregistered automatically.
 */
mr_err_t mr_xhealth_node_del(mr_xhealth_node_t *node);

/**
 * @brief This function gets an xhealth node reference.
 *
 * @param node The xhealth node.
 * @return The xhealth node on success, MR_NULL on failure.
 */
MR_INLINE mr_xhealth_node_t *mr_xhealth_node_get(mr_xhealth_node_t *node) {
    /* Get node reference */
    return (mr_xhealth_node_t *)mr_object_get((mr_object_t *)node);
}

/**
 * @brief This function puts an xhealth node reference.
 *
 * @param node The xhealth node.
 * @return MR_TRUE on end of life cycle, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_xhealth_node_put(mr_xhealth_node_t *node) {
    /* Put node reference */
    return mr_object_put((mr_object_t *)node);
}

/**
 * @brief This function registers a node to an xhealth.
 *
 * @param health The xhealth.
 * @param node The xhealth node.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xhealth_register(mr_xhealth_t *health, mr_xhealth_node_t *node);

/**
 * @brief This function unregisters a node from its xhealth.
 *
 * @param node The xhealth node.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xhealth_unregister(mr_xhealth_node_t *node);

/**
 * @brief This function enables or disables monitoring for a node.
 *
 * @param node The xhealth node.
 * @param enable MR_TRUE to enable, MR_FALSE to pause monitoring.
 * @return 0 on success, a negative error code on failure.
 *
 * @note Disabling excludes the node from poll and aggregation; re-enabling
 * refreshes its heartbeat timestamp.
 */
mr_err_t mr_xhealth_enable(mr_xhealth_node_t *node, mr_bool_t enable);

/**
 * @brief This function feeds the heartbeat of a node.
 *
 * @param node The xhealth node.
 * @return 0 on success, a negative error code on failure.
 *
 * @note Safe to call from ISR context.
 */
mr_err_t mr_xhealth_feed(mr_xhealth_node_t *node);

/**
 * @brief This function reports a business status for a node.
 *
 * @param node The xhealth node.
 * @param err 0 to clear recoverable fault state, or a non-zero error code.
 * @return 0 on success, a negative error code on failure.
 *
 * @note Safe to call from ISR context. Does not clear a latched fatal fault.
 */
mr_err_t mr_xhealth_report(mr_xhealth_node_t *node, mr_err_t err);

/**
 * @brief This function reports a fatal fault for a node immediately.
 *
 * @param node The xhealth node.
 * @param err The fatal error code (if 0, -MR_EIO is recorded).
 * @return 0 on success, a negative error code on failure.
 *
 * @note Safe to call from ISR context. Latches fatal state until re-registered.
 */
mr_err_t mr_xhealth_report_fatal(mr_xhealth_node_t *node, mr_err_t err);

/**
 * @brief This function polls all registered nodes and evaluates system health.
 *
 * @param health The xhealth.
 * @return The aggregated system health state.
 *
 * @note Must not be called from ISR context. Callbacks run outside internal
 * locks.
 */
mr_xhealth_state_t mr_xhealth_poll(mr_xhealth_t *health);

/**
 * @brief This function gets the last evaluated system health state.
 *
 * @param health The xhealth.
 * @return The system health state.
 */
mr_xhealth_state_t mr_xhealth_get_state(const mr_xhealth_t *health);

/**
 * @brief This function gets the current state of a node.
 *
 * @param node The xhealth node.
 * @return The node health state.
 */
mr_xhealth_state_t mr_xhealth_node_get_state(const mr_xhealth_node_t *node);

/**
 * @brief This function gets the last recorded error of a node.
 *
 * @param node The xhealth node.
 * @return The last error code.
 */
mr_err_t mr_xhealth_node_get_err(const mr_xhealth_node_t *node);

/**
 * @brief This function iterates over all registered xhealth nodes.
 *
 * @param health The xhealth.
 * @param iter The iteration callback (return non-zero to stop early).
 * @param param The user parameter passed to iter.
 * @return 0 on success, a negative error code on failure.
 *
 * @note Callbacks run outside internal locks. Nested calls on the same xhealth
 * return -MR_EBUSY.
 */
mr_err_t mr_xhealth_foreach(mr_xhealth_t *health, mr_xhealth_iter_t *iter,
                            void *param);

/**
 * @brief This function returns a human-readable name for a health state.
 *
 * @param state The health state.
 * @return The state name string.
 */
const char *mr_xhealth_state_name(mr_xhealth_state_t state);
#endif /* defined(MR_USE_MODULE_XHEALTH) */

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_MODULE_XHEALTH_H__ */