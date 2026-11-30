/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#include <mrX/port/mr_port_irq.h>

void mr_platform_init(void) {
    /* Disable interrupt */
    mr_port_irq_disable();

    /* Init Zynq-7000 irq */
    mr_zynq7000_platform_irq_init();

    /* Init Zynq-7000 clock */
    mr_zynq7000_platform_clock_init();

    /* Enable interrupt */
    mr_port_irq_enable(0);
}
