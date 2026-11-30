/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __MR_PLATFORM_H__
#define __MR_PLATFORM_H__

#include <mrX/mr_config.h>
#include <mrX/libc/mr_types.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup Platform
 * @{
 */

/**
 * @brief This function initializes the Zynq-7000 GIC and registers it with
 * the kernel IRQ subsystem.
 *
 * @note Preserves the local IRQ mask on success. SPIs support active-high
 * level and rising edge only. SGI and PPI triggers are fixed by hardware.
 */
extern void mr_zynq7000_platform_irq_init(void);

/**
 * @brief This function initializes the Zynq-7000 clock port for mrX.
 *
 * @note Uses the BSP global timer at CPU clock / 2 without resetting it.
 */
extern void mr_zynq7000_platform_clock_init(void);

/**
 * @brief This function initializes the Zynq-7000 platform.
 *
 * @note Called once during kernel startup on CPU0 with a classic Vitis
 * Standalone BSP. Board code must configure PS clocks and pin mux first.
 * mrX owns the GIC and any peripherals bound to its drivers. Serialize
 * calls that access the same peripheral. Enables local IRQ on success.
 */
extern void mr_platform_init(void);

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_PLATFORM_H__ */
