/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#if defined(MR_USE_DRIVER_I2C)
#include <mrX/drivers/i2c/mr_i2c.h>
#include <mrX/port/mr_port_irq.h>

/* HardTree compatible */
#define MR_HT_COMPAT                    xlnx_zynq7000_i2c
#if MR_HT_HAS_DRIVER()
#include "xparameters.h"
#include "xiicps.h"

/* Driver I2C operations */
static mr_err_t i2c_configure(const mr_driver_t *drv,
                              const mr_i2c_config_t *config);
static mr_err_t i2c_configuration(const mr_driver_t *drv,
                                  mr_i2c_config_t *config);
static mr_ssize_t i2c_transfer(const mr_driver_t *drv, const mr_i2c_msg_t *msgs,
                               mr_size_t num);
MR_UNUSED static const mr_i2c_ops_t __i2c_ops = {
    .configure = i2c_configure,
    .configuration = i2c_configuration,
    .transfer = i2c_transfer,
};

/* Controller limits definition */
#define I2C_POLL_LIMIT                  (1000000U)
#define I2C_MAX_RATE                    (400000U)

/* I2C private type */
typedef struct i2c_priv {
    mr_uint32_t device_id;
    UINTPTR base;
    mr_uint32_t dividers;
    mr_i2c_config_t config;
} i2c_priv_t;

static mr_err_t i2c_wait(UINTPTR base, mr_bool_t wait_rx, mr_bool_t is_rx,
                         mr_size_t len) {
    mr_uint32_t i, status;

    /* Poll transfer status */
    for (i = 0U; i < I2C_POLL_LIMIT; i++) {
        status = XIicPs_ReadReg(base, XIICPS_ISR_OFFSET);
        if (status & XIICPS_IXR_ARB_LOST_MASK) {
            return -MR_EAGAIN;
        }
        if (status & XIICPS_IXR_TO_MASK) {
            return -MR_ETIMEDOUT;
        }
        if (status
            & (XIICPS_IXR_RX_UNF_MASK | XIICPS_IXR_RX_OVR_MASK
               | XIICPS_IXR_TX_OVR_MASK)) {
            return -MR_EIO;
        }
        if (status & XIICPS_IXR_NACK_MASK) {
            /* A payload write cannot reliably identify the NACK phase */
            if (is_rx || (len == 0U)) {
                return -MR_ENOENT;
            }
            return -MR_EIO;
        }
        if (wait_rx) {
            if (XIicPs_ReadReg(base, XIICPS_SR_OFFSET) & XIICPS_SR_RXDV_MASK) {
                return 0;
            }
        } else if (status & XIICPS_IXR_COMP_MASK) {
            return 0;
        }
    }
    return -MR_ETIMEDOUT;
}

static mr_err_t i2c_configure(const mr_driver_t *drv,
                              const mr_i2c_config_t *config) {
    mr_uint32_t a, b, divisor, best, dividers, scale;
    i2c_priv_t *priv = MR_DRIVER_PRIV(drv);
    const XIicPs_Config *hw;

    /* Stop controller */
    if (config->clock_rate == 0U) {
        /* The polling master has no background transfer to stop */
        priv->config = *config;
        return 0;
    }

    /* Check parameter */
    if ((priv->device_id > MR_UINT16_MAX)
        || (config->own_addr > (config->addr10 ? 0x3ffU : 0x7fU))) {
        return -MR_EINVAL;
    }
    if ((config->role != MR_I2C_ROLE_MASTER)
        || (config->clock_rate > I2C_MAX_RATE)) {
        return -MR_ENOSYS;
    }

    /* Check I2C resources */
    hw = XIicPs_LookupConfig((mr_uint16_t)priv->device_id);
    if ((!hw) || (hw->InputClockHz == 0U)) {
        return -MR_ENODEV;
    }

    /* Calculate bus timing */
    best = MR_UINT32_MAX;
    dividers = 0U;
    for (a = 0U; a <= (XIICPS_CR_DIV_A_MASK >> XIICPS_CR_DIV_A_SHIFT); a++) {
        /* Round B up so the programmed SCL never exceeds the request */
        divisor = 22U * (a + 1U);
        scale = config->clock_rate * divisor;
        b = (hw->InputClockHz - 1U) / scale;
        if (b > (XIICPS_CR_DIV_B_MASK >> XIICPS_CR_DIV_B_SHIFT)) {
            continue;
        }
        divisor *= b + 1U;
        if (divisor < best) {
            dividers = (a << XIICPS_CR_DIV_A_SHIFT)
                     | (b << XIICPS_CR_DIV_B_SHIFT);
            best = divisor;
        }
    }
    if (best == MR_UINT32_MAX) {
        return -MR_EINVAL;
    }

    /* Save I2C configuration */
    priv->base = hw->BaseAddress;
    priv->dividers = dividers;
    priv->config = *config;
    priv->config.clock_rate = hw->InputClockHz / best;
    return 0;
}

