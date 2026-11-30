/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#if defined(MR_USE_DRIVER_TMR)
#include <mrX/drivers/tmr/mr_tmr.h>
#include <mrX/kernel/mr_irq.h>
#include <mrX/port/mr_port_irq.h>

/* HardTree compatible */
#define MR_HT_COMPAT                    xlnx_zynq7000_ttc
#if MR_HT_HAS_DRIVER()
#include "xparameters.h"
#include "xparameters_ps.h"
#include "xttcps.h"

/* Driver TMR operations */
static mr_err_t ttc_configure(const mr_driver_t *drv,
                              const mr_tmr_config_t *config);
static mr_err_t ttc_configuration(const mr_driver_t *drv,
                                  mr_tmr_config_t *config);
static mr_err_t ttc_start(const mr_driver_t *drv);
static mr_err_t ttc_stop(const mr_driver_t *drv);
static mr_err_t ttc_is_busy(const mr_driver_t *drv, mr_bool_t *busy);
static mr_err_t ttc_event_control(const mr_driver_t *drv, mr_uint32_t events,
                                  mr_bool_t enable);
MR_UNUSED static const mr_tmr_ops_t __ttc_ops = {
    .configure = ttc_configure,
    .configuration = ttc_configuration,
    .start = ttc_start,
    .stop = ttc_stop,
    .is_busy = ttc_is_busy,
    .event_control = ttc_event_control,
};

/* TTC counter definition */
#define TTC_NS                          (1000000000ULL)
#define TTC_IRQ_NONE                    MR_UINT32_MAX
#define TTC_IDLE                                                               \
    (XTTCPS_CNT_CNTRL_DIS_MASK | XTTCPS_CNT_CNTRL_EN_WAVE_MASK                 \
     | XTTCPS_CNT_CNTRL_INT_MASK)

/* TTC private type */
typedef struct ttc_priv {
    mr_uint32_t device_id;
    UINTPTR base;
    mr_tmr_config_t config;
    mr_bool_t notify;
} ttc_priv_t;

static mr_uint32_t ttc_irq_id(UINTPTR base) {
    /* Map TTC base to GIC SPI */
    switch (base) {
        case XPS_TTC0_BASEADDR: {
            return XPS_TTC0_0_INT_ID;
        }
        case XPS_TTC0_BASEADDR + 4U: {
            return XPS_TTC0_1_INT_ID;
        }
        case XPS_TTC0_BASEADDR + 8U: {
            return XPS_TTC0_2_INT_ID;
        }
        case XPS_TTC1_BASEADDR: {
            return XPS_TTC1_0_INT_ID;
        }
        case XPS_TTC1_BASEADDR + 4U: {
            return XPS_TTC1_1_INT_ID;
        }
        case XPS_TTC1_BASEADDR + 8U: {
            return XPS_TTC1_2_INT_ID;
        }
        default: {
            return TTC_IRQ_NONE;
        }
    }
}

static void ttc_idle(const ttc_priv_t *priv) {
    /* Stop counter and mask events */
    XTtcPs_WriteReg(priv->base, XTTCPS_IER_OFFSET, 0U);
    XTtcPs_WriteReg(priv->base, XTTCPS_CNT_CNTRL_OFFSET, TTC_IDLE);
    /* Reading ISR acknowledges all latched events on this counter */
    XTtcPs_ReadReg(priv->base, XTTCPS_ISR_OFFSET);
}

static mr_bool_t ttc_running(const ttc_priv_t *priv) {
    /* Check counter disable bit */
    return !(XTtcPs_ReadReg(priv->base, XTTCPS_CNT_CNTRL_OFFSET)
             & XTTCPS_CNT_CNTRL_DIS_MASK);
}

static mr_irq_return_t ttc_irq(mr_uint32_t irq, void *owner) {
    mr_driver_t *drv = owner;
    ttc_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t status;

    MR_IGNORE(irq);

    /* Check driver state */
    if (!mr_driver_is_ready(drv)) {
        ttc_idle(priv);
        priv->notify = MR_FALSE;
        __asm__ volatile ("dsb sy" : : : "memory");
        return MR_IRQ_HANDLED;
    }

    /* Handle interval match interrupt */
    status = XTtcPs_ReadReg(priv->base, XTTCPS_ISR_OFFSET);
    if ((status & XTTCPS_IXR_INTERVAL_MASK) && ttc_running(priv)) {
        /* The TTC has no single-shot mode; stop it on the first IRQ */
        if (priv->config.mode == MR_TMR_MODE_ONESHOT) {
            ttc_idle(priv);
        }
        __asm__ volatile ("dsb sy" : : : "memory");

        /* Raise TMR event */
        if (priv->notify) {
            mr_tmr_event_raise(drv, MR_TMR_WAIT_TIMEOUT);
        }
        return MR_IRQ_HANDLED;
    }
    return MR_IRQ_NONE;
}

