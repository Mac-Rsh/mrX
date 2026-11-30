/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#if defined(MR_USE_DRIVER_GPIO)
#include <mrX/drivers/gpio/mr_gpio.h>
#include <mrX/port/mr_port_irq.h>
#include <mrX/kernel/mr_irq.h>

/* HardTree compatible */
#define MR_HT_COMPAT                    xlnx_zynq7000_gpio
#if MR_HT_HAS_DRIVER()
#include "xparameters.h"
#include "xparameters_ps.h"
#include "xgpiops_hw.h"

/* Driver GPIO operations */
static mr_err_t gpio_pin_configure(const mr_driver_t *drv, mr_uint32_t pin,
                                   const mr_gpio_config_t *config);
static mr_err_t gpio_pin_configuration(const mr_driver_t *drv, mr_uint32_t pin,
                                       mr_gpio_config_t *config);
static mr_err_t gpio_pin_write(const mr_driver_t *drv, mr_uint32_t pin,
                               mr_uint8_t value);
static mr_err_t gpio_pin_read(const mr_driver_t *drv, mr_uint32_t pin,
                              mr_uint8_t *value);
static mr_err_t gpio_port_write(const mr_driver_t *drv, mr_uint32_t value);
static mr_err_t gpio_port_read(const mr_driver_t *drv, mr_uint32_t *value);
static mr_err_t gpio_event_attach(const mr_driver_t *drv, mr_uint32_t pin,
                                  mr_waiter_t *entry);
static mr_err_t gpio_event_control(const mr_driver_t *drv, mr_uint32_t pin,
                                   mr_uint32_t events, mr_bool_t enable);
MR_UNUSED static const mr_gpio_ops_t __gpio_ops = {
    .pin_configure = gpio_pin_configure,
    .pin_configuration = gpio_pin_configuration,
    .pin_write = gpio_pin_write,
    .pin_read = gpio_pin_read,
    .port_write = gpio_port_write,
    .port_read = gpio_port_read,
    .event_attach = gpio_event_attach,
    .event_control = gpio_event_control,
};

/* GPIO bank definition */
#define GPIO_BASE                       XPAR_XGPIOPS_0_BASEADDR
#define GPIO_BANK_COUNT                 (4U)
#define GPIO_BANK_MASK(_bank)                                                  \
    (((mr_uint32_t)(_bank) >= GPIO_BANK_COUNT) ? 0U                            \
     : ((_bank) == 1U)                         ? 0x003fffffU                   \
                                               : 0xffffffffU)
#define GPIO_IRQ                        XPS_GPIO_INT_ID

/* GPIO private type */
typedef struct gpio_priv {
    mr_uint32_t bank;
    mr_uint32_t pins;
    mr_uint32_t irq_pins;
    mr_uint32_t enabled_pins;
    mr_waitable_t events[32];
} gpio_priv_t;

/* GPIO bank registry */
static mr_driver_t *__gpio_banks[GPIO_BANK_COUNT];
static mr_bool_t __gpio_irq_connected;

static mr_bool_t gpio_pin_exists(const gpio_priv_t *priv, mr_uint32_t pin) {
    return (priv->bank < GPIO_BANK_COUNT) && (pin < 32U)
        && ((priv->pins & (1U << pin)) != 0U);
}

static mr_uint32_t gpio_bank_reg(const gpio_priv_t *priv, mr_uint32_t reg) {
    /* Calculate bank register offset */
    return priv->bank * XGPIOPS_REG_MASK_OFFSET + reg;
}

static mr_uint32_t gpio_read_bank(mr_uint32_t bank, mr_bool_t output_latch) {
    mr_uint32_t offset, reg;

    /* DATA_RO is unreliable on the Zynq-7000 EMIO banks (2 and 3) */
    reg = XGPIOPS_DATA_RO_OFFSET;
    if (output_latch || (bank >= 2U)) {
        reg = XGPIOPS_DATA_OFFSET;
    }

    /* Read bank data register */
    offset = bank * XGPIOPS_DATA_BANK_OFFSET + reg;
    return XGpioPs_ReadReg(GPIO_BASE, offset);
}