static mr_err_t i2c_configuration(const mr_driver_t *drv,
                                  mr_i2c_config_t *config) {
    const i2c_priv_t *priv = MR_DRIVER_PRIV(drv);

    /* Get I2C configuration */
    *config = priv->config;
    return 0;
}

static mr_err_t i2c_message(const i2c_priv_t *priv, const mr_i2c_msg_t *msg,
                            mr_bool_t held, mr_bool_t hold) {
    mr_uint32_t control, data;
    mr_bool_t rx;
    mr_err_t ret;
    mr_size_t i;
    int mask;

    /* Build the transfer control word */
    rx = (msg->flags & MR_I2C_MSG_READ) != 0U;
    control = priv->dividers | XIICPS_CR_MS_MASK | XIICPS_CR_ACKEN_MASK;
    if (!(msg->flags & MR_I2C_MSG_ADDR10)) {
        control |= XIICPS_CR_NEA_MASK;
    }
    if (rx) {
        control |= XIICPS_CR_RD_WR_MASK;
    }
    if (held || hold) {
        control |= XIICPS_CR_HOLD_MASK;
    }

    /* Reset FIFO and status */
    XIicPs_WriteReg(priv->base, XIICPS_CR_OFFSET,
                    control | XIICPS_CR_CLR_FIFO_MASK);
    XIicPs_WriteReg(priv->base, XIICPS_ISR_OFFSET, XIICPS_IXR_ALL_INTR_MASK);
    if (rx) {
        XIicPs_WriteReg(priv->base, XIICPS_TRANS_SIZE_OFFSET, msg->len);
    } else {
        /* A probe leaves the TX FIFO empty after CLR_FIFO */
        for (i = 0U; i < msg->len; i++) {
            XIicPs_WriteReg(priv->base, XIICPS_DATA_OFFSET, msg->buf[i]);
        }
    }

    /* Start transfer */
    if (held && (!hold)) {
        /* Queue the repeated START before clearing HOLD, without IRQ delay */
        /* Disable interrupt */
        mask = mr_port_irq_disable();

        XIicPs_WriteReg(priv->base, XIICPS_ADDR_OFFSET, msg->addr);
        XIicPs_WriteReg(priv->base, XIICPS_CR_OFFSET,
                        control & ~XIICPS_CR_HOLD_MASK);

        /* Enable interrupt */
        mr_port_irq_enable(mask);
    } else {
        XIicPs_WriteReg(priv->base, XIICPS_ADDR_OFFSET, msg->addr);
    }

    /* Transfer receive data */
    if (rx) {
        for (i = 0U; i < msg->len; i++) {
            ret = i2c_wait(priv->base, MR_TRUE, MR_TRUE, msg->len);
            if (ret != 0) {
                return ret;
            }
            data = XIicPs_ReadReg(priv->base, XIICPS_DATA_OFFSET);
            msg->buf[i] = (mr_uint8_t)data;
        }
    }

    /* Wait for transfer completion */
    ret = i2c_wait(priv->base, MR_FALSE, rx, msg->len);
    if ((ret != 0) || hold) {
        return ret;
    }

    /* Wait for STOP to release the bus */
    for (i = 0U; i < I2C_POLL_LIMIT; i++) {
        if (!(XIicPs_ReadReg(priv->base, XIICPS_SR_OFFSET)
              & XIICPS_SR_BA_MASK)) {
            return 0;
        }
    }
    return -MR_ETIMEDOUT;
}

