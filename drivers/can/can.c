/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/drivers/can/mr_can.h>
#if defined(MR_USE_DRIVER_CAN)
#include <mrX/libc/mr_malloc.h>

/* CAN driver clazzes(static & dynamic) */
static mr_err_t can_init(const mr_driver_t *drv);
static mr_err_t can_deinit(const mr_driver_t *drv);
static void can_release(const mr_driver_t *drv);
MR_DRIVER_CLAZZES_DEFINE(can, can_init, can_deinit, can_release);

static mr_err_t can_check_config(const mr_can_config_t *config) {
    /* Check whether CAN is disabled */
    if (config->bitrate == 0U) {
        return 0;
    }

    /* Check nominal sample point */
    if (config->sample_point >= 1000U) {
        return -MR_ERANGE;
    }

#if defined(MR_USE_DRIVER_CAN_FD)
    /* Check data phase configuration */
    if ((config->fd != 0U) && (config->data_bitrate != 0U)) {
        if (config->data_bitrate < config->bitrate) {
            return -MR_EINVAL;
        }
        if (config->data_sample_point >= 1000U) {
            return -MR_ERANGE;
        }
    } else if ((config->data_sample_point != 0U)
               || (config->data_bitrate != 0U)) {
        return -MR_EINVAL;
    }
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
    return 0;
}

mr_err_t mr_can_configure(mr_driver_t *drv, const mr_can_config_t *config) {
    const mr_can_ops_t *can_ops;
    mr_err_t ret;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(config != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);
    MR_ASSERT(can_ops->configure != MR_NULL);

    /* Check CAN configuration */
    ret = can_check_config(config);
    if (ret != 0) {
        return ret;
    }

    /* Configure CAN controller */
    return can_ops->configure(drv, config);
}

mr_err_t mr_can_configuration(mr_driver_t *drv, mr_can_config_t *config) {
    const mr_can_ops_t *can_ops;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(config != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);
    MR_ASSERT(can_ops->configuration != MR_NULL);

    /* Get CAN configuration */
    return can_ops->configuration(drv, config);
}

static mr_err_t can_check_frame(const mr_can_frame_t *frame) {
    mr_uint32_t id_max;
    mr_bool_t fd = MR_FALSE;

    /* Check frame identifier */
    id_max = ((frame->flags & MR_CAN_FRAME_IDE) != 0U) ? MR_CAN_EXT_ID_MAX
                                                       : MR_CAN_STD_ID_MAX;
    if (frame->id > id_max) {
        return -MR_EINVAL;
    }

#if defined(MR_USE_DRIVER_CAN_FD)
    /* Check frame format */
    fd = ((frame->flags & MR_CAN_FRAME_FDF) != 0U);
    if ((!fd) && (frame->flags & (MR_CAN_FRAME_BRS | MR_CAN_FRAME_ESI))) {
        return -MR_EINVAL;
    }
    if (fd && (frame->flags & MR_CAN_FRAME_RTR)) {
        return -MR_EINVAL;
    }
#endif /* defined(MR_USE_DRIVER_CAN_FD) */

    /* Check payload length */
    if (mr_can_len_to_dlc(frame->len, fd) == MR_CAN_DLC_INVALID) {
        return -MR_ERANGE;
    }
    return 0;
}

mr_ssize_t mr_can_write(mr_driver_t *drv, const mr_can_frame_t *frames,
                        mr_size_t count) {
    const mr_can_ops_t *can_ops;
    mr_err_t ret;
    mr_size_t i;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT((frames != MR_NULL) || (count == 0U));

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);
    MR_ASSERT(can_ops->write != MR_NULL);

    /* Handle empty transfer */
    if (count == 0U) {
        return 0;
    }

    /* Check transmit frames */
    for (i = 0U; i < count; i++) {
        ret = can_check_frame(&frames[i]);
        if (ret != 0) {
            return (mr_ssize_t)ret;
        }
    }

    /* Write CAN frames */
    return can_ops->write(drv, frames, count);
}

static mr_err_t can_check_phase(mr_can_phase_t phase) {
    if (phase == MR_CAN_PHASE_NOMINAL) {
        return 0;
    }
#if defined(MR_USE_DRIVER_CAN_FD)
    if (phase == MR_CAN_PHASE_DATA) {
        return 0;
    }
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
    return -MR_EINVAL;
}