static void gpio_irq_bit(gpio_priv_t *priv, mr_uint32_t reg, mr_uint32_t bit,
                         mr_bool_t set) {
    mr_uint32_t offset, value;

    /* Update IRQ register bit */
    offset = gpio_bank_reg(priv, reg);
    value = XGpioPs_ReadReg(GPIO_BASE, offset);
    if (set) {
        value |= bit;
    } else {
        value &= ~bit;
    }
    XGpioPs_WriteReg(GPIO_BASE, offset, value);
}

static void gpio_write_mask(mr_uint32_t bank, mr_uint32_t pins,
                            mr_uint32_t values) {
    mr_uint32_t offset, data_reg, shift, mask, reg, half;

    /* Mask/data registers use zero bits to select the pins to update */
    offset = bank * XGPIOPS_DATA_MASK_OFFSET;
    for (half = 0U; half < 2U; half++) {
        shift = half * 16U;
        mask = (pins >> shift) & 0xffffU;
        if (mask != 0U) {
            reg = ((0xffffU ^ mask) << 16U) | ((values >> shift) & mask);
            data_reg = XGPIOPS_DATA_LSW_OFFSET;
            if (half != 0U) {
                data_reg = XGPIOPS_DATA_MSW_OFFSET;
            }
            XGpioPs_WriteReg(GPIO_BASE, offset + data_reg, reg);
        }
    }
}

static void gpio_event_mask(gpio_priv_t *priv, mr_uint32_t bit) {
    mr_uint32_t dis_reg, sts_reg;

    /* Disable and clear pin interrupt */
    dis_reg = gpio_bank_reg(priv, XGPIOPS_INTDIS_OFFSET);
    sts_reg = gpio_bank_reg(priv, XGPIOPS_INTSTS_OFFSET);
    priv->enabled_pins &= ~bit;
    XGpioPs_WriteReg(GPIO_BASE, dis_reg, bit);
    XGpioPs_WriteReg(GPIO_BASE, sts_reg, bit);
}

static mr_irq_return_t gpio_irq(mr_uint32_t irq, void *owner) {
    mr_uint32_t bank, pin, pending, bit, sts_reg, type_reg, type;
    mr_gpio_event_data_t event;
    mr_bool_t ready, handled;
    gpio_priv_t *priv;
    mr_driver_t *drv;

    MR_IGNORE(owner);
    MR_IGNORE(irq);
    handled = MR_FALSE;

    /* Dispatch pending interrupts */
    for (bank = 0U; bank < GPIO_BANK_COUNT; bank++) {
        drv = __gpio_banks[bank];
        if (!drv) {
            continue;
        }
        priv = MR_DRIVER_PRIV(drv);
        type_reg = gpio_bank_reg(priv, XGPIOPS_INTTYPE_OFFSET);
        sts_reg = gpio_bank_reg(priv, XGPIOPS_INTSTS_OFFSET);
        pending = XGpioPs_ReadReg(GPIO_BASE, sts_reg) & priv->enabled_pins;
        for (pin = 0U; (pin < 32U) && pending; pin++) {
            bit = 1U << pin;
            if (!(pending & priv->enabled_pins & bit)) {
                continue;
            }
            handled = MR_TRUE;
            pending &= ~bit;

            /* Level events must be explicitly rearmed to avoid an IRQ storm */
            ready = mr_driver_is_ready(drv);
            type = XGpioPs_ReadReg(GPIO_BASE, type_reg);
            if ((!(type & bit)) || (!ready)) {
                gpio_event_mask(priv, bit);
            } else {
                XGpioPs_WriteReg(GPIO_BASE, sts_reg, bit);
            }
            __asm__ volatile ("dsb sy" : : : "memory");

            /* Raise EXTI event */
            if (ready) {
                event.pin = pin;
                mr_waitable_raise(&priv->events[pin], MR_GPIO_WAIT_EXTI,
                                  &event);
            }
        }
    }
    return handled ? MR_IRQ_HANDLED : MR_IRQ_NONE;
}

