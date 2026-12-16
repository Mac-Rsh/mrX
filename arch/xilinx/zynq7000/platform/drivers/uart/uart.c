/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#if defined(MR_USE_DRIVER_UART)
#include <mrX/drivers/uart/mr_uart.h>
#include <mrX/kernel/mr_irq.h>
#include <mrX/port/mr_port_irq.h>

/* HardTree compatible */
#define MR_HT_COMPAT                    xlnx_zynq7000_uart
#if MR_HT_HAS_DRIVER()
#include <mrX/platform/mr_zynq7000_uart.h>
#include "xuartps.h"

/* Driver UART operations */
static mr_err_t uart_configure(const mr_driver_t *drv,
                               const mr_uart_config_t *config);
static mr_err_t uart_configuration(const mr_driver_t *drv,
                                   mr_uart_config_t *config);
static mr_ssize_t uart_read(const mr_driver_t *drv, void *buf, mr_size_t size);
static mr_ssize_t uart_write(const mr_driver_t *drv, const void *buf,
                             mr_size_t size);
static mr_err_t uart_event_control(const mr_driver_t *drv, mr_uint32_t events,
                                   mr_bool_t enable);
MR_UNUSED static const mr_uart_ops_t __uart_ops = {
    .configure = uart_configure,
    .configuration = uart_configuration,
    .read = uart_read,
    .write = uart_write,
    .event_control = uart_event_control,
};

/* UART RX error IRQ definition */
#define UART_RX_ERRORS                                                         \
    (XUARTPS_IXR_OVER | XUARTPS_IXR_FRAMING | XUARTPS_IXR_PARITY)

/* UART RX event definition */
#define UART_RX_EVENTS                                                         \
    (MR_UART_WAIT_RX_READY | MR_UART_WAIT_RX_ERROR)

/* UART reset poll limit definition */
#define UART_RESET_POLL_LIMIT           (100000U)

/* UART FIFO depth definition */
#define UART_FIFO_DEPTH                 (64U)

/* UART private type */
typedef struct uart_priv {
    mr_uint32_t device_id;
    UINTPTR base;
    mr_uint32_t events;
    mr_uart_config_t config;
    mr_bool_t configured;
} uart_priv_t;

static mr_irq_return_t uart_irq(mr_uint32_t irq, void *owner) {
    mr_driver_t *drv = owner;
    uart_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t pending, events;

    MR_IGNORE(irq);

    /* Check IRQ state */
    pending = XUartPs_ReadReg(priv->base, XUARTPS_ISR_OFFSET)
            & XUartPs_ReadReg(priv->base, XUARTPS_IMR_OFFSET);
    if (pending == 0U) {
        return MR_IRQ_NONE;
    }
    if (!mr_driver_is_ready(drv)) {
        XUartPs_WriteReg(priv->base, XUARTPS_IDR_OFFSET, XUARTPS_IXR_MASK);
        XUartPs_WriteReg(priv->base, XUARTPS_ISR_OFFSET, pending);
        priv->events = 0U;
        __asm__ volatile ("dsb sy" : : : "memory");
        return MR_IRQ_HANDLED;
    }
    /* Clear sampled RX flags */
    XUartPs_WriteReg(priv->base, XUARTPS_ISR_OFFSET, pending);

    /* Build UART event */
    events = 0U;
    if ((pending & XUARTPS_IXR_RXOVR) && XUartPs_IsReceiveData(priv->base)) {
        /* Notify once per unread batch; uart_read rearms after draining it */
        XUartPs_WriteReg(priv->base, XUARTPS_IDR_OFFSET, XUARTPS_IXR_RXOVR);
        events |= MR_UART_WAIT_RX_READY;
    }
    if ((pending & UART_RX_ERRORS) != 0U) {
        events |= MR_UART_WAIT_RX_ERROR;
    }
    __asm__ volatile ("dsb sy" : : : "memory");

    /* Raise UART event */
    if (events != 0U) {
        mr_uart_event_raise(drv, events);
    }
    return MR_IRQ_HANDLED;
}

static mr_err_t uart_baud(mr_uint32_t clock_hz, mr_uint32_t baud,
                          mr_uint32_t *generator, mr_uint32_t *divider) {
    mr_uint32_t div, actual, error, best;
    mr_uint64_t target, gen;

    /* Check parameter */
    if (baud == 0U) {
        return -MR_EINVAL;
    }

    /* Find a representable divisor without truncating intermediate products */
    best = MR_UINT32_MAX;
    for (div = 4U; div <= XUARTPS_BAUDDIV_MASK; div++) {
        target = (mr_uint64_t)baud * (div + 1U);
        gen = (clock_hz + target / 2U) / target;
        if ((gen == 0U) || (gen > XUARTPS_BAUDGEN_MASK)) {
            continue;
        }
        actual = clock_hz / ((mr_uint32_t)gen * (div + 1U));
        error = (actual > baud) ? (actual - baud) : (baud - actual);
        if (error < best) {
            best = error;
            *generator = (mr_uint32_t)gen;
            *divider = div;
        }
    }
    return ((mr_uint64_t)best * 100U <= (mr_uint64_t)baud * 3U) ? 0
                                                                : -MR_EINVAL;
}

