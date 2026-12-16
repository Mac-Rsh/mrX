/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __MR_DRIVER_CAN_H__
#define __MR_DRIVER_CAN_H__

#include <mrX/mr_config.h>
#if defined(MR_USE_DRIVER_CAN)
#include <mrX/drivers/mr_driver.h>
#endif /* defined(MR_USE_DRIVER_CAN) */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup Drivers-CAN
 * @{
 */

#if defined(MR_USE_DRIVER_CAN)
/* CAN wait event definition */
#define MR_CAN_WAIT_RX_READY            (1U << 0)
#define MR_CAN_WAIT_TX_DONE             (1U << 1)
#define MR_CAN_WAIT_TX_ERROR            (1U << 2)
#define MR_CAN_WAIT_RX_OVERFLOW         (1U << 3)
#define MR_CAN_WAIT_STATE_CHANGE        (1U << 4)
#define MR_CAN_WAIT_BUS_ERROR           (1U << 5)

/* CAN transmit event flag definition */
#define MR_CAN_TX_NONE                  (0U)
#define MR_CAN_TX_ABORTED               (1U << 0)
#define MR_CAN_TX_ARB_LOST              (1U << 1)
#define MR_CAN_TX_BUS_ERROR             (1U << 2)
#define MR_CAN_TX_BUS_OFF               (1U << 3)

/* CAN frame definition */
#define MR_CAN_STD_ID_MAX               (0x7ffU)
#define MR_CAN_EXT_ID_MAX               (0x1fffffffU)
#define MR_CAN_CLASSIC_DATA_MAX         (8U)
#define MR_CAN_FD_DATA_MAX              (64U)
#if !defined(MR_USE_DRIVER_CAN_FD)
#define MR_CAN_DATA_MAX                 MR_CAN_CLASSIC_DATA_MAX
#else
#define MR_CAN_DATA_MAX                 MR_CAN_FD_DATA_MAX
#endif /* !defined(MR_USE_DRIVER_CAN_FD) */
#define MR_CAN_DLC_INVALID              (0xffU)

/* CAN frame flag definition */
#define MR_CAN_FRAME_IDE                (1U << 0)
#define MR_CAN_FRAME_RTR                (1U << 1)
#if defined(MR_USE_DRIVER_CAN_FD)
#define MR_CAN_FRAME_FDF                (1U << 2)
#define MR_CAN_FRAME_BRS                (1U << 3)
#define MR_CAN_FRAME_ESI                (1U << 4)
#endif /* defined(MR_USE_DRIVER_CAN_FD) */

/* CAN filter flag definition */
#define MR_CAN_FILTER_IDE               (1U << 0)
#define MR_CAN_FILTER_RTR               (1U << 1)
#define MR_CAN_FILTER_RTR_MASK          (1U << 2)

/* CAN bus error definition */
#define MR_CAN_ERR_NONE                 (0U)
#define MR_CAN_ERR_STUFF                (1U << 0)
#define MR_CAN_ERR_FORM                 (1U << 1)
#define MR_CAN_ERR_ACK                  (1U << 2)
#define MR_CAN_ERR_BIT0                 (1U << 3)
#define MR_CAN_ERR_BIT1                 (1U << 4)
#define MR_CAN_ERR_CRC                  (1U << 5)

/* CAN mode definition */
typedef enum mr_can_mode {
    MR_CAN_MODE_NORMAL,
    MR_CAN_MODE_SILENT,
    MR_CAN_MODE_EXT_LOOPBACK,
    MR_CAN_MODE_INT_LOOPBACK,
} mr_can_mode_t;

/* CAN timing phase definition */
typedef enum mr_can_phase {
    MR_CAN_PHASE_NOMINAL,
#if defined(MR_USE_DRIVER_CAN_FD)
    MR_CAN_PHASE_DATA,
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
} mr_can_phase_t;

#if defined(MR_USE_DRIVER_CAN_FD)
/* CAN TDC mode definition */
typedef enum mr_can_tdc_mode {
    MR_CAN_TDC_OFF,
    MR_CAN_TDC_AUTO,
    MR_CAN_TDC_MANUAL,
} mr_can_tdc_mode_t;
#endif /* defined(MR_USE_DRIVER_CAN_FD) */

/* CAN bus state definition */
typedef enum mr_can_bus_state {
    MR_CAN_STATE_STOPPED,
    MR_CAN_STATE_ACTIVE,
    MR_CAN_STATE_WARNING,
    MR_CAN_STATE_PASSIVE,
    MR_CAN_STATE_BUS_OFF,
} mr_can_bus_state_t;

/* CAN configuration type */
typedef struct mr_can_config {
    mr_uint32_t bitrate;
    mr_uint16_t sample_point;
#if defined(MR_USE_DRIVER_CAN_FD)
    mr_uint32_t data_bitrate;
    mr_uint16_t data_sample_point;
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
    mr_uint8_t auto_recover: 1;
    mr_uint8_t one_shot: 1;
    mr_uint8_t mode: 2;
#if defined(MR_USE_DRIVER_CAN_FD)
    mr_uint8_t fd: 1;
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
} mr_can_config_t;

/* CAN bit timing configuration type */
typedef struct mr_can_timing_config {
    mr_uint16_t prescaler;
    mr_uint16_t sjw;
    mr_uint16_t seg1;
    mr_uint16_t seg2;
#if defined(MR_USE_DRIVER_CAN_FD)
    mr_uint16_t tdc_offset;
    mr_uint16_t tdc_filter;
    mr_uint8_t tdc_mode: 2;
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
} mr_can_timing_config_t;

/* CAN frame type */
typedef struct mr_can_frame {
    mr_uint32_t id;
    mr_uint32_t timestamp;
    mr_uint16_t marker;
    mr_uint8_t flags;
    mr_uint8_t len;
    mr_uint8_t data[MR_CAN_DATA_MAX];
} mr_can_frame_t;

/* CAN filter type */
typedef struct mr_can_filter {
    mr_uint32_t id;
    mr_uint32_t mask;
    mr_uint8_t flags;
} mr_can_filter_t;

/* CAN state type */
typedef struct mr_can_state {
    mr_can_bus_state_t bus_state;
    mr_uint32_t tx_err_cnt;
    mr_uint32_t rx_err_cnt;
    mr_uint32_t last_error;
} mr_can_state_t;

/* CAN event data type */
typedef struct mr_can_event_data {
    mr_uint32_t timestamp;
    mr_uint16_t marker;
    mr_uint16_t flags;
} mr_can_event_data_t;

/* CAN data type */
MR_DRIVER_CLAZZES_EXPORT(can);
typedef struct mr_can_data {
    mr_waitable_t event;
} mr_can_data_t;

/* CAN operations type */
typedef struct mr_can_ops {
    mr_err_t (*configure)(const mr_driver_t *drv,
                          const mr_can_config_t *config);
    mr_err_t (*configuration)(const mr_driver_t *drv, mr_can_config_t *config);
    mr_ssize_t (*read)(const mr_driver_t *drv, mr_can_frame_t *frames,
                       mr_size_t count);
    mr_ssize_t (*write)(const mr_driver_t *drv, const mr_can_frame_t *frames,
                        mr_size_t count);
    mr_err_t (*timing_configure)(const mr_driver_t *drv, mr_can_phase_t phase,
                                 const mr_can_timing_config_t *config);
    mr_err_t (*timing_configuration)(const mr_driver_t *drv,
                                     mr_can_phase_t phase,
                                     mr_can_timing_config_t *config);
    mr_err_t (*state)(const mr_driver_t *drv, mr_can_state_t *state);
    mr_err_t (*recover)(const mr_driver_t *drv);
    mr_err_t (*tx_abort)(const mr_driver_t *drv);
    mr_err_t (*tx_cancel)(const mr_driver_t *drv, mr_uint16_t marker);
    mr_ssize_t (*filter_add)(const mr_driver_t *drv,
                             const mr_can_filter_t *filter);
    mr_err_t (*filter_remove)(const mr_driver_t *drv, mr_uint16_t filter_id);
    mr_err_t (*filter_clear)(const mr_driver_t *drv);
    mr_err_t (*event_control)(const mr_driver_t *drv, mr_uint32_t events,
                              mr_bool_t enable);
} mr_can_ops_t;

/**
 * @brief This macro function defines a CAN driver.
 *
 * @param _name The CAN driver name.
 * @param _data The CAN driver data.
 * @param _priv The CAN private data.
 * @param _ops The CAN operations.
 */
#define MR_CAN_DEFINE(_name, _data, _priv, _ops)                               \
    MR_DRIVER_DEFINE(_name, MR_DRIVER_CLAZZES_STATIK(can), MR_DRIVER_TYPE_CAN, \
                     _data, _priv, _ops)

/**
 * @brief This macro function installs a CAN driver.
 *
 * @param _name The CAN driver name.
 * @param _data The CAN driver data.
 * @param _priv The CAN private data.
 * @param _ops The CAN operations.
 * @param _level The init level.
 */
#define MR_CAN_INSTALL(_name, _data, _priv, _ops, _level)                      \
    MR_DRIVER_INSTALL(_name, MR_DRIVER_CLAZZES_STATIK(can),                    \
                      MR_DRIVER_TYPE_CAN, _data, _priv, _ops, _level)

/**
 * @brief This function initializes a CAN driver.
 *
 * @param drv The CAN driver.
 * @param data The CAN driver data.
 * @param priv The CAN private data.
 * @param ops The CAN operations.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_init(mr_driver_t *drv, mr_can_data_t *data,
                               void *priv, mr_can_ops_t *ops) {
    const mr_driver_clazz_t *dclazz = MR_DRIVER_CLAZZES_STATIK(can);

    /* Check parameter */
    MR_ASSERT(drv != MR_NULL);
    MR_ASSERT(data != MR_NULL);
    MR_ASSERT(ops != MR_NULL);

    /* Init CAN driver */
    return mr_driver_init(drv, dclazz, MR_DRIVER_TYPE_CAN, data, priv, ops);
}