static mr_err_t gpio_irq_init(const mr_driver_t *drv) {
    const gpio_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t bank, offset;
    mr_err_t ret;

    /* Check bank ownership */
    if (priv->bank >= GPIO_BANK_COUNT) {
        return -MR_EINVAL;
    }
    if (__gpio_banks[priv->bank] && (__gpio_banks[priv->bank] != drv)) {
        return -MR_EBUSY;
    }

    /* Request shared irq */
    if (!__gpio_irq_connected) {
        ret = mr_irq_request(GPIO_IRQ, gpio_irq, __gpio_banks,
                             MR_IRQ_LEVEL_HIGH);
        if (ret != 0) {
            return ret;
        }

        /* Mask and clear banks */
        for (bank = 0U; bank < GPIO_BANK_COUNT; bank++) {
            offset = bank * XGPIOPS_REG_MASK_OFFSET;
            XGpioPs_WriteReg(GPIO_BASE, offset + XGPIOPS_INTDIS_OFFSET,
                             GPIO_BANK_MASK(bank));
            XGpioPs_WriteReg(GPIO_BASE, offset + XGPIOPS_INTSTS_OFFSET,
                             GPIO_BANK_MASK(bank));
        }
        __gpio_irq_connected = MR_TRUE;
    }

    /* Register bank driver */
    __gpio_banks[priv->bank] = (mr_driver_t *)drv;
    return 0;
}

static mr_err_t gpio_pin_configure(const mr_driver_t *drv, mr_uint32_t pin,
                                   const mr_gpio_config_t *config) {
    gpio_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t bank_offset, bit, dir, out;
    int mask;

    /* Check parameter */
    if (!gpio_pin_exists(priv, pin)) {
        return -MR_EINVAL;
    }

    /* MIO pin mux and pad settings belong to the BSP */
    if ((config->alt != MR_GPIO_ALT_DISABLE)
        || (config->pull != MR_GPIO_PULL_NONE)
        || (config->otype != MR_GPIO_OTYPE_PP)
        || (config->mode == MR_GPIO_MODE_ANALOG)) {
        return -MR_ENOSYS;
    }
    /* MIO 7 and 8 have no input path */
    if ((priv->bank == 0U) && ((pin == 7U) || (pin == 8U))
        && (config->mode != MR_GPIO_MODE_OUTPUT)) {
        return -MR_ENOSYS;
    }

    /* Get bank offset and pin bit */
    bank_offset = priv->bank * XGPIOPS_REG_MASK_OFFSET;
    bit = 1U << pin;

    /* Lock */
    mask = mr_port_irq_disable();

    /* Check bank ownership */
    if (__gpio_banks[priv->bank] && (__gpio_banks[priv->bank] != drv)) {

        /* Unlock */
        mr_port_irq_enable(mask);
        return -MR_EBUSY;
    }

    /* Mask and acknowledge before changing direction or trigger type */
    XGpioPs_WriteReg(GPIO_BASE, bank_offset + XGPIOPS_INTDIS_OFFSET, bit);
    XGpioPs_WriteReg(GPIO_BASE, bank_offset + XGPIOPS_INTSTS_OFFSET, bit);
    priv->enabled_pins &= ~bit;
    priv->irq_pins &= ~bit;

    /* Configure pin mode */
    dir = XGpioPs_ReadReg(GPIO_BASE, bank_offset + XGPIOPS_DIRM_OFFSET);
    out = XGpioPs_ReadReg(GPIO_BASE, bank_offset + XGPIOPS_OUTEN_OFFSET);
    if (config->mode == MR_GPIO_MODE_OUTPUT) {
        /* Preload output latch */
        gpio_write_mask(priv->bank, bit, config->level ? bit : 0U);
        XGpioPs_WriteReg(GPIO_BASE, bank_offset + XGPIOPS_DIRM_OFFSET,
                         dir | bit);
        XGpioPs_WriteReg(GPIO_BASE, bank_offset + XGPIOPS_OUTEN_OFFSET,
                         out | bit);
    } else {
        XGpioPs_WriteReg(GPIO_BASE, bank_offset + XGPIOPS_OUTEN_OFFSET,
                         out & ~bit);
        XGpioPs_WriteReg(GPIO_BASE, bank_offset + XGPIOPS_DIRM_OFFSET,
                         dir & ~bit);
        if (config->mode >= MR_GPIO_MODE_IRQ_RISING) {
            gpio_irq_bit(priv, XGPIOPS_INTTYPE_OFFSET, bit,
                         config->mode <= MR_GPIO_MODE_IRQ_EDGE);
            gpio_irq_bit(priv, XGPIOPS_INTPOL_OFFSET, bit,
                         (config->mode == MR_GPIO_MODE_IRQ_RISING)
                             || (config->mode == MR_GPIO_MODE_IRQ_HIGH));
            gpio_irq_bit(priv, XGPIOPS_INTANY_OFFSET, bit,
                         config->mode == MR_GPIO_MODE_IRQ_EDGE);
            priv->irq_pins |= bit;
        }
    }

    /* Unlock */
    mr_port_irq_enable(mask);
    return 0;
}

