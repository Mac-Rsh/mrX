/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-12-16        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#if defined(MR_USE_DRIVER_CAN)
#include <mrX/drivers/can/mr_can.h>
#include <mrX/kernel/mr_clock.h>
#include <mrX/libc/mr_string.h>

/* HardTree compatible */
#define MR_HT_COMPAT                    win_can

/* Driver CAN operations */
static mr_err_t can_configure(const mr_driver_t *drv,
                              const mr_can_config_t *config);
static mr_err_t can_configuration(const mr_driver_t *drv,
                                  mr_can_config_t *config);
static mr_ssize_t can_read(const mr_driver_t *drv, mr_can_frame_t *frames,
                           mr_size_t count);
static mr_ssize_t can_write(const mr_driver_t *drv,
                            const mr_can_frame_t *frames, mr_size_t count);
static mr_err_t can_state(const mr_driver_t *drv, mr_can_state_t *state);
static mr_err_t can_tx_abort(const mr_driver_t *drv);
static mr_err_t can_tx_cancel(const mr_driver_t *drv, mr_uint16_t marker);
static mr_ssize_t can_filter_add(const mr_driver_t *drv,
                                 const mr_can_filter_t *filter);
static mr_err_t can_filter_remove(const mr_driver_t *drv,
                                  mr_uint16_t filter_id);
static mr_err_t can_filter_clear(const mr_driver_t *drv);
static mr_err_t can_event_control(const mr_driver_t *drv, mr_uint32_t events,
                                  mr_bool_t enable);
static const mr_can_ops_t __win_can_ops = {
    .configure = can_configure,
    .configuration = can_configuration,
    .read = can_read,
    .write = can_write,
    .state = can_state,
    .tx_abort = can_tx_abort,
    .tx_cancel = can_tx_cancel,
    .filter_add = can_filter_add,
    .filter_remove = can_filter_remove,
    .filter_clear = can_filter_clear,
    .event_control = can_event_control,
};

static mr_uint32_t can_timestamp(void) {
#if defined(MR_USE_CLOCK_HIRES)
    mr_hires_tick_t tick = mr_clock_hires_tick();

    /* Convert ticks to microseconds */
    return (mr_uint32_t)((tick / MR_CFG_HIRES_TICK_PER_SECOND) * 1000000ULL
                         + (tick % MR_CFG_HIRES_TICK_PER_SECOND) * 1000000ULL
                               / MR_CFG_HIRES_TICK_PER_SECOND);
#else
    return (mr_uint32_t)MR_USEC_TICK(mr_clock_tick());
#endif /* defined(MR_USE_CLOCK_HIRES) */
}

static void can_notify_tx(const mr_driver_t *drv, mr_uint16_t marker,
                          mr_uint16_t flags, mr_uint32_t events) {
    mr_uint32_t event;
    mr_can_event_data_t data;

    /* Check TX event */
    event = (flags == MR_CAN_TX_NONE) ? MR_CAN_WAIT_TX_DONE
                                      : MR_CAN_WAIT_TX_ERROR;
    if ((events & event) == 0U) {
        return;
    }

    /* Report TX result */
    data.timestamp = can_timestamp();
    data.marker = marker;
    data.flags = flags;
    mr_can_event_raise((mr_driver_t *)drv, event, &data);
}

static mr_err_t can_abort(const mr_driver_t *drv,
                          const mr_can_config_t *config) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    mr_uint16_t markers[MR_SIM_CAN_FRAME_MAX];
    mr_uint32_t events;
    mr_size_t count;
    mr_size_t i;
    int state;

    /* Stop controller */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    events = sim->events;
    if (config != MR_NULL) {
        sim->cfg = *config;
        sim->rx_count = 0U;
        sim->events = 0U;
    } else if (sim->cfg.bitrate == 0U) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return -MR_ENODEV;
    }

    /* Detach pending frames */
    count = sim->tx_count;
    for (i = 0U; i < count; i++) {
        markers[i] = sim->tx[i].marker;
    }
    sim->tx_count = 0U;
    mr_spinlock_unlock_irqrestore(&sim->lock, state);

    /* Report aborted frames */
    for (i = 0U; i < count; i++) {
        can_notify_tx(drv, markers[i], MR_CAN_TX_ABORTED, events);
    }
    return 0;
}