/**
 * @brief This function creates a CAN driver.
 *
 * @param data The CAN driver data allocated with mr_malloc().
 * @param priv The CAN private data.
 * @param ops The CAN operations.
 * @return The CAN driver on success, MR_NULL on failure.
 */
MR_INLINE mr_driver_t *mr_can_create(mr_can_data_t *data, void *priv,
                                     mr_can_ops_t *ops) {
    const mr_driver_clazz_t *dclazz = MR_DRIVER_CLAZZES_DYNAMIC(can);

    /* Check parameter */
    MR_ASSERT(data != MR_NULL);
    MR_ASSERT(ops != MR_NULL);

    /* Create CAN driver */
    return mr_driver_create(dclazz, MR_DRIVER_TYPE_CAN, data, priv, ops);
}

/**
 * @brief This function deletes a CAN driver.
 *
 * @param drv The CAN driver.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_del(mr_driver_t *drv) {
    /* Check parameter */
    MR_DRIVER_ASSERT_TYPE(drv, MR_DRIVER_TYPE_CAN);

    /* Delete driver */
    return mr_driver_del(drv);
}

/**
 * @brief This function configures a CAN controller.
 *
 * @param drv The CAN driver.
 * @param config The CAN configuration.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_can_configure(mr_driver_t *drv, const mr_can_config_t *config);

/**
 * @brief This function gets the effective CAN controller configuration.
 *
 * @param drv The CAN driver.
 * @param config The CAN configuration output.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_can_configuration(mr_driver_t *drv, mr_can_config_t *config);

/**
 * @brief This function reads CAN frames.
 *
 * @param drv The CAN driver.
 * @param frames The destination frame array.
 * @param count The maximum number of frames to read.
 * @return The number of frames read on success, a negative error code on
 * failure.
 */