static mr_err_t ttc_configure(const mr_driver_t *drv,
                              const mr_tmr_config_t *config) {
    mr_uint64_t unit, count, scaled, actual;
    ttc_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t exponent, clock, irq;
    const XTtcPs_Config *hw;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    if (config->period == 0U) {
        return -MR_EINVAL;
    }

    /* Check TMR resources */
    if (priv->device_id > MR_UINT16_MAX) {
        return -MR_EINVAL;
    }
    hw = XTtcPs_LookupConfig((mr_uint16_t)priv->device_id);
    if ((!hw) || (hw->InputClockHz == 0U)) {
        return -MR_ENODEV;
    }
    irq = ttc_irq_id(hw->BaseAddress);
    if (irq == TTC_IRQ_NONE) {
        return -MR_ENODEV;
    }

    /* Calculate TMR period */
    if (config->period > (MR_UINT64_MAX / hw->InputClockHz)) {
        return -MR_EINVAL;
    }
    scaled = config->period * hw->InputClockHz;
    count = 0U;
    for (exponent = 0U; exponent <= 16U; exponent++) {
        unit = TTC_NS << exponent;
        count = scaled / unit + ((scaled % unit) != 0U);
        if (count <= XTTCPS_INTERVAL_VAL_MASK) {
            break;
        }
    }
    if (exponent > 16U) {
        return -MR_EINVAL;
    }
    clock = (exponent == 0U)
              ? 0U
              : (((exponent - 1U) << 1U) | XTTCPS_CLK_CNTRL_PS_EN_MASK);
    actual = ((count << exponent) * TTC_NS) / hw->InputClockHz;

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check TMR state */
    if ((priv->base != 0U) && ttc_running(priv)) {
        ret = -MR_EBUSY;
        goto _exit;
    }

    /* Claim timer */
    if (priv->base == 0U) {
        ret = mr_irq_request(irq, ttc_irq, (mr_driver_t *)drv,
                             MR_IRQ_LEVEL_HIGH);
        if (ret != 0) {
            goto _exit;
        }
        priv->base = hw->BaseAddress;
        ttc_idle(priv);
    }

    /* Init TMR */
    XTtcPs_WriteReg(priv->base, XTTCPS_CLK_CNTRL_OFFSET, clock);
    XTtcPs_WriteReg(priv->base, XTTCPS_INTERVAL_VAL_OFFSET, count);

    /* Save TMR configuration */
    priv->config = *config;
    priv->config.period = actual;
    __asm__ volatile ("dsb sy" : : : "memory");
    ret = 0;
_exit:
    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return ret;
}

static mr_err_t ttc_configuration(const mr_driver_t *drv,
                                  mr_tmr_config_t *config) {
    const ttc_priv_t *priv = MR_DRIVER_PRIV(drv);

    /* Check TMR state */
    if (priv->config.period == 0U) {
        return -MR_EPERM;
    }

    /* Get configuration */
    *config = priv->config;
    return 0;
}

static mr_err_t ttc_start(const mr_driver_t *drv) {
    const ttc_priv_t *priv = MR_DRIVER_PRIV(drv);
    int mask;

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check TMR state */
    if (priv->config.period == 0U) {

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return -MR_EPERM;
    }
    if (ttc_running(priv)) {

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return -MR_EBUSY;
    }

    /* Start the counter */
    ttc_idle(priv);
    if ((priv->config.mode == MR_TMR_MODE_ONESHOT) || priv->notify) {
        XTtcPs_WriteReg(priv->base, XTTCPS_IER_OFFSET,
                        XTTCPS_IXR_INTERVAL_MASK);
    }
    XTtcPs_WriteReg(priv->base, XTTCPS_CNT_CNTRL_OFFSET,
                    (TTC_IDLE & ~XTTCPS_CNT_CNTRL_DIS_MASK)
                        | XTTCPS_CNT_CNTRL_RST_MASK);

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return 0;
}

static mr_err_t ttc_stop(const mr_driver_t *drv) {
    const ttc_priv_t *priv = MR_DRIVER_PRIV(drv);
    int mask;

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Stop the counter */
    if (priv->base != 0U) {
        ttc_idle(priv);
    }

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return 0;
}

static mr_err_t ttc_is_busy(const mr_driver_t *drv, mr_bool_t *busy) {
    const ttc_priv_t *priv = MR_DRIVER_PRIV(drv);

    /* Get counter state */
    *busy = (priv->base != 0U) && ttc_running(priv);
    return 0;
}

static mr_err_t ttc_event_control(const mr_driver_t *drv, mr_uint32_t events,
                                  mr_bool_t enable) {
    ttc_priv_t *priv = MR_DRIVER_PRIV(drv);
    int mask;

    /* Check parameter */
    if ((events & ~MR_TMR_WAIT_TIMEOUT) != 0U) {
        return -MR_ENOSYS;
    }
    if (events == 0U) {
        return 0;
    }

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Update event state */
    priv->notify = enable;
    if ((priv->base != 0U) && ttc_running(priv)
        && (priv->config.mode == MR_TMR_MODE_PERIODIC)) {
        XTtcPs_ReadReg(priv->base, XTTCPS_ISR_OFFSET);
        XTtcPs_WriteReg(priv->base, XTTCPS_IER_OFFSET,
                        enable ? XTTCPS_IXR_INTERVAL_MASK : 0U);
    }

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return 0;
}

/* Instance install */
#define ZYNQ_TTC_INSTALL(_id, _ops)                                            \
    static ttc_priv_t MR_CAT(__ttc_priv_, _id) = {                             \
        .device_id = MR_HT_DRIVER_PROP(_id, xlnx_device_id),                   \
    };                                                                         \
    MR_HT_TMR_INSTALL(_id, &MR_CAT(__ttc_priv_, _id), _ops)
MR_HT_DRIVER_FOREACH(ZYNQ_TTC_INSTALL, &__ttc_ops);
#endif /* MR_HT_HAS_DRIVER() */
#endif /* defined(MR_USE_DRIVER_TMR) */