static mr_err_t i2c_validate(const mr_i2c_msg_t *msgs, mr_size_t num) {
    const mr_i2c_msg_t *msg;
    mr_uint16_t flags;
    mr_bool_t hold;
    mr_size_t i;

    /* Check messages */
    if ((num > (mr_size_t)MR_SSIZE_MAX) || ((!msgs) && (num != 0U))) {
        return -MR_EINVAL;
    }
    for (i = 0U; i < num; i++) {
        msg = &msgs[i];
        flags = msg->flags;
        if (((flags & (MR_I2C_MSG_STOP | MR_I2C_MSG_NOSTOP))
             == (MR_I2C_MSG_STOP | MR_I2C_MSG_NOSTOP))
            || (msg->addr > ((flags & MR_I2C_MSG_ADDR10) ? 0x3ffU : 0x7fU))
            || ((!msg->buf) && (msg->len != 0U))) {
            return -MR_EINVAL;
        }
        /* Zynq-7000 cannot complete a read while retaining HOLD for restart */
        hold = (i + 1U < num) && (!(flags & MR_I2C_MSG_STOP));
        if (((i + 1U == num) && (flags & MR_I2C_MSG_NOSTOP))
            || ((flags & MR_I2C_MSG_READ) && (hold || (msg->len == 0U)))
            || ((msg->len == 0U)
                && (hold
                    || ((i != 0U)
                        && (!(msgs[i - 1U].flags & MR_I2C_MSG_STOP)))))
            || (msg->len > XIICPS_FIFO_DEPTH)) {
            return -MR_ENOSYS;
        }
    }
    return 0;
}

static mr_ssize_t i2c_transfer(const mr_driver_t *drv, const mr_i2c_msg_t *msgs,
                               mr_size_t num) {
    const i2c_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_bool_t held, hold;
    mr_err_t ret;
    mr_size_t i;

    /* Check messages */
    ret = i2c_validate(msgs, num);
    if ((ret != 0) || (num == 0U)) {
        return ret;
    }

    /* Check I2C state */
    if (priv->config.clock_rate == 0U) {
        return -MR_ENODEV;
    }

    /* Transfer messages */
    held = MR_FALSE;
    for (i = 0U; i < num; i++) {
        /* Check bus state */
        if ((!held)
            && (XIicPs_ReadReg(priv->base, XIICPS_SR_OFFSET)
                & XIICPS_SR_BA_MASK)) {
            ret = -MR_EBUSY;
            break;
        }

        /* Prepare transfer */
        XIicPs_DisableAllInterrupts(priv->base);
        XIicPs_WriteReg(priv->base, XIICPS_TIME_OUT_OFFSET,
                        XIICPS_TIME_OUT_MASK);
        hold = (i + 1U < num) && (!(msgs[i].flags & MR_I2C_MSG_STOP));

        /* Transfer message */
        ret = i2c_message(priv, &msgs[i], held, hold);
        if (ret != 0) {
            /* Recover transfer */
            /* Clear local HOLD, FIFO and status without starting a transfer */
            XIicPs_WriteReg(priv->base, XIICPS_CR_OFFSET,
                            priv->dividers | XIICPS_CR_CLR_FIFO_MASK);
            XIicPs_WriteReg(priv->base, XIICPS_ISR_OFFSET,
                            XIICPS_IXR_ALL_INTR_MASK);
            break;
        }
        held = hold;
    }
    return (ret == 0) ? (mr_ssize_t)num : ret;
}

/* Instance install */
#define ZYNQ_I2C_INSTALL(_id, _ops)                                            \
    static i2c_priv_t MR_CAT(__i2c_priv_, _id) = {                             \
        .device_id = MR_HT_DRIVER_PROP(_id, xlnx_device_id),                   \
    };                                                                         \
    MR_HT_I2C_INSTALL(_id, &MR_CAT(__i2c_priv_, _id), _ops)
MR_HT_DRIVER_FOREACH(ZYNQ_I2C_INSTALL, &__i2c_ops);
#endif /* MR_HT_HAS_DRIVER() */
#endif /* defined(MR_USE_DRIVER_I2C) */