MR_INLINE mr_ssize_t mr_can_read(mr_driver_t *drv, mr_can_frame_t *frames,
                                 mr_size_t count) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT((frames != MR_NULL) || (count == 0U));

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);
    MR_ASSERT(can_ops->read != MR_NULL);

    /* Handle empty transfer */
    if (count == 0U) {
        return 0;
    }

    /* Read CAN frames */
    return can_ops->read(drv, frames, count);
}

/**
 * @brief This function writes CAN frames.
 *
 * @param drv The CAN driver.
 * @param frames The source frame array.
 * @param count The number of frames to write.
 * @return The number of accepted frames on success, a negative error code on
 * failure.
 */
mr_ssize_t mr_can_write(mr_driver_t *drv, const mr_can_frame_t *frames,
                        mr_size_t count);

/**
 * @brief This function reads a single CAN frame.
 *
 * @param drv The CAN driver.
 * @param frame The destination frame.
 * @return The number of frames read on success, a negative error code on
 * failure.
 */
MR_INLINE mr_ssize_t mr_can_recv(mr_driver_t *drv, mr_can_frame_t *frame) {
    /* Check parameter */
    MR_ASSERT(frame != MR_NULL);

    /* Read single CAN frame */
    return mr_can_read(drv, frame, 1U);
}

/**
 * @brief This function writes a single CAN frame.
 *
 * @param drv The CAN driver.
 * @param frame The source frame.
 * @return The number of accepted frames on success, a negative error code on
 * failure.
 */
MR_INLINE mr_ssize_t mr_can_send(mr_driver_t *drv,
                                 const mr_can_frame_t *frame) {
    /* Check parameter */
    MR_ASSERT(frame != MR_NULL);

    /* Write single CAN frame */
    return mr_can_write(drv, frame, 1U);
}