static mr_err_t can_configure(const mr_driver_t *drv,
                              const mr_can_config_t *config) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    int state;

    /* Disable controller */
    if (config->bitrate == 0U) {
        return can_abort(drv, config);
    }

    /* Check pending frames */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    if (sim->tx_count != 0U) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return -MR_EBUSY;
    }

    /* Save CAN configuration */
    sim->cfg = *config;
    mr_spinlock_unlock_irqrestore(&sim->lock, state);
    return 0;
}

static mr_err_t can_configuration(const mr_driver_t *drv,
                                  mr_can_config_t *config) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    int state;

    /* Get CAN configuration */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    *config = sim->cfg;
    mr_spinlock_unlock_irqrestore(&sim->lock, state);
    return 0;
}

static mr_err_t can_state(const mr_driver_t *drv, mr_can_state_t *state) {
    mr_can_config_t config;

    /* Get bus state */
    can_configuration(drv, &config);
    mr_memset(state, 0, sizeof(*state));
    state->bus_state
        = (config.bitrate == 0U) ? MR_CAN_STATE_STOPPED : MR_CAN_STATE_ACTIVE;
    return 0;
}

static mr_bool_t can_match(const mr_sim_can_t *sim,
                           const mr_can_frame_t *frame) {
    const mr_can_filter_t *filter;
    mr_size_t i;

    /* Match receive filters */
    for (i = 0U; i < MR_SIM_CAN_FILTER_MAX; i++) {
        if (!sim->filter_used[i]) {
            continue;
        }
        filter = &sim->filters[i];
        if (((filter->flags & MR_CAN_FILTER_IDE) != 0U)
            != ((frame->flags & MR_CAN_FRAME_IDE) != 0U)) {
            continue;
        }
        if ((filter->flags & MR_CAN_FILTER_RTR_MASK)
            && (((filter->flags & MR_CAN_FILTER_RTR) != 0U)
                != ((frame->flags & MR_CAN_FRAME_RTR) != 0U))) {
            continue;
        }
        if (((filter->id ^ frame->id) & filter->mask) == 0U) {
            return MR_TRUE;
        }
    }
    return MR_FALSE;
}

static mr_ssize_t can_receive(mr_driver_t *drv, const mr_can_frame_t *frame) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    mr_can_frame_t *rx;
    mr_uint32_t event;
    mr_ssize_t ret;
    int state;

    /* Check receive filters */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    if (!can_match(sim, frame)) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return 0;
    }

    /* Queue received frame */
    if (sim->rx_count == MR_SIM_CAN_FRAME_MAX) {
        event = MR_CAN_WAIT_RX_OVERFLOW;
        ret = -MR_EAGAIN;
    } else {
        rx = &sim->rx[sim->rx_count++];
        *rx = *frame;
        rx->marker = 0U;
        rx->timestamp = can_timestamp();
        event = MR_CAN_WAIT_RX_READY;
        ret = 1;
    }
    event &= sim->events;
    mr_spinlock_unlock_irqrestore(&sim->lock, state);

    /* Raise RX event */
    if (event != 0U) {
        mr_can_event_raise(drv, event, MR_NULL);
    }
    return ret;
}

static mr_ssize_t can_read(const mr_driver_t *drv, mr_can_frame_t *frames,
                           mr_size_t count) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    int state;

    /* Check controller state */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    if (sim->cfg.bitrate == 0U) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return -MR_ENODEV;
    }

    /* Read queued frames */
    count = MR_MIN(count, sim->rx_count);
    if (count != 0U) {
        mr_memcpy(frames, sim->rx, count * sizeof(*frames));
        sim->rx_count -= count;
        mr_memmove(sim->rx, &sim->rx[count], sim->rx_count * sizeof(*frames));
    }
    mr_spinlock_unlock_irqrestore(&sim->lock, state);
    return (mr_ssize_t)count;
}

#if defined(MR_USE_DRIVER_CAN_FD)
static mr_bool_t can_supports_frame(const mr_can_config_t *config,
                                    const mr_can_frame_t *frame) {
    /* Check FD and BRS support */
    if ((frame->flags & MR_CAN_FRAME_FDF) && (!config->fd)) {
        return MR_FALSE;
    }
    if ((frame->flags & MR_CAN_FRAME_BRS) && (config->data_bitrate == 0U)) {
        return MR_FALSE;
    }
    return MR_TRUE;
}
#endif /* defined(MR_USE_DRIVER_CAN_FD) */

