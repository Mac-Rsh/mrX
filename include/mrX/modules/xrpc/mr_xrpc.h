/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __MR_MODULE_XRPC_H__
#define __MR_MODULE_XRPC_H__

#include <mrX/mr_config.h>
#if defined(MR_USE_MODULE_XRPC)
#include <mrX/modules/xrpc/mr_xrpc_idl.h>
#include <mrX/kernel/mr_spinlock.h>
#include <mrX/kernel/mr_hashmap.h>
#include <mrX/kernel/mr_service.h>
#include <mrX/kernel/mr_timer.h>
#include <mrX/kernel/mr_fifo.h>
#endif /* defined(MR_USE_MODULE_XRPC) */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup Xrpc
 * @{
 */

#if defined(MR_USE_MODULE_XRPC)
struct mr_xrpc_session;
struct mr_xrpc_call;
struct mr_xrpc_sub;
struct mr_xrpc;

/* Xrpc frame flags definition */
#define MR_XRPC_FRAME_FLAG_CHECKSUM     (1U << 0)

/* Xrpc subscribe value definition */
#define MR_XRPC_SUBSCRIBE_CONTINUOUS    (1U << 31)

/* Xrpc call flags definition */
#define MR_XRPC_CALL_LOCAL              (1U << 0)
#define MR_XRPC_CALL_REMOTE             (1U << 1)
#define MR_XRPC_CALL_PUBLIC             (MR_XRPC_CALL_LOCAL | MR_XRPC_CALL_REMOTE)

/* Xrpc wire endian definition */
#if !defined(MR_XRPC_BIG_ENDIAN)
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define MR_XRPC_BIG_ENDIAN              (1)
#elif defined(__BIG_ENDIAN__) || defined(__ARMEB__) || defined(__MIPSEB__)
#define MR_XRPC_BIG_ENDIAN              (1)
#else
#define MR_XRPC_BIG_ENDIAN              (0)
#endif /* byte order detection */
#endif /* !defined(MR_XRPC_BIG_ENDIAN) */

/* Xrpc little endian conversion definition */
#if MR_XRPC_BIG_ENDIAN
#define MR_XRPC_LE16(_v)                MR_BSWAP16(_v)
#define MR_XRPC_LE32(_v)                MR_BSWAP32(_v)
#define MR_XRPC_LE64(_v)                MR_BSWAP64(_v)
#else
#define MR_XRPC_LE16(_v)                ((mr_uint16_t)(_v))
#define MR_XRPC_LE32(_v)                ((mr_uint32_t)(_v))
#define MR_XRPC_LE64(_v)                ((mr_uint64_t)(_v))
#endif /* MR_XRPC_BIG_ENDIAN */

/* Xrpc message definition */
typedef enum mr_xrpc_msg_type {
    MR_XRPC_MSG_REQUEST,
    MR_XRPC_MSG_RESPONSE,
    MR_XRPC_MSG_ONEWAY,
    MR_XRPC_MSG_SUBSCRIBE,
    MR_XRPC_MSG_UNSUBSCRIBE,
    MR_XRPC_MSG_STREAM,
} mr_xrpc_msg_type_t;

/* Xrpc session state definition */
typedef enum mr_xrpc_session_state {
    MR_XRPC_SESSION_STATE_FREE,
    MR_XRPC_SESSION_STATE_PENDING,
    MR_XRPC_SESSION_STATE_DISPATCHING,
    MR_XRPC_SESSION_STATE_HELD,
    MR_XRPC_SESSION_STATE_ENCODING,
    MR_XRPC_SESSION_STATE_READY,
    MR_XRPC_SESSION_STATE_SENDING,
    MR_XRPC_SESSION_STATE_DONE,
    MR_XRPC_SESSION_STATE_RELEASING,
} mr_xrpc_session_state_t;

/* Xrpc subscription state definition */
typedef enum mr_xrpc_sub_state {
    MR_XRPC_SUB_STATE_FREE,
    MR_XRPC_SUB_STATE_WAITING,
    MR_XRPC_SUB_STATE_INFLIGHT,
} mr_xrpc_sub_state_t;

/* Xrpc receive state definition */
typedef enum mr_xrpc_recv_state {
    MR_XRPC_RECV_STATE_SYNC,
    MR_XRPC_RECV_STATE_PAYLOAD,
    MR_XRPC_RECV_STATE_CHECKSUM,
} mr_xrpc_recv_state_t;

/* Xrpc frame value type */
typedef union mr_xrpc_frame_value {
    mr_uint32_t subscribe;
    mr_int32_t result;
} mr_xrpc_frame_value_t;

/* Xrpc wire frame header */
typedef struct mr_xrpc_frame {
    mr_uint8_t header[2];
    mr_uint8_t version;
    mr_uint8_t type;
    mr_uint16_t flags;
    mr_uint16_t hdr_checksum;
    mr_uint32_t session;
    mr_uint16_t service;
    mr_uint16_t method;
    mr_uint32_t payload_size;
    mr_xrpc_frame_value_t value;
} MR_PACKED mr_xrpc_frame_t;

/* Xrpc transfer progress */
typedef struct mr_xrpc_buf {
    mr_uint32_t size;
    mr_uint32_t off;
} mr_xrpc_buf_t;

/* Xrpc request type */
typedef struct mr_xrpc_request {
    mr_uint8_t type;
    mr_uint16_t flags;
    mr_uint32_t session;
    mr_uint16_t service;
    mr_uint16_t method;
    mr_uint32_t size;
    mr_xrpc_frame_value_t value;
    mr_uint32_t capacity;
    void *payload;
} mr_xrpc_request_t;

/* Xrpc response type */
typedef struct mr_xrpc_response {
    mr_uint32_t capacity;
    mr_uint32_t size;
    void *payload;
} mr_xrpc_response_t;

/* Xrpc session operations type */
typedef struct mr_xrpc_session_ops {
    void (*complete)(struct mr_xrpc_session *session, mr_err_t result,
                     void *owner);
    void (*release)(struct mr_xrpc_session *session, void *owner);
} mr_xrpc_session_ops_t;

/* Xrpc session type */
typedef struct mr_xrpc_session {
    const struct mr_xrpc_call *call;
    struct mr_xrpc_sub *sub;
    struct mr_xrpc *xrpc;
    mr_list_t list;
    mr_xrpc_request_t request;
    mr_xrpc_response_t response;
    mr_err_t result;
    mr_uint8_t state;
    mr_uint8_t flags;
    const mr_xrpc_session_ops_t *ops;
    void *owner;
} mr_xrpc_session_t;

/* Xrpc subscription slot */
typedef struct mr_xrpc_sub {
    const struct mr_xrpc_call *call;
    mr_xrpc_session_t *session;
    mr_list_t list;
    void *req_payload;
    mr_tick_t deadline;
    mr_uint32_t session_id;
    mr_uint32_t subscribe;
    mr_uint16_t flags;
    mr_uint8_t state;
    mr_uint8_t bits;
} mr_xrpc_sub_t;

/* Xrpc static buffer pool type */
typedef struct mr_xrpc_pool {
#if !defined(MR_CFG_MODULE_XRPC_POOL_SIZE)
#define MR_CFG_MODULE_XRPC_POOL_SIZE    (1024U)
#endif /* !defined(MR_CFG_MODULE_XRPC_POOL_SIZE) */
#if (MR_CFG_MODULE_XRPC_POOL_SIZE < 64U)
#error "Xrpc static buffer pool must be at least 64 bytes"
#endif /* (MR_CFG_MODULE_XRPC_POOL_SIZE < 64U) */
    mr_uint64_t buf[(MR_CFG_MODULE_XRPC_POOL_SIZE + 7U) / 8U];
    mr_uint32_t size;
    mr_uint32_t used;
} mr_xrpc_pool_t;

/* Xrpc receive type */
typedef struct mr_xrpc_recv {
#if !defined(MR_CFG_MODULE_XRPC_FIFO_SIZE)
#define MR_CFG_MODULE_XRPC_FIFO_SIZE    (256U)
#endif /* !defined(MR_CFG_MODULE_XRPC_FIFO_SIZE) */
#if (MR_CFG_MODULE_XRPC_FIFO_SIZE < 24U)
#error "Xrpc receive FIFO must hold a frame header (24 bytes)"
#endif /* (MR_CFG_MODULE_XRPC_FIFO_SIZE < 24U) */
    mr_uint8_t buf[MR_CFG_MODULE_XRPC_FIFO_SIZE];
    mr_xrpc_session_t *session;
    mr_xrpc_recv_state_t state;
    mr_uint32_t off;
    mr_fifo_t fifo;
} mr_xrpc_recv_t;

/* Xrpc send type */
typedef struct mr_xrpc_send {
    mr_uint8_t frame[sizeof(mr_xrpc_frame_t) + sizeof(mr_uint16_t)];
    mr_xrpc_session_t *session;
    mr_atomic_t running;
    mr_xrpc_buf_t xfer;
    mr_list_t ready;
} mr_xrpc_send_t;

/* Xrpc subscription table type */
typedef struct mr_xrpc_subs {
#if !defined(MR_CFG_MODULE_XRPC_SUBS_NUM)
#define MR_CFG_MODULE_XRPC_SUBS_NUM     (2U)
#endif /* !defined(MR_CFG_MODULE_XRPC_SUBS_NUM) */
#if (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U)
    mr_xrpc_sub_t slots[MR_CFG_MODULE_XRPC_SUBS_NUM];
#endif /* (MR_CFG_MODULE_XRPC_SUBS_NUM > 0U) */
    mr_timer_t timer;
    mr_list_t tlist;
    mr_list_t list;
} mr_xrpc_subs_t;

/* Xrpc transport operations */
typedef struct mr_xrpc_ops {
    mr_ssize_t (*send)(void *priv, const void *buf, mr_uint32_t size);
    mr_err_t (*flush)(void *priv);
} mr_xrpc_ops_t;

#if defined(MR_USE_MODULE_XRPC_HOOK)
/* Xrpc executor event type */
typedef enum mr_xrpc_event {
    MR_XRPC_EVENT_EXECUTE,
    MR_XRPC_EVENT_POLL,
    MR_XRPC_EVENT_MAX,
} mr_xrpc_event_t;

/* Xrpc hook type */
typedef struct mr_xrpc_hook {
    void (*suspend)(struct mr_xrpc *xrpc, mr_xrpc_event_t event, void *param);
    void (*wakeup)(struct mr_xrpc *xrpc, mr_xrpc_event_t event, void *param);
    void *param;
} mr_xrpc_hook_t;
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

/* Xrpc type */
MR_CLAZZES_EXPORT(xrpc);
typedef struct mr_xrpc {
    mr_object_t parent;
    mr_spinlock_t lock;
    mr_atomic_t dying;
#if !defined(MR_CFG_MODULE_XRPC_SESSION_NUM)
#define MR_CFG_MODULE_XRPC_SESSION_NUM  (2U)
#endif /* !defined(MR_CFG_MODULE_XRPC_SESSION_NUM) */
    mr_xrpc_session_t sessions[MR_CFG_MODULE_XRPC_SESSION_NUM];
    mr_list_t session_pending;
    mr_list_t session_free;
    mr_xrpc_pool_t pool;
    mr_xrpc_recv_t recv;
    mr_xrpc_send_t send;
    mr_xrpc_subs_t subs;
#if defined(MR_USE_MODULE_XRPC_HOOK)
    const mr_xrpc_hook_t *hook;
    mr_atomic_t depth[MR_XRPC_EVENT_MAX];
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */
    mr_uint16_t access;
    const mr_xrpc_ops_t *ops;
    void *priv;
} mr_xrpc_t;

/* Xrpc method type */
typedef mr_err_t(mr_xrpc_decode_t)(mr_xrpc_session_t *session);
typedef mr_err_t(mr_xrpc_invoke_t)(mr_xrpc_session_t *session);
typedef mr_err_t(mr_xrpc_encode_t)(mr_xrpc_session_t *session);

/* Xrpc call type */
typedef struct mr_xrpc_call {
    mr_hashnode_t *hashnode;
    mr_xrpc_decode_t *decode;
    mr_xrpc_invoke_t *invoke;
    mr_xrpc_encode_t *encode;
    mr_uint32_t req_size;
    mr_uint32_t resp_size;
    mr_uint16_t service;
    mr_uint16_t method;
    mr_uint16_t flags;
} mr_xrpc_call_t;

/**
 * @brief This macro function defines and exports an xrpc call.
 *
 * @param _name The xrpc call name.
 * @param _decode The xrpc decode function.
 * @param _invoke The xrpc invoke function.
 * @param _encode The xrpc encode function.
 * @param _service_id The xrpc service ID.
 * @param _method_id The xrpc method ID.
 * @param _flags The xrpc call visibility flags (MR_XRPC_CALL_*).
 * @param _req_size The unpacked request struct size in bytes.
 * @param _resp_size The unpacked response struct size in bytes.
 */
#define MR_XRPC_EXPORT(_name, _decode, _invoke, _encode, _service_id,          \
                       _method_id, _flags, _req_size, _resp_size)              \
    __MR_XRPC_EXPORT(_name, _decode, _invoke, _encode, _service_id,            \
                     _method_id, _flags, _req_size, _resp_size, "1")