static mr_err_t uart_format(const mr_uart_config_t *config, mr_uint32_t *mode,
                            mr_uint32_t *control) {
    static const mr_uint32_t data_bits[] = {
        [MR_UART_DATA_BITS_6] = XUARTPS_MR_CHARLEN_6_BIT,
        [MR_UART_DATA_BITS_7] = XUARTPS_MR_CHARLEN_7_BIT,
        [MR_UART_DATA_BITS_8] = XUARTPS_MR_CHARLEN_8_BIT,
    };
    static const mr_uint32_t stop_bits[] = {
        [MR_UART_STOP_BITS_1] = XUARTPS_MR_STOPMODE_1_BIT,
        [MR_UART_STOP_BITS_1_5] = XUARTPS_MR_STOPMODE_1_5_BIT,
        [MR_UART_STOP_BITS_2] = XUARTPS_MR_STOPMODE_2_BIT,
    };
    static const mr_uint32_t parity[] = {
        [MR_UART_PARITY_NONE] = XUARTPS_MR_PARITY_NONE,
        [MR_UART_PARITY_ODD] = XUARTPS_MR_PARITY_ODD,
        [MR_UART_PARITY_EVEN] = XUARTPS_MR_PARITY_EVEN,
    };

    /* Check parameter */
    if ((config->stop_bits >= MR_ARRAY_SIZE(stop_bits))
        || (config->parity >= MR_ARRAY_SIZE(parity))
        || (config->mode > MR_UART_MODE_TX_RX)) {
        return -MR_EINVAL;
    }
    if ((config->data_bits == MR_UART_DATA_BITS_5)
        || (config->flow_ctrl != MR_UART_FLOW_CTRL_NONE)) {
        return -MR_ENOSYS;
    }

    /* Translate format and control bits */
    *mode = data_bits[config->data_bits] | stop_bits[config->stop_bits]
          | parity[config->parity];
    *control = ((config->mode == MR_UART_MODE_RX) ? XUARTPS_CR_TX_DIS
                                                  : XUARTPS_CR_TX_EN)
             | ((config->mode == MR_UART_MODE_TX) ? XUARTPS_CR_RX_DIS
                                                  : XUARTPS_CR_RX_EN);
    return 0;
}

static mr_uint32_t uart_event_bits(mr_uint32_t events) {
    /* Translate UART event bits */
    return ((events & MR_UART_WAIT_RX_READY) ? XUARTPS_IXR_RXOVR : 0U)
         | ((events & MR_UART_WAIT_RX_ERROR) ? UART_RX_ERRORS : 0U);
}