static mr_ssize_t can_write(const mr_driver_t *drv,
                            const mr_can_frame_t *frames, mr_size_t count) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    mr_uint32_t events;
    mr_size_t i;
    int state;

    /* Check controller state */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    if (sim->cfg.bitrate == 0U) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return -MR_ENODEV;
    }
    if (sim->cfg.mode == MR_CAN_MODE_SILENT) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return -MR_EPERM;
    }
#if defined(MR_USE_DRIVER_CAN_FD)
    /* Check frame capabilities */
    for (i = 0U; i < count; i++) {
        if (!can_supports_frame(&sim->cfg, &frames[i])) {
            mr_spinlock_unlock_irqrestore(&sim->lock, state);
            return -MR_ENOSYS;
        }
    }
#endif /* defined(MR_USE_DRIVER_CAN_FD) */

    /* Loop back internal frames */
    if (sim->cfg.mode == MR_CAN_MODE_INT_LOOPBACK) {
        events = sim->events;
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        for (i = 0U; i < count; i++) {
            can_receive((mr_driver_t *)drv, &frames[i]);
            can_notify_tx(drv, frames[i].marker, MR_CAN_TX_NONE, events);
        }
        return (mr_ssize_t)count;
    }

    /* Queue outgoing frames */
    count = MR_MIN(count, MR_SIM_CAN_FRAME_MAX - sim->tx_count);
    if (count == 0U) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return -MR_EAGAIN;
    }
    mr_memcpy(&sim->tx[sim->tx_count], frames, count * sizeof(*frames));
    sim->tx_count += count;
    mr_spinlock_unlock_irqrestore(&sim->lock, state);
    return (mr_ssize_t)count;
}

static mr_err_t can_tx_abort(const mr_driver_t *drv) {
    return can_abort(drv, MR_NULL);
}

static mr_err_t can_tx_cancel(const mr_driver_t *drv, mr_uint16_t marker) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    mr_uint32_t events;
    mr_size_t i;
    int state;

    /* Check controller state */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    if (sim->cfg.bitrate == 0U) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return -MR_ENODEV;
    }

    /* Cancel first matching frame */
    for (i = 0U; i < sim->tx_count; i++) {
        if (sim->tx[i].marker == marker) {
            sim->tx_count--;
            mr_memmove(&sim->tx[i], &sim->tx[i + 1U],
                       (sim->tx_count - i) * sizeof(*sim->tx));
            events = sim->events;
            mr_spinlock_unlock_irqrestore(&sim->lock, state);
            can_notify_tx(drv, marker, MR_CAN_TX_ABORTED, events);
            return 0;
        }
    }
    mr_spinlock_unlock_irqrestore(&sim->lock, state);
    return -MR_ENOENT;
}

static mr_ssize_t can_filter_add(const mr_driver_t *drv,
                                 const mr_can_filter_t *filter) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    mr_size_t i;
    int state;

    /* Allocate filter slot */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    for (i = 0U; i < MR_SIM_CAN_FILTER_MAX; i++) {
        if (!sim->filter_used[i]) {
            sim->filters[i] = *filter;
            sim->filter_used[i] = MR_TRUE;
            mr_spinlock_unlock_irqrestore(&sim->lock, state);
            return (mr_ssize_t)i;
        }
    }
    mr_spinlock_unlock_irqrestore(&sim->lock, state);
    return -MR_ENOMEM;
}

static mr_err_t can_filter_remove(const mr_driver_t *drv,
                                  mr_uint16_t filter_id) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    int state;

    /* Release filter slot */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    if ((filter_id >= MR_SIM_CAN_FILTER_MAX)
        || (!sim->filter_used[filter_id])) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return -MR_ENOENT;
    }
    sim->filter_used[filter_id] = MR_FALSE;
    mr_spinlock_unlock_irqrestore(&sim->lock, state);
    return 0;
}

static mr_err_t can_filter_clear(const mr_driver_t *drv) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    int state;

    /* Clear receive filters */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    mr_memset(sim->filter_used, 0, sizeof(sim->filter_used));
    mr_spinlock_unlock_irqrestore(&sim->lock, state);
    return 0;
}

static mr_err_t can_event_control(const mr_driver_t *drv, mr_uint32_t events,
                                  mr_bool_t enable) {
    mr_sim_can_t *sim = MR_DRIVER_PRIV(drv);
    int state;

    /* Update CAN events */
    state = mr_spinlock_lock_irqsave(&sim->lock);
    if (enable) {
        sim->events |= events;
    } else {
        sim->events &= ~events;
    }
    mr_spinlock_unlock_irqrestore(&sim->lock, state);
    return 0;
}