#define __MR_XRPC_EXPORT(_name, _decode, _invoke, _encode, _service_id,        \
                         _method_id, _flags, _req_size, _resp_size, _level)    \
    static mr_hashnode_t MR_CAT(__mr_xrpc_call_hashnode_, _name);              \
    MR_USED const mr_xrpc_call_t MR_CAT(__mr_xrpc_call_, _name)                \
        MR_SECTION_SORT("mr_xrpc", _level) = {                                 \
        .hashnode = &MR_CAT(__mr_xrpc_call_hashnode_, _name),                  \
        .decode = (_decode),                                                   \
        .invoke = (_invoke),                                                   \
        .encode = (_encode),                                                   \
        .req_size = (_req_size),                                               \
        .resp_size = (_resp_size),                                             \
        .service = (_service_id),                                              \
        .method = (_method_id),                                                \
        .flags = (_flags),                                                     \
    }

/**
 * @brief This macro function defines an xrpc entry.
 *
 * @param _service The xrpc service name.
 * @param _method The xrpc method name.
 */
#define MR_XRPC(_service, _method)                                             \
    MR_CAT(__MR_XRPC_ENTRY_, _service, _, _method)

/**
 * @brief This function initializes an xrpc object.
 *
 * @param xrpc The xrpc object.
 * @param ops The xrpc operations(MR_NULL for local xrpc).
 * @param priv The xrpc private data.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_init(mr_xrpc_t *xrpc, const mr_xrpc_ops_t *ops, void *priv);

/**
 * @brief This function creates an xrpc object.
 *
 * @param ops The xrpc operations(MR_NULL for local xrpc).
 * @param priv The xrpc private data.
 * @return The xrpc object on success, MR_NULL on failure.
 */