static mr_err_t gpio_pin_configuration(const mr_driver_t *drv, mr_uint32_t pin,
                                       mr_gpio_config_t *config) {
    mr_uint32_t bank_offset, bit, dir, out, level, mode, reg;
    const gpio_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_bool_t output, edge, high;

    /* Check parameter */
    if (!gpio_pin_exists(priv, pin)) {
        return -MR_EINVAL;
    }

    /* Get bank offset and pin bit */
    bank_offset = priv->bank * XGPIOPS_REG_MASK_OFFSET;
    bit = 1U << pin;

    /* Translate pin mode */
    dir = XGpioPs_ReadReg(GPIO_BASE, bank_offset + XGPIOPS_DIRM_OFFSET);
    out = XGpioPs_ReadReg(GPIO_BASE, bank_offset + XGPIOPS_OUTEN_OFFSET);
    output = ((dir & out & bit) != 0U);
    mode = output ? MR_GPIO_MODE_OUTPUT : MR_GPIO_MODE_INPUT;
    if (priv->irq_pins & bit) {
        reg = XGpioPs_ReadReg(GPIO_BASE, bank_offset + XGPIOPS_INTTYPE_OFFSET);
        edge = (reg & bit) != 0U;
        reg = XGpioPs_ReadReg(GPIO_BASE, bank_offset + XGPIOPS_INTPOL_OFFSET);
        high = (reg & bit) != 0U;
        reg = XGpioPs_ReadReg(GPIO_BASE, bank_offset + XGPIOPS_INTANY_OFFSET);
        if (!edge) {
            mode = high ? MR_GPIO_MODE_IRQ_HIGH : MR_GPIO_MODE_IRQ_LOW;
        } else if ((reg & bit) != 0U) {
            mode = MR_GPIO_MODE_IRQ_EDGE;
        } else {
            mode = high ? MR_GPIO_MODE_IRQ_RISING : MR_GPIO_MODE_IRQ_FALLING;
        }
    }
    level = gpio_read_bank(priv->bank, output);

    /* Update configuration */
    config->level = ((level & bit) != 0U);
    config->alt = MR_GPIO_ALT_DISABLE;
    config->otype = MR_GPIO_OTYPE_PP;
    config->pull = MR_GPIO_PULL_NONE;
    config->mode = mode;
    return 0;
}

static mr_err_t gpio_pin_write(const mr_driver_t *drv, mr_uint32_t pin,
                               mr_uint8_t value) {
    const gpio_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t bit;

    /* Check parameter */
    if (!gpio_pin_exists(priv, pin)) {
        return -MR_EINVAL;
    }

    /* Write pin data */
    bit = 1U << pin;
    gpio_write_mask(priv->bank, bit, value ? bit : 0U);
    return 0;
}

static mr_err_t gpio_pin_read(const mr_driver_t *drv, mr_uint32_t pin,
                              mr_uint8_t *value) {
    const gpio_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t data;

    /* Check parameter */
    if (!gpio_pin_exists(priv, pin)) {
        return -MR_EINVAL;
    }

    /* Read pin data */
    data = gpio_read_bank(priv->bank, MR_FALSE);
    *value = (mr_uint8_t)((data >> pin) & 1U);
    return 0;
}

static mr_err_t gpio_port_write(const mr_driver_t *drv, mr_uint32_t value) {
    const gpio_priv_t *priv = MR_DRIVER_PRIV(drv);

    /* Check GPIO resources */
    if (priv->bank >= GPIO_BANK_COUNT) {
        return -MR_EINVAL;
    }

    /* Write port data */
    gpio_write_mask(priv->bank, priv->pins, value);
    return 0;
}

