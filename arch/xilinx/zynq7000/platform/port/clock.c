/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#include <mrX/port/mr_port_clock.h>
#include <mrX/port/mr_port_assert.h>
#include <mrX/port/mr_port_irq.h>
#include <mrX/kernel/mr_clock.h>
#include <mrX/kernel/mr_initcall.h>
#include <mrX/kernel/mr_irq.h>
#include "xparameters.h"
#include "xscutimer.h"
#include "xtime_l.h"
#include "xil_io.h"

#if (defined(SDT) || !defined(XPAR_CPU_CORTEXA9_CORE_CLOCK_FREQ_HZ))
#error "Zynq-7000 requires a classic Cortex-A9 Standalone BSP"
#endif /* (defined(SDT) || !defined(XPAR_CPU_CORTEXA9_CORE_CLOCK_FREQ_HZ)) */

/* Cortex-A9 timer definition */
#define CLOCK_HZ                                                               \
    (XPAR_CPU_CORTEXA9_CORE_CLOCK_FREQ_HZ / 2U)
#define GLOBAL_TIMER_ENABLE             (1U << 0)
#define GLOBAL_TIMER_PRESCALER_MASK     (0xffU << 8)

#if (MR_CFG_TICK_PER_SECOND > (CLOCK_HZ / 2U) || (MR_CFG_TICK_PER_SECOND < 1))
#error "Zynq-7000 system tick must allow at least two private timer cycles"
#endif /* System tick rate */

/* Low resolution clock state */
static XScuTimer __clock_timer;
static mr_uint64_t __clock_epoch;
static mr_uint64_t __clock_reported;

/* Global timer state */
static volatile mr_bool_t __clock_ready;

#if defined(MR_USE_CLOCK_HIRES)
/* High resolution clock state */
static mr_uint64_t __clock_hires_epoch;
static mr_uint64_t __clock_hires_offset;
#endif /* defined(MR_USE_CLOCK_HIRES) */

static mr_uint64_t clock_cycles(void) {
    XTime cycles;

    /* Read the global timer */
    XTime_GetTime(&cycles);
    return (mr_uint64_t)cycles;
}

static mr_uint64_t clock_scale(mr_uint64_t cycles, mr_uint32_t rate) {
    /* Scale cycles without overflowing intermediate products */
    return (cycles / CLOCK_HZ) * rate + ((cycles % CLOCK_HZ) * rate) / CLOCK_HZ;
}

void mr_zynq7000_platform_clock_init(void) {
    const UINTPTR addr = GLOBAL_TMR_BASEADDR + GTIMER_CONTROL_OFFSET;
    mr_uint32_t control;
    int mask;

    /* Lock */
    mask = mr_port_irq_disable();

    /* Check global timer prescaler */
    control = Xil_In32(addr);
    if ((control & GLOBAL_TIMER_PRESCALER_MASK) != 0U) {
        mr_port_assert(__FILE__, __LINE__, "Zynq-7000 global timer prescaler");
        return;
    }

    /* Enable the global timer without resetting the BSP counter */
    if ((control & GLOBAL_TIMER_ENABLE) == 0U) {
        Xil_Out32(addr, control | GLOBAL_TIMER_ENABLE);
        __asm__ volatile ("dsb sy" : : : "memory");
    }

#if defined(MR_USE_CLOCK_HIRES)
    /* Init high resolution clock */
    if (!__clock_ready) {
        __clock_hires_epoch = clock_cycles();
    }
#endif /* defined(MR_USE_CLOCK_HIRES) */

    /* Mark clock ready */
    __clock_ready = MR_TRUE;

    /* Unlock */
    mr_port_irq_enable(mask);
}

#if defined(MR_USE_CLOCK_HIRES)
void mr_port_clock_hires_tick_set(mr_uint64_t tick) {
    int mask;

    /* Lock */
    mask = mr_port_irq_disable();

    /* Set high resolution clock */
    if (__clock_ready) {
        __clock_hires_epoch = clock_cycles();
    }
    __clock_hires_offset = tick;

    /* Unlock */
    mr_port_irq_enable(mask);
}

