/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-01-08        MacRsh        First version
 * @date 2026-09-07        MacRsh        Init irq defer
 */

#include <mrX/platform/mr_platform.h>

extern void mr_win_platform_irq_init(void);
extern void mr_win_platform_clock_init(void);
extern void mr_win_platform_irq_defer_init(void);

void mr_platform_init(void) {
    /* Init platform irq */
    mr_win_platform_irq_init();

    /* Init platform clock */
    mr_win_platform_clock_init();

    /* Init platform irq defer */
    mr_win_platform_irq_defer_init();
}