mr_err_t mr_can_timing_configure(mr_driver_t *drv, mr_can_phase_t phase,
                                 const mr_can_timing_config_t *config) {
    const mr_can_ops_t *can_ops;
    mr_err_t ret;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(config != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether operation is supported */
    if (!can_ops->timing_configure) {
        return -MR_ENOSYS;
    }

    /* Check CAN timing */
    ret = can_check_phase(phase);
    if (ret != 0) {
        return ret;
    }
    if ((config->prescaler == 0U) || (config->sjw == 0U)) {
        return -MR_EINVAL;
    }
    if ((config->sjw > config->seg1) || (config->sjw > config->seg2)) {
        return -MR_EINVAL;
    }
#if defined(MR_USE_DRIVER_CAN_FD)
    if ((phase == MR_CAN_PHASE_DATA)
        && (config->tdc_mode > MR_CAN_TDC_MANUAL)) {
        return -MR_EINVAL;
    }
#endif /* defined(MR_USE_DRIVER_CAN_FD) */

    /* Configure CAN bit timing */
    return can_ops->timing_configure(drv, phase, config);
}

mr_err_t mr_can_timing_configuration(mr_driver_t *drv, mr_can_phase_t phase,
                                     mr_can_timing_config_t *config) {
    const mr_can_ops_t *can_ops;
    mr_err_t ret;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(config != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether operation is supported */
    if (!can_ops->timing_configuration) {
        return -MR_ENOSYS;
    }

    /* Check CAN timing phase */
    ret = can_check_phase(phase);
    if (ret != 0) {
        return ret;
    }

    /* Get CAN bit timing */
    return can_ops->timing_configuration(drv, phase, config);
}

mr_ssize_t mr_can_filter_add(mr_driver_t *drv, const mr_can_filter_t *filter) {
    const mr_can_ops_t *can_ops;
    mr_uint32_t id_max;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(filter != MR_NULL);

    /* Get CAN operations */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);

    /* Check whether operation is supported */
    if (!can_ops->filter_add) {
        return -MR_ENOSYS;
    }

    /* Check CAN filter */
    if (((filter->flags & MR_CAN_FILTER_RTR) != 0U)
        && ((filter->flags & MR_CAN_FILTER_RTR_MASK) == 0U)) {
        return -MR_EINVAL;
    }
    id_max = ((filter->flags & MR_CAN_FILTER_IDE) != 0U) ? MR_CAN_EXT_ID_MAX
                                                         : MR_CAN_STD_ID_MAX;
    if ((filter->id > id_max) || (filter->mask > id_max)) {
        return -MR_EINVAL;
    }

    /* Add CAN filter */
    return can_ops->filter_add(drv, filter);
}

static mr_err_t can_init(const mr_driver_t *drv) {
    mr_can_data_t *can_data;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);

    /* Get CAN data */
    can_data = (mr_can_data_t *)MR_DRIVER_DATA(drv);

    /* Init CAN event */
    ret = mr_waitable_init(&can_data->event);
    if (ret != 0) {
        return ret;
    }
    return 0;
}

static mr_err_t can_deinit(const mr_driver_t *drv) {
    const mr_can_ops_t *can_ops;
    mr_can_data_t *can_data;
    mr_can_config_t config;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get CAN operations and data */
    can_ops = (const mr_can_ops_t *)MR_DRIVER_OPS(drv);
    can_data = (mr_can_data_t *)MR_DRIVER_DATA(drv);
    MR_ASSERT(can_ops->configure != MR_NULL);

    /* Disable CAN controller */
    config = (mr_can_config_t){0};
    ret = can_ops->configure(drv, &config);
    if ((ret != 0) && (!MR_DRIVER_IS_DYING(drv))) {
        return ret;
    }

    /* Clear CAN filters */
    if (can_ops->filter_clear) {
        ret = can_ops->filter_clear(drv);
        if ((ret != 0) && (!MR_DRIVER_IS_DYING(drv))) {
            return ret;
        }
    }

    /* Deinit CAN event */
    mr_waitable_del(&can_data->event);
    return 0;
}

static void can_release(const mr_driver_t *drv) {
    /* Free CAN data */
    mr_free(MR_DRIVER_DATA(drv));
}
#endif /* defined(MR_USE_DRIVER_CAN) */
