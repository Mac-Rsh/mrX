/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#include <mrX/port/mr_port_irq.h>
#include <mrX/port/mr_port_assert.h>
#include <mrX/kernel/mr_irq.h>
#include "xil_exception.h"
#include "xparameters.h"
#include "xscugic.h"

#if !defined(MR_USE_IRQ)
#error "Zynq-7000 requires MR_USE_IRQ"
#endif /* !defined(MR_USE_IRQ) */
#if !defined(MR_CFG_IRQ_TABLE_SIZE)                                            \
    || (MR_CFG_IRQ_TABLE_SIZE < XSCUGIC_MAX_NUM_INTR_INPUTS)
#error "Zynq-7000 requires MR_CFG_IRQ_TABLE_SIZE >= XSCUGIC_MAX_NUM_INTR_INPUTS"
#endif /* IRQ table size */

/* CPSR IRQ mask definition */
#define CPSR_IRQ_MASK                   (1U << 7)

/* GIC interrupt definition */
#define GIC_SPECIAL_ID_FIRST            (1020U)
#define GIC_TRIGGER_LEVEL_HIGH          (0x01U)
#define GIC_TRIGGER_EDGE_RISING         (0x03U)

/* GIC state */
static XScuGic __gic;
static mr_irq_t __gic_irq;

int mr_port_irq_disable(void) {
    mr_uint32_t cpsr;

    /* Save and disable irq */
    __asm__ volatile ("mrs %0, cpsr\n\tcpsid i" : "=r"(cpsr) : : "memory");
    return (int)(cpsr & CPSR_IRQ_MASK);
}

void mr_port_irq_enable(int mask) {
    /* Restore irq state */
    if (((mr_uint32_t)mask & CPSR_IRQ_MASK) != 0U) {
        __asm__ volatile ("cpsid i" : : : "memory");
    } else {
        __asm__ volatile ("cpsie i" : : : "memory");
    }
}

static void gic_irq_priority_set(mr_uint32_t irq, mr_uint8_t priority,
                                 void *priv) {
    mr_uint8_t old_priority, trigger;
    XScuGic *gic = priv;

    /* Set irq priority */
    XScuGic_GetPriorityTriggerType(gic, irq, &old_priority, &trigger);
    XScuGic_SetPriorityTriggerType(gic, irq, priority, trigger);
}

static void gic_irq_type_set(mr_uint32_t irq, mr_uint8_t type, void *priv) {
    mr_uint8_t priority, old_trigger, trigger;
    XScuGic *gic = priv;

    /* Keep the fixed SGI/PPI trigger or the current trigger if unspecified */
    if ((irq < XSCUGIC_SPI_INT_ID_START) || (type == 0U)) {
        return;
    }

    /* Translate SPI trigger type */
    if (type == MR_IRQ_LEVEL_HIGH) {
        trigger = GIC_TRIGGER_LEVEL_HIGH;
    } else if (type == MR_IRQ_EDGE_RISING) {
        trigger = GIC_TRIGGER_EDGE_RISING;
    } else {
        /* The kernel type_set callback cannot return an error */
        mr_port_assert(__FILE__, __LINE__, "Unsupported GIC SPI trigger");
        return;
    }

    /* Set irq type */
    XScuGic_GetPriorityTriggerType(gic, irq, &priority, &old_trigger);
    XScuGic_SetPriorityTriggerType(gic, irq, priority, trigger);
}

static void gic_irq_enable(mr_uint32_t irq, void *priv) {
    XScuGic *gic = priv;

    /* Enable irq */
    XScuGic_Enable(gic, irq);
}

static void gic_irq_mask_noop(mr_uint32_t irq, void *priv) {
    /* Exception entry and return handle local irq masking */
    MR_IGNORE(irq);
    MR_IGNORE(priv);
}

static void gic_irq_disable(mr_uint32_t irq, void *priv) {
    XScuGic *gic = priv;

    /* Disable irq */
    XScuGic_Disable(gic, irq);
}

/* GIC IRQ operations */
static const mr_irq_ops_t __gic_irq_ops = {
    .priority_set = gic_irq_priority_set,
    .type_set = gic_irq_type_set,
    .enable = gic_irq_enable,
    .unmask = gic_irq_mask_noop,
    .disable = gic_irq_disable,
    .mask = gic_irq_mask_noop,
};

static void gic_irq_handler(void *param) {
    XScuGic *gic = param;
    mr_uint32_t ack, irq;

    /* Acknowledge irq */
    ack = XScuGic_CPUReadReg(gic, XSCUGIC_INT_ACK_OFFSET);
    irq = ack & XSCUGIC_ACK_INTID_MASK;
    if (irq >= GIC_SPECIAL_ID_FIRST) {
        return;
    }

    /* Handle irq */
    if (irq < XSCUGIC_MAX_NUM_INTR_INPUTS) {
        mr_irq_handle(irq);
    }

    /* Complete source writes before EOI; retain the SGI source CPU bits */
    __asm__ volatile ("dsb sy" : : : "memory");
    XScuGic_CPUWriteReg(gic, XSCUGIC_EOI_OFFSET, ack);
}

void mr_zynq7000_platform_irq_init(void) {
    XScuGic_Config *config;
    mr_err_t ret;
    int mask;

    /* Lock */
    mask = mr_port_irq_disable();

    /* Init GIC */
    config = XScuGic_LookupConfig(XPAR_SCUGIC_SINGLE_DEVICE_ID);
    if ((!config)
        || (XScuGic_CfgInitialize(&__gic, config, config->CpuBaseAddress)
            != XST_SUCCESS)) {
        mr_port_assert(__FILE__, __LINE__, "Zynq-7000 GIC initialization");
        return;
    }

    /* Register IRQ controller */
    ret = mr_irq_init(&__gic_irq, 0U, XSCUGIC_MAX_NUM_INTR_INPUTS - 1U,
                      &__gic_irq_ops, &__gic);
    if (ret != 0) {
        mr_port_assert(__FILE__, __LINE__, "Zynq-7000 IRQ controller init");
        return;
    }

    /* Register exception handler */
    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_IRQ_INT, gic_irq_handler,
                                 &__gic);
    __asm__ volatile ("dsb sy" : : : "memory");

    /* Unlock */
    mr_port_irq_enable(mask);
}