static mr_err_t uart_configure(const mr_driver_t *drv,
                               const mr_uart_config_t *config) {
    mr_uint32_t mode, control, generator, divider, irq, i;
    uart_priv_t *priv = MR_DRIVER_PRIV(drv);
    const XUartPs_Config *hw;
    mr_err_t ret;
    int mask;

    /* Stop controller when baud_rate == 0 */
    if (config->baud_rate == 0U) {
        if (priv->base == 0U) {
            priv->config = *config;
            return 0;
        }

        /* Disable interrupt */
        mask = mr_port_irq_disable();

        if (priv->configured && (priv->config.mode != MR_UART_MODE_RX)
            && ((XUartPs_ReadReg(priv->base, XUARTPS_SR_OFFSET)
                 & (XUARTPS_SR_TXEMPTY | XUARTPS_SR_TACTIVE))
                != XUARTPS_SR_TXEMPTY)
            && (!MR_DRIVER_IS_DYING(drv))) {
            ret = -MR_EBUSY;
            goto _exit;
        }
        XUartPs_WriteReg(priv->base, XUARTPS_IDR_OFFSET, XUARTPS_IXR_MASK);
        __asm__ volatile ("dsb sy" : : : "memory");
        XUartPs_WriteReg(priv->base, XUARTPS_CR_OFFSET,
                         XUARTPS_CR_TX_DIS | XUARTPS_CR_RX_DIS);
        XUartPs_WriteReg(priv->base, XUARTPS_ISR_OFFSET, XUARTPS_IXR_MASK);
        priv->configured = MR_FALSE;
        priv->events = 0U;
        priv->config = *config;
        ret = 0;
        goto _exit;
    }

    /* Check UART resources */
    if (priv->device_id > MR_UINT16_MAX) {
        return -MR_EINVAL;
    }
    hw = XUartPs_LookupConfig((mr_uint16_t)priv->device_id);
    if ((!hw) || (hw->InputClockHz == 0U)
        || ((hw->BaseAddress != XPS_UART0_BASEADDR)
            && (hw->BaseAddress != XPS_UART1_BASEADDR))) {
        return -MR_ENODEV;
    }
#if defined(MR_ZYNQ7000_STDOUT_BASEADDR)
    if (hw->BaseAddress == MR_ZYNQ7000_STDOUT_BASEADDR) {
        return -MR_EBUSY;
    }
#endif /* defined(MR_ZYNQ7000_STDOUT_BASEADDR) */

    /* Build UART frame */
    ret = uart_format(config, &mode, &control);
    if (ret != 0) {
        return ret;
    }

    /* Calculate baud rate divisor */
    ret = uart_baud(hw->InputClockHz, config->baud_rate, &generator, &divider);
    if (ret != 0) {
        return ret;
    }

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check UART state */
    if (priv->configured && (priv->config.mode != MR_UART_MODE_RX)
        && ((XUartPs_ReadReg(priv->base, XUARTPS_SR_OFFSET)
             & (XUARTPS_SR_TXEMPTY | XUARTPS_SR_TACTIVE))
            != XUARTPS_SR_TXEMPTY)) {
        ret = -MR_EBUSY;
        goto _exit;
    }

    /* Claim UART irq */
    if (priv->base == 0U) {
        irq = (hw->BaseAddress == XPS_UART0_BASEADDR) ? XPS_UART0_INT_ID
                                                      : XPS_UART1_INT_ID;
        ret = mr_irq_request(irq, uart_irq, (mr_driver_t *)drv,
                             MR_IRQ_LEVEL_HIGH);
        if (ret != 0) {
            goto _exit;
        }
        priv->base = hw->BaseAddress;
    }

    /* Init UART */
    XUartPs_WriteReg(priv->base, XUARTPS_IDR_OFFSET, XUARTPS_IXR_MASK);
    __asm__ volatile ("dsb sy" : : : "memory");
    XUartPs_WriteReg(priv->base, XUARTPS_CR_OFFSET,
                     XUARTPS_CR_TX_DIS | XUARTPS_CR_RX_DIS);
    XUartPs_WriteReg(priv->base, XUARTPS_MR_OFFSET, mode);
    XUartPs_WriteReg(priv->base, XUARTPS_MODEMCR_OFFSET, 0U);
    XUartPs_WriteReg(priv->base, XUARTPS_BAUDGEN_OFFSET, generator);
    XUartPs_WriteReg(priv->base, XUARTPS_BAUDDIV_OFFSET, divider);
    XUartPs_WriteReg(priv->base, XUARTPS_CR_OFFSET,
                     XUARTPS_CR_TXRST | XUARTPS_CR_RXRST);
    for (i = 0U; i < UART_RESET_POLL_LIMIT; i++) {
        if (!(XUartPs_ReadReg(priv->base, XUARTPS_CR_OFFSET)
              & (XUARTPS_CR_TXRST | XUARTPS_CR_RXRST))) {
            break;
        }
    }
    if (i == UART_RESET_POLL_LIMIT) {
        priv->configured = MR_FALSE;
        priv->events = 0U;
        ret = -MR_ETIMEDOUT;
        goto _exit;
    }

    /* Configure RX watermark and IRQs */
    XUartPs_WriteReg(priv->base, XUARTPS_RXWM_OFFSET, 1U);
    XUartPs_WriteReg(priv->base, XUARTPS_RXTOUT_OFFSET, 0U);
    XUartPs_WriteReg(priv->base, XUARTPS_ISR_OFFSET, XUARTPS_IXR_MASK);

    /* Update UART state */
    priv->config = *config;
    priv->config.baud_rate = hw->InputClockHz / (generator * (divider + 1U));
    priv->configured = MR_TRUE;
    if (config->mode == MR_UART_MODE_TX) {
        priv->events = 0U;
    }
    XUartPs_WriteReg(priv->base, XUARTPS_CR_OFFSET, control);

    /* Update UART interrupt */
    XUartPs_WriteReg(priv->base, XUARTPS_IER_OFFSET,
                     uart_event_bits(priv->events));
_exit:
    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return ret;
}

static mr_err_t uart_configuration(const mr_driver_t *drv,
                                   mr_uart_config_t *config) {
    const uart_priv_t *priv = MR_DRIVER_PRIV(drv);

    /* Check UART state */
    if (!priv->configured) {
        return -MR_EPERM;
    }

    /* Get configuration */
    *config = priv->config;
    return 0;
}