mr_xrpc_t *mr_xrpc_create(const mr_xrpc_ops_t *ops, void *priv);

/**
 * @brief This function deletes an xrpc object.
 *
 * @param xrpc The xrpc object.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_del(mr_xrpc_t *xrpc);

/**
 * @brief This function inputs data to an xrpc.
 *
 * @param xrpc The xrpc object.
 * @param data The input data.
 * @param size The input data size(bytes).
 * @return The input size on success, -MR_EAGAIN if the FIFO lacks space, or
 * another negative error code on failure.
 */
mr_ssize_t mr_xrpc_input(mr_xrpc_t *xrpc, const void *data, mr_uint32_t size);

/**
 * @brief This function submits an xrpc session.
 *
 * @param xrpc The xrpc object.
 * @param session The xrpc session.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_submit(mr_xrpc_t *xrpc, mr_xrpc_session_t *session);

/**
 * @brief This function executes pending xrpc operations.
 *
 * @param xrpc The xrpc object.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_execute(mr_xrpc_t *xrpc);

/**
 * @brief This function flushes pending xrpc data.
 *
 * @param xrpc The xrpc object.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_flush(mr_xrpc_t *xrpc);

/**
 * @brief This function polls xrpc subscriptions.
 *
 * @param xrpc The xrpc object.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_poll(mr_xrpc_t *xrpc);

/**
 * @brief This function initializes an xrpc session.
 *
 * @param session The xrpc session.
 * @param ops The xrpc session operations.
 * @param owner The xrpc session owner.
 */
