/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#ifndef __MR_ZYNQ7000_UART_H__
#define __MR_ZYNQ7000_UART_H__

#include "xparameters.h"
#include "xparameters_ps.h"

/* Reserve the PS UART selected by the BSP for standard output */
#if defined(STDOUT_BASEADDRESS)                                                \
    && ((STDOUT_BASEADDRESS == XPS_UART0_BASEADDR)                             \
        || (STDOUT_BASEADDRESS == XPS_UART1_BASEADDR))
#define MR_ZYNQ7000_STDOUT_BASEADDR     STDOUT_BASEADDRESS
#endif /* PS UART standard output */

#endif /* __MR_ZYNQ7000_UART_H__ */
