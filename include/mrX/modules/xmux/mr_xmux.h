/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __MR_MODULE_XMUX_H__
#define __MR_MODULE_XMUX_H__

#include <mrX/mr_config.h>
#if defined(MR_USE_MODULE_XMUX)
#include <mrX/kernel/mr_object.h>
#include <mrX/kernel/mr_fifo.h>
#include <mrX/kernel/mr_list.h>
#endif /* defined(MR_USE_MODULE_XMUX) */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup XMux
 * @{
 */

#if defined(MR_USE_MODULE_XMUX)
struct mr_xmux_ch;
struct mr_xmux;

/* XMux wire protocol definitions */
#define MR_XMUX_DELIMITER               (0x00U)
#define MR_XMUX_HEADER_SIZE             (2U)
#define MR_XMUX_CRC_MAX_SIZE            (4U)

/* XMux channel priority definitions (smaller value = higher priority) */
#define MR_XMUX_PRIO_CRITICAL           (0U)
#define MR_XMUX_PRIO_HIGH               (1U)
#define MR_XMUX_PRIO_NORMAL             (2U)
#define MR_XMUX_PRIO_LOW                (3U)

/* XMux default configuration */
#if defined(MR_USE_MODULE_XMUX_CRC16)
#define MR_XMUX_CRC_DEFAULT             MR_XMUX_CRC_16
#elif defined(MR_USE_MODULE_XMUX_CRC32)
#define MR_XMUX_CRC_DEFAULT             MR_XMUX_CRC_32
#else
#define MR_XMUX_CRC_DEFAULT             MR_XMUX_CRC_NONE
#endif

#define MR_XMUX_CONFIG_DEFAULT                                                 \
    {                                                                          \
        .tx_buf = MR_NULL,                                                     \
        .tx_buf_size = 0U,                                                     \
        .rx_buf = MR_NULL,                                                     \
        .rx_buf_size = 0U,                                                     \
        .mtu = 0U,                                                             \
        .rx_default = MR_NULL,                                                 \
        .crc = MR_XMUX_CRC_DEFAULT,                                            \
        .ops = MR_NULL,                                                        \
        .priv = MR_NULL,                                                       \
    }

/* XMux channel default configuration */
#define MR_XMUX_CH_CONFIG_DEFAULT                                              \
    {                                                                          \
        .id = 0U,                                                              \
        .prio = MR_XMUX_PRIO_NORMAL,                                           \
        .tx_buf = MR_NULL,                                                     \
        .tx_buf_size = 0U,                                                     \
        .rx_entry = MR_NULL,                                                   \
        .priv = MR_NULL,                                                       \
    }

/**
 * @brief This macro function calculates max COBS encoded size.
 *
 * @param _raw The raw unencoded frame length(bytes).
 * @return The max COBS encoded length(bytes, excluding delimiter).
 */
#define MR_XMUX_COBS_MAX_SIZE(_raw)                                            \
    ((mr_size_t)(_raw) + ((mr_size_t)(_raw) / 254U) + 1U)

/**
 * @brief This macro function calculates required TX staging buffer size.
 *
 * @param _mtu The max payload size per wire frame(bytes).
 * @return The required TX buffer size(bytes).
 */
#define MR_XMUX_TX_BUF_SIZE(_mtu)                                              \
    (MR_XMUX_COBS_MAX_SIZE(MR_XMUX_HEADER_SIZE + (mr_size_t)(_mtu)             \
                           + MR_XMUX_CRC_MAX_SIZE)                             \
     + 1U)

/**
 * @brief This macro function calculates required RX decode buffer size.
 *
 * @param _payload The max incoming payload size per frame(bytes).
 * @return The required RX buffer size(bytes).
 */
#define MR_XMUX_RX_BUF_SIZE(_payload)                                          \
    (MR_XMUX_HEADER_SIZE + (mr_size_t)(_payload) + MR_XMUX_CRC_MAX_SIZE)

/* XMux CRC mode type */
typedef enum mr_xmux_crc {
    MR_XMUX_CRC_NONE = 0,
    MR_XMUX_CRC_16 = 1,
    MR_XMUX_CRC_32 = 2,
} mr_xmux_crc_t;

/* XMux transport ops type */
typedef struct mr_xmux_ops {
    mr_ssize_t (*send)(void *priv, const mr_uint8_t *data, mr_size_t len);
    mr_err_t (*flush)(void *priv);
    void (*tx_kick)(void *priv);
} mr_xmux_ops_t;

/* XMux channel receive entry type */
typedef void(mr_xmux_rx_entry_t)(struct mr_xmux_ch *ch, const mr_uint8_t *data,
                                 mr_size_t len, void *priv);
/* XMux default receive entry type */
typedef void(mr_xmux_rx_default_entry_t)(struct mr_xmux *mux, mr_uint8_t ch_id,
                                         const mr_uint8_t *data, mr_size_t len,
                                         void *priv);

/* XMux configuration type */
typedef struct mr_xmux_config {
    mr_uint8_t *tx_buf;
    mr_size_t tx_buf_size;
    mr_uint8_t *rx_buf;
    mr_size_t rx_buf_size;
    mr_size_t mtu;
    mr_xmux_rx_default_entry_t *rx_default;
    mr_xmux_crc_t crc;
    const mr_xmux_ops_t *ops;
    void *priv;
} mr_xmux_config_t;

/* XMux channel configuration type */
typedef struct mr_xmux_ch_config {
    mr_uint8_t id;
    mr_uint8_t prio;
    mr_uint8_t *tx_buf;
    mr_size_t tx_buf_size;
    mr_xmux_rx_entry_t *rx_entry;
    void *priv;
} mr_xmux_ch_config_t;

/* XMux statistics type */
typedef struct mr_xmux_stats {
    mr_uint32_t tx_frames;
    mr_uint32_t tx_bytes;
    mr_uint32_t tx_drop;
    mr_uint32_t tx_eagain;
    mr_uint32_t tx_err;
    mr_uint32_t rx_frames;
    mr_uint32_t rx_bytes;
    mr_uint32_t rx_frame_err;
    mr_uint32_t rx_crc_err;
    mr_uint32_t rx_overflow;
    mr_uint32_t rx_drop;
} mr_xmux_stats_t;

/* XMux channel type */
MR_CLAZZES_EXPORT(xmux_ch);
typedef struct mr_xmux_ch {
    mr_object_t parent;
    mr_list_t list;
    struct mr_xmux *owner;
    mr_fifo_t tx_fifo;
    mr_xmux_rx_entry_t *rx_entry;
    void *priv;
    mr_uint32_t tx_drop;
    mr_uint8_t id;
    mr_uint8_t prio;
} mr_xmux_ch_t;

/* XMux type */
MR_CLAZZES_EXPORT(xmux);
typedef struct mr_xmux {
    mr_object_t parent;
    mr_list_t channels;
    const mr_xmux_ops_t *ops;
    void *priv;
    mr_xmux_rx_default_entry_t *rx_default;
    mr_uint8_t *tx_buf;
    mr_size_t tx_cap;
    mr_size_t tx_len;
    mr_size_t tx_pos;
    mr_size_t tx_payload_len;
    mr_size_t mtu;
    mr_uint8_t *rx_buf;
    mr_size_t rx_cap;
    mr_size_t rx_len;
    mr_xmux_stats_t stats;
    mr_uint8_t crc_mode;
    mr_uint8_t rx_state;
    mr_uint8_t rx_code;
    mr_uint8_t rx_block;
    mr_bool_t tx_resync;
    mr_bool_t tx_active;
    mr_bool_t rx_active;
    mr_bool_t closing;
} mr_xmux_t;

/**
 * @brief This macro function gets the channel ID.
 *
 * @param _ch The xmux channel.
 * @return The channel ID.
 */
#define MR_XMUX_CH_ID(_ch)              ((_ch)->id)

/**
 * @brief This macro function gets the channel priority.
 *
 * @param _ch The xmux channel.
 * @return The channel priority(smaller value = higher priority).
 */
#define MR_XMUX_CH_PRIO(_ch)            ((_ch)->prio)

/**
 * @brief This macro function gets the owning xmux of a channel.
 *
 * @param _ch The xmux channel.
 * @return The owning xmux, or MR_NULL if unregistered.
 */
#define MR_XMUX_CH_OWNER(_ch)           ((_ch)->owner)

/**
 * @brief This macro function gets the dropped TX bytes of a channel.
 *
 * @param _ch The xmux channel.
 * @return The dropped TX byte count.
 */
#define MR_XMUX_CH_TX_DROP(_ch)         ((_ch)->tx_drop)

/**
 * @brief This function initializes an xmux.
 *
 * @param mux The xmux.
 * @param config The xmux configuration.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_init(mr_xmux_t *mux, const mr_xmux_config_t *config);

/**
 * @brief This function deletes an xmux.
 *
 * @param mux The xmux.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_del(mr_xmux_t *mux);

/**
 * @brief This function gets an xmux object reference.
 *
 * @param mux The xmux.
 * @return The xmux on success, MR_NULL on failure.
 */
MR_INLINE mr_xmux_t *mr_xmux_get(mr_xmux_t *mux) {
    return (mr_xmux_t *)mr_object_get((mr_object_t *)mux);
}

/**
 * @brief This function puts an xmux object reference.
 *
 * @param mux The xmux.
 * @return MR_TRUE if the object was released, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_xmux_put(mr_xmux_t *mux) {
    return mr_object_put((mr_object_t *)mux);
}

/**
 * @brief This function initializes an xmux channel.
 *
 * @param ch The xmux channel.
 * @param config The xmux channel configuration.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_ch_init(mr_xmux_ch_t *ch, const mr_xmux_ch_config_t *config);

/**
 * @brief This function deletes an xmux channel.
 *
 * @param ch The xmux channel.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_ch_del(mr_xmux_ch_t *ch);

/**
 * @brief This function gets an xmux channel object reference.
 *
 * @param ch The xmux channel.
 * @return The xmux channel on success, MR_NULL on failure.
 */
MR_INLINE mr_xmux_ch_t *mr_xmux_ch_get(mr_xmux_ch_t *ch) {
    return (mr_xmux_ch_t *)mr_object_get((mr_object_t *)ch);
}

/**
 * @brief This function puts an xmux channel object reference.
 *
 * @param ch The xmux channel.
 * @return MR_TRUE if the object was released, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_xmux_ch_put(mr_xmux_ch_t *ch) {
    return mr_object_put((mr_object_t *)ch);
}

/**
 * @brief This function registers a channel into an xmux.
 *
 * @param mux The xmux.
 * @param ch The xmux channel.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_register(mr_xmux_t *mux, mr_xmux_ch_t *ch);

/**
 * @brief This function unregisters a channel from its xmux.
 *
 * @param ch The xmux channel.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_unregister(mr_xmux_ch_t *ch);

/**
 * @brief This function finds a registered channel by ID.
 *
 * @param mux The xmux.
 * @param id The channel ID.
 * @return The xmux channel on success, MR_NULL on failure.
 */
mr_xmux_ch_t *mr_xmux_find(mr_xmux_t *mux, mr_uint8_t id);

/**
 * @brief This function writes data into a channel TX FIFO.
 *
 * @param ch The xmux channel.
 * @param data The data buffer.
 * @param len The data length(bytes).
 * @return The actual written length(bytes), or a negative error code on failure.
 */
mr_ssize_t mr_xmux_ch_write(mr_xmux_ch_t *ch, const void *data, mr_size_t len);

/**
 * @brief This function gets the pending TX length of a channel.
 *
 * @param ch The xmux channel.
 * @return The pending TX length(bytes).
 */
mr_size_t mr_xmux_ch_tx_pending(mr_xmux_ch_t *ch);

/**
 * @brief This function drives priority-scheduled framing and transmission.
 *
 * @param mux The xmux.
 * @return 0 on success, -MR_EAGAIN if transport is busy, or a negative error
 *         code on failure.
 */
mr_err_t mr_xmux_tx_poll(mr_xmux_t *mux);

/**
 * @brief This function checks whether an xmux has pending TX data.
 *
 * @param mux The xmux.
 * @return MR_TRUE if TX data is pending, MR_FALSE otherwise.
 */
mr_bool_t mr_xmux_tx_pending(mr_xmux_t *mux);

/**
 * @brief This function resets all pending TX state and channel TX FIFOs.
 *
 * @param mux The xmux.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_tx_reset(mr_xmux_t *mux);

/**
 * @brief This function feeds raw physical stream bytes into an xmux.
 *
 * @param mux The xmux.
 * @param data The incoming data buffer.
 * @param len The incoming data length(bytes).
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_input(mr_xmux_t *mux, const void *data, mr_size_t len);

/**
 * @brief This function resets the RX framing state machine.
 *
 * @param mux The xmux.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_rx_reset(mr_xmux_t *mux);

/**
 * @brief This function gets a snapshot of xmux statistics.
 *
 * @param mux The xmux.
 * @param stats The statistics buffer.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_stats_get(mr_xmux_t *mux, mr_xmux_stats_t *stats);

/**
 * @brief This function resets xmux statistics to zero.
 *
 * @param mux The xmux.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xmux_stats_reset(mr_xmux_t *mux);
#endif /* defined(MR_USE_MODULE_XMUX) */

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_MODULE_XMUX_H__ */
