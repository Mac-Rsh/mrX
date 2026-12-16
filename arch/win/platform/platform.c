/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-01-08        MacRsh        First version
 * @date 2026-09-07        MacRsh        Init irq defer
 */

#include <mrX/platform/mr_platform.h>

/* Windows port initialization */
extern void mr_win_platform_irq_init(void);
extern void mr_win_platform_clock_init(void);
extern void mr_win_platform_irq_defer_init(void);

void mr_platform_init(void) {
    /* Init the IRQ lock before starting host worker threads */
    mr_win_platform_irq_init();

    /* Init Windows clock */
    mr_win_platform_clock_init();

    /* Init deferred IRQ execution */
    mr_win_platform_irq_defer_init();
}
