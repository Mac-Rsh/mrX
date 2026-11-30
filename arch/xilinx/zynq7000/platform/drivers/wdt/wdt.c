/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#if defined(MR_USE_DRIVER_WDT)
#include <mrX/drivers/wdt/mr_wdt.h>
#include <mrX/port/mr_port_irq.h>

/* HardTree compatible */
#define MR_HT_COMPAT                    xlnx_zynq7000_scu_wdt
#if MR_HT_HAS_DRIVER()
#include "xparameters.h"
#include "xscuwdt_hw.h"

/* Driver WDT operations */
static mr_err_t wdt_configure(const mr_driver_t *drv,
                              const mr_wdt_config_t *config);
static mr_err_t wdt_configuration(const mr_driver_t *drv,
                                  mr_wdt_config_t *config);
static mr_err_t wdt_start(const mr_driver_t *drv);
static mr_err_t wdt_stop(const mr_driver_t *drv);
static mr_err_t wdt_feed(const mr_driver_t *drv);
static mr_err_t wdt_is_busy(const mr_driver_t *drv, mr_bool_t *busy);
MR_UNUSED static const mr_wdt_ops_t __wdt_ops = {
    .configure = wdt_configure,
    .configuration = wdt_configuration,
    .start = wdt_start,
    .stop = wdt_stop,
    .feed = wdt_feed,
    .is_busy = wdt_is_busy,
};

/* SCU watchdog definition */
#define WDT_BASE                        (0xf8f00620U)
#define WDT_HZ                                                                 \
    (XPAR_CPU_CORTEXA9_CORE_CLOCK_FREQ_HZ / 2U)
#define WDT_DIVISOR                     (256U)
#define WDT_MS_SCALE                    (1000ULL * WDT_DIVISOR)

/* WDT private type */
typedef struct wdt_priv {
    mr_uint32_t load;
} wdt_priv_t;

/* SCU WDT owner */
static const mr_driver_t *__wdt_owner;

static mr_err_t wdt_configure(const mr_driver_t *drv,
                              const mr_wdt_config_t *config) {
    wdt_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint64_t ticks;
    int mask;

    /* Check parameter */
    if ((config->feed_min != 0U) || (config->pretimeout != 0U)) {
        return -MR_ENOSYS;
    }
    if ((config->feed_max == 0U)
        || (config->feed_max
            > ((mr_uint64_t)MR_UINT32_MAX * WDT_MS_SCALE) / WDT_HZ)) {
        return -MR_EINVAL;
    }

    /* Quantize timeout */
    ticks = (config->feed_max * WDT_HZ + WDT_MS_SCALE - 1U) / WDT_MS_SCALE;

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check WDT state */
    if (__wdt_owner) {

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return -MR_EBUSY;
    }

    /* Save WDT configuration */
    priv->load = (mr_uint32_t)ticks;

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return 0;
}

static mr_err_t wdt_configuration(const mr_driver_t *drv,
                                  mr_wdt_config_t *config) {
    const wdt_priv_t *priv = MR_DRIVER_PRIV(drv);

    /* Check WDT state */
    if (priv->load == 0U) {
        return -MR_EPERM;
    }

    /* Get WDT configuration */
    config->feed_max = ((mr_uint64_t)priv->load * WDT_MS_SCALE) / WDT_HZ;
    config->pretimeout = 0U;
    config->feed_min = 0U;
    return 0;
}

static mr_err_t wdt_start(const mr_driver_t *drv) {
    const wdt_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_err_t ret;
    int mask;

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check WDT state */
    if (priv->load == 0U) {
        ret = -MR_EPERM;
        goto _exit;
    }
    if (__wdt_owner
        || (XScuWdt_ReadReg(WDT_BASE, XSCUWDT_CONTROL_OFFSET)
            & XSCUWDT_CONTROL_WD_ENABLE_MASK)) {
        ret = -MR_EBUSY;
        goto _exit;
    }

    /* Start WDT */
    XScuWdt_WriteReg(WDT_BASE, XSCUWDT_LOAD_OFFSET, priv->load);
    XScuWdt_WriteReg(WDT_BASE, XSCUWDT_CONTROL_OFFSET,
                     ((WDT_DIVISOR - 1U) << XSCUWDT_CONTROL_PRESCALER_SHIFT)
                         | XSCUWDT_CONTROL_WD_MODE_MASK
                         | XSCUWDT_CONTROL_WD_ENABLE_MASK);
    __asm__ volatile ("dsb sy" : : : "memory");
    __wdt_owner = drv;
    ret = 0;
_exit:
    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return ret;
}

static mr_err_t wdt_stop(const mr_driver_t *drv) {
    mr_uint32_t control;
    int mask;

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check WDT state */
    if (__wdt_owner != drv) {

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return -MR_EPERM;
    }

    /* Stop WDT: switch to timer mode, then clear the enable bit */
    XScuWdt_WriteReg(WDT_BASE, XSCUWDT_DISABLE_OFFSET, XSCUWDT_DISABLE_VALUE1);
    XScuWdt_WriteReg(WDT_BASE, XSCUWDT_DISABLE_OFFSET, XSCUWDT_DISABLE_VALUE2);
    XScuWdt_WriteReg(WDT_BASE, XSCUWDT_CONTROL_OFFSET, 0U);
    control = XScuWdt_ReadReg(WDT_BASE, XSCUWDT_CONTROL_OFFSET);
    if ((control
         & (XSCUWDT_CONTROL_WD_MODE_MASK | XSCUWDT_CONTROL_WD_ENABLE_MASK))
        != 0U) {

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return -MR_EIO;
    }
    __wdt_owner = MR_NULL;

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return 0;
}

static mr_err_t wdt_feed(const mr_driver_t *drv) {
    const wdt_priv_t *priv = MR_DRIVER_PRIV(drv);
    int mask;

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check WDT state */
    if (__wdt_owner != drv) {

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return -MR_EPERM;
    }

    /* Feed WDT using the same load value as XScuWdt_RestartWdt */
    XScuWdt_WriteReg(WDT_BASE, XSCUWDT_LOAD_OFFSET, priv->load);

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return 0;
}

static mr_err_t wdt_is_busy(const mr_driver_t *drv, mr_bool_t *busy) {
    mr_uint32_t control;
    int mask;

    MR_IGNORE(drv);

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Get WDT state */
    if (__wdt_owner != MR_NULL) {
        *busy = MR_TRUE;
    } else {
        control = XScuWdt_ReadReg(WDT_BASE, XSCUWDT_CONTROL_OFFSET);
        if ((control & XSCUWDT_CONTROL_WD_ENABLE_MASK) != 0U) {
            *busy = MR_TRUE;
        } else {
            *busy = MR_FALSE;
        }
    }

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return 0;
}

/* Instance install */
#define ZYNQ_WDT_INSTALL(_id, _ops)                                            \
    static wdt_priv_t MR_CAT(__wdt_priv_, _id) = {0};                          \
    MR_HT_WDT_INSTALL(_id, &MR_CAT(__wdt_priv_, _id), _ops)
MR_HT_DRIVER_FOREACH(ZYNQ_WDT_INSTALL, &__wdt_ops);
#endif /* MR_HT_HAS_DRIVER() */
#endif /* defined(MR_USE_DRIVER_WDT) */