mr_uint64_t mr_port_clock_hires_tick(void) {
    mr_uint64_t elapsed, tick;
    int mask;

    /* Lock */
    mask = mr_port_irq_disable();

    /* Check clock state */
    tick = __clock_hires_offset;
    if (__clock_ready) {
        /* Convert elapsed cycles */
        elapsed = clock_cycles() - __clock_hires_epoch;
        tick += clock_scale(elapsed, MR_CFG_HIRES_TICK_PER_SECOND);
    }

    /* Unlock */
    mr_port_irq_enable(mask);
    return tick;
}
#endif /* defined(MR_USE_CLOCK_HIRES) */

void mr_port_clock_busy_wait(mr_uint32_t us) {
    mr_uint64_t start, target;

    /* Check clock state */
    if ((us == 0U) || (!__clock_ready)) {
        return;
    }

    /* Calculate target cycles */
    target = ((mr_uint64_t)us * CLOCK_HZ + 999999U) / 1000000U;

    /* Wait for target cycles */
    start = clock_cycles();
    while ((clock_cycles() - start) < target) {
    }
}

static mr_irq_return_t clock_timer_irq(mr_uint32_t irq, void *owner) {
    mr_uint64_t total, elapsed;
    XScuTimer *timer = owner;
    mr_tick_t ticks;

    MR_IGNORE(irq);

    /* Check timer state */
    if (!XScuTimer_IsExpired(timer)) {
        return MR_IRQ_NONE;
    }

    /* Clear the timer interrupt */
    XScuTimer_ClearInterruptStatus(timer);

    /* Account for elapsed time even if IRQ masking coalesced timer events */
    total = clock_scale(clock_cycles() - __clock_epoch, MR_CFG_TICK_PER_SECOND);
    elapsed = total - __clock_reported;
    __clock_reported = total;

    /* Increase low resolution clock */
    while (elapsed != 0U) {
        /* Keep each advance within the tick ordering horizon */
        ticks = (elapsed > MR_TICK_MAX / 2U) ? MR_TICK_MAX / 2U
                                             : (mr_tick_t)elapsed;
        mr_clock_increase(ticks);
        elapsed -= ticks;
    }
    return MR_IRQ_HANDLED;
}

static void clock_start(void) {
    XScuTimer_Config *config;
    mr_uint64_t period;
    mr_uint32_t reload;
    mr_err_t ret;
    int mask;

    /* Init private timer */
    config = XScuTimer_LookupConfig(XPAR_XSCUTIMER_0_DEVICE_ID);
    if ((!config)
        || (XScuTimer_CfgInitialize(&__clock_timer, config, config->BaseAddr)
            != XST_SUCCESS)) {
        mr_port_assert(__FILE__, __LINE__, "Zynq-7000 timer initialization");
        return;
    }

    /* Configure private timer */
    XScuTimer_Stop(&__clock_timer);
    XScuTimer_DisableInterrupt(&__clock_timer);
    XScuTimer_ClearInterruptStatus(&__clock_timer);
    XScuTimer_SetPrescaler(&__clock_timer, 0U);
    XScuTimer_EnableAutoReload(&__clock_timer);

    /* Round up the wakeup period; elapsed ticks are measured independently */
    period = (mr_uint64_t)CLOCK_HZ + MR_CFG_TICK_PER_SECOND - 1U;
    period /= MR_CFG_TICK_PER_SECOND;
    reload = (mr_uint32_t)(period - 1U);
    XScuTimer_LoadTimer(&__clock_timer, reload);

    /* Register timer irq */
    __asm__ volatile ("dsb sy" : : : "memory");
    ret = mr_irq_request(XPAR_SCUTIMER_INTR, clock_timer_irq, &__clock_timer,
                         MR_IRQ_LEVEL_HIGH);
    if (ret != 0) {
        mr_port_assert(__FILE__, __LINE__, "Zynq-7000 timer IRQ registration");
        return;
    }

    /* Lock */
    mask = mr_port_irq_disable();

    /* Start low resolution clock */
    __clock_epoch = clock_cycles();
    __clock_reported = 0U;
    XScuTimer_EnableInterrupt(&__clock_timer);
    XScuTimer_Start(&__clock_timer);
    __asm__ volatile ("dsb sy" : : : "memory");

    /* Unlock */
    mr_port_irq_enable(mask);
}
MR_INIT_EXPORT(clock_start, "0.platform");