/**
 * @brief This function configures explicit CAN bit timing for a phase.
 *
 * @param drv The CAN driver.
 * @param phase The bit timing phase.
 * @param config The CAN timing configuration.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_can_timing_configure(mr_driver_t *drv, mr_can_phase_t phase,
                                 const mr_can_timing_config_t *config);

/**
 * @brief This function gets the active CAN bit timing for a phase.
 *
 * @param drv The CAN driver.
 * @param phase The bit timing phase.
 * @param config The CAN timing configuration output.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_can_timing_configuration(mr_driver_t *drv, mr_can_phase_t phase,
                                     mr_can_timing_config_t *config);

/**
 * @brief This function gets CAN bus state and error counters.
 *
 * @param drv The CAN driver.
 * @param state The CAN state output.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_state(mr_driver_t *drv, mr_can_state_t *state) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(state != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether operation is supported */
    if (!can_ops->state) {
        return -MR_ENOSYS;
    }

    /* Get CAN state */
    return can_ops->state(drv, state);
}

/**
 * @brief This function initiates Bus-Off recovery.
 *
 * @param drv The CAN driver.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_recover(mr_driver_t *drv) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether operation is supported */
    if (!can_ops->recover) {
        return -MR_ENOSYS;
    }

    /* Trigger Bus-Off recovery */
    return can_ops->recover(drv);
}

/**
 * @brief This function aborts all pending transmit frames.
 *
 * @param drv The CAN driver.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_tx_abort(mr_driver_t *drv) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether operation is supported */
    if (!can_ops->tx_abort) {
        return -MR_ENOSYS;
    }

    /* Abort pending TX frames */
    return can_ops->tx_abort(drv);
}

/**
 * @brief This function cancels pending transmit frames matching a marker.
 *
 * @param drv The CAN driver.
 * @param marker The transmit marker.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_tx_cancel(mr_driver_t *drv, mr_uint16_t marker) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether operation is supported */
    if (!can_ops->tx_cancel) {
        return -MR_ENOSYS;
    }

    /* Cancel matching pending TX frame(s) */
    return can_ops->tx_cancel(drv, marker);
}

/**
 * @brief This function adds a hardware acceptance filter.
 *
 * @param drv The CAN driver.
 * @param filter The filter configuration.
 * @return A non-negative filter ID on success, a negative error code on
 * failure.
 */
mr_ssize_t mr_can_filter_add(mr_driver_t *drv, const mr_can_filter_t *filter);

/**
 * @brief This function removes a hardware acceptance filter.
 *
 * @param drv The CAN driver.
 * @param filter_id The filter ID returned by mr_can_filter_add().
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_filter_remove(mr_driver_t *drv,
                                        mr_uint16_t filter_id) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether operation is supported */
    if (!can_ops->filter_remove) {
        return -MR_ENOSYS;
    }

    /* Remove CAN filter */
    return can_ops->filter_remove(drv, filter_id);
}

/**
 * @brief This function clears all hardware acceptance filters.
 *
 * @param drv The CAN driver.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_filter_clear(mr_driver_t *drv) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether operation is supported */
    if (!can_ops->filter_clear) {
        return -MR_ENOSYS;
    }

    /* Clear CAN filters */
    return can_ops->filter_clear(drv);
}

/**
 * @brief This function enables CAN events.
 *
 * @param drv The CAN driver.
 * @param events The CAN event mask.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_event_enable(mr_driver_t *drv, mr_uint32_t events) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether event control is supported */
    if (!can_ops->event_control) {
        return -MR_ENOSYS;
    }

    /* Enable CAN events */
    return can_ops->event_control(drv, events, MR_TRUE);
}

/**
 * @brief This function disables CAN events.
 *
 * @param drv The CAN driver.
 * @param events The CAN event mask.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_event_disable(mr_driver_t *drv, mr_uint32_t events) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether event control is supported */
    if (!can_ops->event_control) {
        return -MR_ENOSYS;
    }

    /* Disable CAN events */
    return can_ops->event_control(drv, events, MR_FALSE);
}

/**
 * @brief This function attaches a CAN event waiter.
 *
 * @param drv The CAN driver.
 * @param entry The CAN event waiter.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_event_attach(mr_driver_t *drv, mr_waiter_t *entry) {
    mr_can_data_t *can_data;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);
    MR_ASSERT(entry != MR_NULL);

    /* Get CAN data */
    can_data = (mr_can_data_t *)MR_DRIVER_DATA(drv);

    /* Attach CAN event */
    return mr_waiter_wait(entry, &can_data->event);
}

