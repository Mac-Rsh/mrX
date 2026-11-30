/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#include <mrX/platform/mr_zynq7000_uart.h>
#include <mrX/port/mr_port_output.h>
#include <mrX/port/mr_port_irq.h>
#include <mrX/libc/mr_errno.h>

#if defined(MR_ZYNQ7000_STDOUT_BASEADDR)
#include "xuartps_hw.h"

/* UART transmit poll limit definition */
#define UART_TX_POLL_LIMIT              (100000U)

static int output_uart(const char *buf, mr_size_t size) {
    const UINTPTR base = MR_ZYNQ7000_STDOUT_BASEADDR;
    mr_uint32_t attempts;
    mr_bool_t ready;
    mr_size_t i;
    int mask;

    for (i = 0U; i < size; i++) {
        for (attempts = 0U; attempts < UART_TX_POLL_LIMIT; attempts++) {
            /* Disable interrupt */
            mask = mr_port_irq_disable();

            /* Check and write FIFO */
            ready = !XUartPs_IsTransmitFull(base);
            if (ready) {
                XUartPs_WriteReg(base, XUARTPS_FIFO_OFFSET, (mr_uint8_t)buf[i]);
            }

            /* Enable interrupt */
            mr_port_irq_enable(mask);
            if (ready) {
                break;
            }
        }
        if (attempts == UART_TX_POLL_LIMIT) {
            return (i != 0U) ? (int)i : -MR_ETIMEDOUT;
        }
    }
    return (int)i;
}
#endif /* defined(MR_ZYNQ7000_STDOUT_BASEADDR) */

int mr_port_output(const char *buf, mr_size_t size) {
    /* Check parameter */
    if (((!buf) && (size != 0U)) || (size > (mr_size_t)MR_INT32_MAX)) {
        return -MR_EINVAL;
    }
    if (size == 0U) {
        return 0;
    }

#if defined(MR_ZYNQ7000_STDOUT_BASEADDR)
    /* Output data */
    return output_uart(buf, size);
#else
    /* Output unsupported */
    return -MR_ENODEV;
#endif /* defined(MR_ZYNQ7000_STDOUT_BASEADDR) */
}