static mr_ssize_t uart_read(const mr_driver_t *drv, void *buf, mr_size_t size) {
    const uart_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint8_t *data;
    mr_bool_t rearm;
    mr_size_t i;
    int mask;

    /* Bound the masked critical section to a single FIFO */
    if (size > UART_FIFO_DEPTH) {
        size = UART_FIFO_DEPTH;
    }

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check RX state */
    if ((!priv->configured) || (priv->config.mode == MR_UART_MODE_TX)) {

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return -MR_EPERM;
    }

    /* Clear the old watermark before draining the FIFO */
    rearm = (priv->events & MR_UART_WAIT_RX_READY)
         && (!(XUartPs_ReadReg(priv->base, XUARTPS_IMR_OFFSET)
               & XUARTPS_IXR_RXOVR));
    if (rearm) {
        XUartPs_WriteReg(priv->base, XUARTPS_ISR_OFFSET, XUARTPS_IXR_RXOVR);
    }
    data = buf;
    for (i = 0U; (i < size) && XUartPs_IsReceiveData(priv->base); i++) {
        data[i] = (mr_uint8_t)XUartPs_ReadReg(priv->base, XUARTPS_FIFO_OFFSET);
    }
    if (rearm && ((i < size) || (!XUartPs_IsReceiveData(priv->base)))) {
        XUartPs_WriteReg(priv->base, XUARTPS_IER_OFFSET, XUARTPS_IXR_RXOVR);
    }

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return (mr_ssize_t)i;
}

static mr_ssize_t uart_write(const mr_driver_t *drv, const void *buf,
                             mr_size_t size) {
    const uart_priv_t *priv = MR_DRIVER_PRIV(drv);
    const mr_uint8_t *data;
    mr_size_t i;

    /* Bound the write to a single FIFO */
    data = buf;
    if (size > UART_FIFO_DEPTH) {
        size = UART_FIFO_DEPTH;
    }

    /* Check TX state */
    if ((!priv->configured) || (priv->config.mode == MR_UART_MODE_RX)) {
        return -MR_EPERM;
    }

    /* Write data to TX FIFO */
    for (i = 0U; (i < size) && (!XUartPs_IsTransmitFull(priv->base)); i++) {
        XUartPs_WriteReg(priv->base, XUARTPS_FIFO_OFFSET, data[i]);
    }
    return (mr_ssize_t)i;
}

static mr_err_t uart_event_control(const mr_driver_t *drv, mr_uint32_t events,
                                   mr_bool_t enable) {
    uart_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t hw, changed;
    mr_bool_t ready;
    int mask;

    /* Check parameter */
    if ((events & ~UART_RX_EVENTS) != 0U) {
        return -MR_ENOSYS;
    }
    if (events == 0U) {
        return 0;
    }

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check UART state */
    if ((!priv->configured) || (priv->config.mode == MR_UART_MODE_TX)) {

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return enable ? -MR_EPERM : 0;
    }

    /* Update event mask */
    ready = MR_FALSE;
    if (enable) {
        changed = events & ~priv->events;
        priv->events |= changed;
        hw = uart_event_bits(changed);
        XUartPs_WriteReg(priv->base, XUARTPS_ISR_OFFSET, hw);
        /* An already nonempty FIFO may not produce another watermark edge */
        if ((changed & MR_UART_WAIT_RX_READY)
            && XUartPs_IsReceiveData(priv->base)) {
            hw &= ~XUARTPS_IXR_RXOVR;
            ready = MR_TRUE;
        }
        XUartPs_WriteReg(priv->base, XUARTPS_IER_OFFSET, hw);
    } else {
        priv->events &= ~events;
        hw = uart_event_bits(events);
        XUartPs_WriteReg(priv->base, XUARTPS_IDR_OFFSET, hw);
        XUartPs_WriteReg(priv->base, XUARTPS_ISR_OFFSET, hw);
    }

    /* Enable interrupt */
    mr_port_irq_enable(mask);

    /* Raise RX ready event */
    if (ready) {
        mr_uart_event_raise((mr_driver_t *)drv, MR_UART_WAIT_RX_READY);
    }
    return 0;
}

/* Instance install */
#define ZYNQ_UART_INSTALL(_id, _ops)                                           \
    static uart_priv_t MR_CAT(__uart_priv_, _id) = {                           \
        .device_id = MR_HT_DRIVER_PROP(_id, xlnx_device_id),                   \
    };                                                                         \
    MR_HT_UART_INSTALL(_id, &MR_CAT(__uart_priv_, _id), _ops)
MR_HT_DRIVER_FOREACH(ZYNQ_UART_INSTALL, &__uart_ops);
#endif /* MR_HT_HAS_DRIVER() */
#endif /* defined(MR_USE_DRIVER_UART) */