/**
 * @brief This function raises CAN events synchronously.
 *
 * @param drv The CAN driver.
 * @param events The CAN event mask.
 * @param data The CAN event data, or MR_NULL.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_can_event_raise(mr_driver_t *drv, mr_uint32_t events,
                                      const mr_can_event_data_t *data) {
    mr_can_data_t *can_data;

    /* Check parameter */
    MR_DRIVER_ASSERT_TYPE(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_IS_SETUP(drv));
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);

    /* Get CAN data */
    can_data = (mr_can_data_t *)MR_DRIVER_DATA(drv);

    /* Raise CAN events */
    return mr_waitable_raise(&can_data->event, (mr_wait_event_t)events, data);
}

/**
 * @brief This function converts a CAN/CAN-FD DLC to payload length in bytes.
 *
 * @param dlc The data length code (0..15).
 * @param fd MR_TRUE for a CAN-FD frame, MR_FALSE for a Classic CAN frame.
 * @return The payload length in bytes, or MR_CAN_DLC_INVALID for an
 * invalid DLC or an unsupported FD format.
 */
MR_INLINE mr_uint8_t mr_can_dlc_to_len(mr_uint8_t dlc, mr_bool_t fd) {
#if defined(MR_USE_DRIVER_CAN_FD)
    static const mr_uint8_t dlc_table[16] = {
        0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 12U, 16U, 20U, 24U, 32U, 48U, 64U,
    };
#endif /* defined(MR_USE_DRIVER_CAN_FD) */

    /* Check DLC range */
    if (dlc > 15U) {
        return MR_CAN_DLC_INVALID;
    }

    /* Decode according to the frame format */
    if (!fd) {
        return (dlc <= MR_CAN_CLASSIC_DATA_MAX) ? dlc : MR_CAN_CLASSIC_DATA_MAX;
    }
#if defined(MR_USE_DRIVER_CAN_FD)
    return dlc_table[dlc];
#else
    return MR_CAN_DLC_INVALID;
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
}

/**
 * @brief This function converts a CAN/CAN-FD payload length in bytes to DLC.
 *
 * @param len The payload length in bytes.
 * @param fd MR_TRUE for a CAN-FD frame, MR_FALSE for a Classic CAN frame.
 * @return The DLC (0..15) on success, or MR_CAN_DLC_INVALID for an invalid
 * length or an unsupported FD format.
 */
MR_INLINE mr_uint8_t mr_can_len_to_dlc(mr_uint8_t len, mr_bool_t fd) {
    /* Encode Classic CAN payload length */
    if (!fd) {
        return (len <= MR_CAN_CLASSIC_DATA_MAX) ? len : MR_CAN_DLC_INVALID;
    }

#if defined(MR_USE_DRIVER_CAN_FD)
    /* Encode CAN-FD payload length */
    if (len <= MR_CAN_CLASSIC_DATA_MAX) {
        return len;
    }
    switch (len) {
        case 12U:
            return 9U;
        case 16U:
            return 10U;
        case 20U:
            return 11U;
        case 24U:
            return 12U;
        case 32U:
            return 13U;
        case 48U:
            return 14U;
        case 64U:
            return 15U;
        default:
            break;
    }
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
    return MR_CAN_DLC_INVALID;
}

/**
 * @brief This function gets a CAN driver reference.
 *
 * @param drv The CAN driver.
 * @return The CAN driver on success, MR_NULL on failure.
 */
MR_INLINE mr_driver_t *mr_can_get(mr_driver_t *drv) {
    /* Get driver reference */
    return mr_driver_get(drv);
}

/**
 * @brief This function puts a CAN driver reference.
 *
 * @param drv The CAN driver.
 * @return MR_TRUE on end of life cycle, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_can_put(mr_driver_t *drv) {
    /* Put driver reference */
    return mr_driver_put(drv);
}

/* ================================ HardTree ================================ */

/**
 * @brief This macro function installs a CAN instance through hardtree.
 *
 * @param _id The instance id.
 * @param _priv The CAN private data.
 * @param _ops The CAN operations.
 */
#define MR_HT_CAN_INSTALL(_id, _priv, _ops)                                    \
    static mr_can_data_t MR_CAT(__mr_can_data_, MR_HT_DRIVER_NAME(_id)) = {0}; \
    MR_HT_DRIVER_INSTALL(_id, MR_DRIVER_CLAZZES_STATIK(can),                   \
                         MR_DRIVER_TYPE_CAN,                                   \
                         &MR_CAT(__mr_can_data_, MR_HT_DRIVER_NAME(_id)),      \
                         _priv, _ops)
#endif /* defined(MR_USE_DRIVER_CAN) */

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_DRIVER_CAN_H__ */