void mr_xrpc_session_init(mr_xrpc_session_t *session,
                          const mr_xrpc_session_ops_t *ops, void *owner);

/**
 * @brief This function holds an xrpc session.
 *
 * @param session The xrpc session.
 * @return 0 on success, -MR_EBUSY if no remote hold slot is available, or
 * another negative error code on failure.
 */
mr_err_t mr_xrpc_session_hold(mr_xrpc_session_t *session);

/**
 * @brief This function replies to an xrpc session.
 *
 * @param session The xrpc session.
 * @param result The xrpc result.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_session_reply(mr_xrpc_session_t *session, mr_err_t result);

/**
 * @brief This function consumes an xrpc session result.
 *
 * @param session The xrpc session.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_session_consume(mr_xrpc_session_t *session);

/**
 * @brief This function cancels an xrpc session.
 *
 * @param session The xrpc session.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_session_cancel(mr_xrpc_session_t *session);

/**
 * @brief This function drops a held xrpc session.
 *
 * @param session The xrpc session.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xrpc_session_drop(mr_xrpc_session_t *session);

/**
 * @brief This function sets the request of an xrpc session.
 *
 * @param session The xrpc session.
 * @param type The xrpc message type.
 * @param service The service ID.
 * @param method The method ID.
 * @param buf The request buffer.
 * @param size The request data size(bytes).
 * @param capacity The request buffer capacity(bytes).
 */