mr_err_t mr_sim_can_init(mr_driver_t *drv, mr_sim_can_t *sim) {
    mr_err_t ret;

    /* Check parameter */
    if ((drv == MR_NULL) || (sim == MR_NULL)) {
        return -MR_EINVAL;
    }

    /* Init CAN controller */
    mr_memset(sim, 0, sizeof(*sim));
    mr_spinlock_init(&sim->lock);
    ret = mr_can_init(drv, &sim->data, sim, (mr_can_ops_t *)&__win_can_ops);
    if (ret != 0) {
        return ret;
    }

    /* Setup CAN driver */
    ret = mr_driver_setup(drv);
    if (ret != 0) {
        mr_can_del(drv);
    }
    return ret;
}

mr_ssize_t mr_sim_can_rx_push(mr_driver_t *drv, const mr_can_frame_t *frame) {
    mr_can_config_t config;
    mr_uint32_t id_max;
    mr_bool_t fd = MR_FALSE;

    /* Check parameter */
    if ((drv == MR_NULL) || (frame == MR_NULL)) {
        return -MR_EINVAL;
    }
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);

    /* Check controller state */
    can_configuration(drv, &config);
    if (config.bitrate == 0U) {
        return -MR_ENODEV;
    }
    if (config.mode == MR_CAN_MODE_INT_LOOPBACK) {
        return -MR_EPERM;
    }

    /* Check incoming frame */
    id_max = (frame->flags & MR_CAN_FRAME_IDE) ? MR_CAN_EXT_ID_MAX
                                               : MR_CAN_STD_ID_MAX;
    if (frame->id > id_max) {
        return -MR_EINVAL;
    }
#if defined(MR_USE_DRIVER_CAN_FD)
    fd = (frame->flags & MR_CAN_FRAME_FDF) != 0U;
    if ((!fd) && (frame->flags & (MR_CAN_FRAME_BRS | MR_CAN_FRAME_ESI))) {
        return -MR_EINVAL;
    }
    if (fd && (frame->flags & MR_CAN_FRAME_RTR)) {
        return -MR_EINVAL;
    }
    if (!can_supports_frame(&config, frame)) {
        return -MR_ENOSYS;
    }
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
    if (mr_can_len_to_dlc(frame->len, fd) == MR_CAN_DLC_INVALID) {
        return -MR_ERANGE;
    }
    return can_receive(drv, frame);
}

mr_ssize_t mr_sim_can_tx_pop(mr_driver_t *drv, mr_can_frame_t *frame) {
    mr_sim_can_t *sim;
    mr_uint32_t events;
    mr_bool_t loopback;
    int state;

    /* Check parameter */
    if ((drv == MR_NULL) || (frame == MR_NULL)) {
        return -MR_EINVAL;
    }
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_CAN);

    /* Check pending frames */
    sim = MR_DRIVER_PRIV(drv);
    state = mr_spinlock_lock_irqsave(&sim->lock);
    if (sim->cfg.bitrate == 0U) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return -MR_ENODEV;
    }
    if (sim->tx_count == 0U) {
        mr_spinlock_unlock_irqrestore(&sim->lock, state);
        return 0;
    }

    /* Dequeue TX frame */
    *frame = sim->tx[0];
    sim->tx_count--;
    mr_memmove(sim->tx, &sim->tx[1], sim->tx_count * sizeof(*frame));
    loopback = (sim->cfg.mode == MR_CAN_MODE_EXT_LOOPBACK);
    events = sim->events;
    mr_spinlock_unlock_irqrestore(&sim->lock, state);

    /* Complete transmission */
    if (loopback) {
        can_receive(drv, frame);
    }
    can_notify_tx(drv, frame->marker, MR_CAN_TX_NONE, events);
    return 1;
}

#if MR_HT_HAS_DRIVER()
/* HardTree driver install */
#define WIN_HT_CAN_INSTALL(_id, _ops)                                          \
    static mr_sim_can_t MR_CAT(__win_can_priv_, _id) = {                       \
        .lock = MR_SPINLOCK_INIT(),                                            \
    };                                                                         \
    MR_HT_CAN_INSTALL(_id, &MR_CAT(__win_can_priv_, _id), _ops)
MR_HT_DRIVER_FOREACH(WIN_HT_CAN_INSTALL, &__win_can_ops);
#endif /* MR_HT_HAS_DRIVER() */
#endif /* defined(MR_USE_DRIVER_CAN) */