static mr_err_t gpio_port_read(const mr_driver_t *drv, mr_uint32_t *value) {
    const gpio_priv_t *priv = MR_DRIVER_PRIV(drv);

    /* Check GPIO resources */
    if (priv->bank >= GPIO_BANK_COUNT) {
        return -MR_EINVAL;
    }

    /* Read port data */
    *value = gpio_read_bank(priv->bank, MR_FALSE);
    return 0;
}

static mr_err_t gpio_event_attach(const mr_driver_t *drv, mr_uint32_t pin,
                                  mr_waiter_t *entry) {
    gpio_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_waitable_t *waitable;
    mr_err_t ret;

    /* Check parameter */
    if (!gpio_pin_exists(priv, pin)) {
        return -MR_EINVAL;
    }

    /* Init waitable and attach waiter */
    waitable = &priv->events[pin];
    if (!MR_OBJECT_IS_INITED((mr_object_t *)waitable)) {
        ret = mr_waitable_init(waitable);
        if (ret != 0) {
            return ret;
        }
    }
    return mr_waiter_wait(entry, waitable);
}

static mr_err_t gpio_event_control(const mr_driver_t *drv, mr_uint32_t pin,
                                   mr_uint32_t events, mr_bool_t enable) {
    gpio_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t bit, sts_reg, en_reg;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    if ((!gpio_pin_exists(priv, pin)) || (events != MR_GPIO_WAIT_EXTI)) {
        return -MR_EINVAL;
    }

    /* Lock */
    mask = mr_port_irq_disable();

    /* Check IRQ state */
    bit = 1U << pin;
    if (enable
        && ((!MR_OBJECT_IS_INITED((mr_object_t *)&priv->events[pin]))
            || (!(priv->irq_pins & bit)))) {
        ret = -MR_EPERM;
        goto _exit;
    }

    /* Control EXTI interrupt */
    if (enable) {
        ret = gpio_irq_init(drv);
        if (ret != 0) {
            goto _exit;
        }
        sts_reg = gpio_bank_reg(priv, XGPIOPS_INTSTS_OFFSET);
        en_reg = gpio_bank_reg(priv, XGPIOPS_INTEN_OFFSET);
        priv->enabled_pins |= bit;
        XGpioPs_WriteReg(GPIO_BASE, sts_reg, bit);
        XGpioPs_WriteReg(GPIO_BASE, en_reg, bit);
    } else {
        ret = 0;
        if (priv->enabled_pins & bit) {
            gpio_event_mask(priv, bit);
        }
    }
    __asm__ volatile ("dsb sy" : : : "memory");
_exit:
    /* Unlock */
    mr_port_irq_enable(mask);
    return ret;
}

/* Instance install */
#define GPIO_PINS(_id)                                                         \
    (MR_HT_DRIVER_PROP_OR(_id, exist_mask, 0xffffffffU)                        \
     & GPIO_BANK_MASK(MR_HT_DRIVER_PROP(_id, xlnx_bank)))
#define ZYNQ_GPIO_INSTALL(_id, _ops)                                           \
    static gpio_priv_t MR_CAT(__gpio_priv_, _id) = {                           \
        .bank = MR_HT_DRIVER_PROP(_id, xlnx_bank),                             \
        .pins = GPIO_PINS(_id),                                                \
    };                                                                         \
    static mr_gpio_data_t MR_CAT(__gpio_data_, _id) = MR_GPIO_DATA_INIT(       \
        GPIO_PINS(_id), MR_HT_DRIVER_PROP_OR(_id, invert_mask, 0U));           \
    MR_HT_DRIVER_INSTALL(_id, MR_DRIVER_CLAZZES_STATIK(gpio),                  \
                         MR_DRIVER_TYPE_GPIO, &MR_CAT(__gpio_data_, _id),      \
                         &MR_CAT(__gpio_priv_, _id), _ops)
MR_HT_DRIVER_FOREACH(ZYNQ_GPIO_INSTALL, &__gpio_ops);
#endif /* MR_HT_HAS_DRIVER() */
#endif /* defined(MR_USE_DRIVER_GPIO) */