MR_INLINE void mr_xrpc_session_set_request(
    mr_xrpc_session_t *session, mr_xrpc_msg_type_t type, mr_uint16_t service,
    mr_uint16_t method, void *buf, mr_uint32_t size, mr_uint32_t capacity) {
    /* Check parameter */
    MR_ASSERT(session != MR_NULL);

    /* Set request */
    session->request.type = (mr_uint8_t)type;
    session->request.service = service;
    session->request.method = method;
    session->request.payload = buf;
    session->request.capacity = capacity;
    session->request.size = size;
}

/**
 * @brief This function sets the response of an xrpc session.
 *
 * @param session The xrpc session.
 * @param buf The response buffer.
 * @param capacity The response buffer capacity(bytes).
 */
MR_INLINE void mr_xrpc_session_set_response(mr_xrpc_session_t *session,
                                            void *buf, mr_uint32_t capacity) {
    /* Check parameter */
    MR_ASSERT(session != MR_NULL);

    /* Set response */
    session->response.payload = buf;
    session->response.capacity = capacity;
    session->response.size = 0U;
}

/**
 * @brief This function sets the access mask of an xrpc object.
 *
 * @param xrpc The xrpc object.
 * @param access The xrpc access mask.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_xrpc_access_set(mr_xrpc_t *xrpc, mr_uint16_t access) {
    /* Check parameter */
    MR_ASSERT((xrpc != MR_NULL) && MR_OBJECT_IS_INITED(xrpc));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xrpc, xrpc));

    /* Set access mask */
    xrpc->access = access;
    return 0;
}

#if defined(MR_USE_MODULE_XRPC_HOOK)
/**
 * @brief This function sets an xrpc hook.
 *
 * @param xrpc The xrpc object.
 * @param hook The xrpc hook.
 * @return 0 on success, a negative error code on failure.
 *
 * @note Recommend to use a semaphore with an initial value of 0 as the hook.
 */
MR_INLINE mr_err_t mr_xrpc_hook_set(mr_xrpc_t *xrpc,
                                    const mr_xrpc_hook_t *hook) {
    /* Check parameter */
    MR_ASSERT((xrpc != MR_NULL) && MR_OBJECT_IS_INITED(xrpc));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xrpc, xrpc));
    MR_ASSERT(hook != MR_NULL);

    /* Set xrpc hook */
    xrpc->hook = hook;
    return 0;
}
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

/**
 * @brief This function gets an xrpc object.
 *
 * @param xrpc The xrpc object.
 * @return The xrpc object on success, MR_NULL on failure.
 */
MR_INLINE mr_xrpc_t *mr_xrpc_get(mr_xrpc_t *xrpc) {
    /* Get xrpc reference */
    return (mr_xrpc_t *)mr_object_get((mr_object_t *)xrpc);
}

/**
 * @brief This function puts an xrpc object.
 *
 * @param xrpc The xrpc object.
 * @return MR_TRUE on end of life cycle, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_xrpc_put(mr_xrpc_t *xrpc) {
    /* Put xrpc reference */
    return mr_object_put((mr_object_t *)xrpc);
}
#endif /* defined(MR_USE_MODULE_XRPC) */

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_MODULE_XRPC_H__ */
