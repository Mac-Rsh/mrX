/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __MR_DRIVER_GPIO_H__
#define __MR_DRIVER_GPIO_H__

#include <mrX/mr_config.h>
#if defined(MR_USE_DRIVER_GPIO)
#include <mrX/drivers/mr_driver.h>
#endif /* defined(MR_USE_DRIVER_GPIO) */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup Drivers-GPIO
 * @{
 */

#if defined(MR_USE_DRIVER_GPIO)
/* GPIO wait event definition */
#define MR_GPIO_WAIT_EXTI               (1U << 0)

/* GPIO mode definition */
typedef enum mr_gpio_mode {
    MR_GPIO_MODE_ANALOG,
    MR_GPIO_MODE_INPUT,
    MR_GPIO_MODE_OUTPUT,
    MR_GPIO_MODE_IRQ_RISING,
    MR_GPIO_MODE_IRQ_FALLING,
    MR_GPIO_MODE_IRQ_EDGE,
    MR_GPIO_MODE_IRQ_HIGH,
    MR_GPIO_MODE_IRQ_LOW,
} mr_gpio_mode_t;

/* GPIO alternate definition */
typedef enum mr_gpio_alt {
    MR_GPIO_ALT_DISABLE,
    MR_GPIO_ALT_ENABLE,
} mr_gpio_alt_t;

/* GPIO pull definition */
typedef enum mr_gpio_pull {
    MR_GPIO_PULL_NONE,
    MR_GPIO_PULL_UP,
    MR_GPIO_PULL_DOWN,
} mr_gpio_pull_t;

/* GPIO output type definition */
typedef enum mr_gpio_otype {
    MR_GPIO_OTYPE_PP,
    MR_GPIO_OTYPE_OD,
} mr_gpio_otype_t;

/* GPIO level definition */
typedef enum mr_gpio_level {
    MR_GPIO_LEVEL_LOW,
    MR_GPIO_LEVEL_HIGH,
} mr_gpio_level_t;

/* GPIO configuration type */
typedef struct mr_gpio_config {
    mr_uint8_t mode: 3;
    mr_uint8_t alt: 1;
    mr_uint8_t pull: 2;
    mr_uint8_t otype: 1;
    mr_uint8_t level: 1;
} mr_gpio_config_t;

/* GPIO event data type */
typedef struct mr_gpio_event_data {
    mr_uint32_t pin;
} mr_gpio_event_data_t;

/* GPIO data type */
MR_DRIVER_CLAZZES_EXPORT(gpio);
typedef struct mr_gpio_data {
    mr_uint32_t exist_mask;
    mr_uint32_t invert_mask;
} mr_gpio_data_t;

/* GPIO operations type */
typedef struct mr_gpio_ops {
    mr_err_t (*pin_configure)(const mr_driver_t *drv, mr_uint32_t pin,
                              const mr_gpio_config_t *config);
    mr_err_t (*pin_configuration)(const mr_driver_t *drv, mr_uint32_t pin,
                                  mr_gpio_config_t *config);
    mr_err_t (*pin_write)(const mr_driver_t *drv, mr_uint32_t pin,
                          mr_uint8_t value);
    mr_err_t (*pin_read)(const mr_driver_t *drv, mr_uint32_t pin,
                         mr_uint8_t *value);
    mr_err_t (*port_write)(const mr_driver_t *drv, mr_uint32_t mask);
    mr_err_t (*port_read)(const mr_driver_t *drv, mr_uint32_t *mask);
    mr_err_t (*event_attach)(const mr_driver_t *drv, mr_uint32_t pin,
                             mr_waiter_t *entry);
    mr_err_t (*event_control)(const mr_driver_t *drv, mr_uint32_t pin,
                              mr_uint32_t events, mr_bool_t enable);
} mr_gpio_ops_t;

/**
 * @brief This macro function initializes a GPIO data.
 *
 * @param _exist_mask The GPIO exist mask.
 * @param _invert_mask The GPIO invert mask.
 */
#define MR_GPIO_DATA_INIT(_exist_mask, _invert_mask)                           \
    {                                                                          \
        .exist_mask = (_exist_mask),                                           \
        .invert_mask = (_invert_mask),                                         \
    }

/**
 * @brief This macro function defines a GPIO driver.
 *
 * @param _name The GPIO driver name.
 * @param _data The GPIO driver data.
 * @param _priv The GPIO private data.
 * @param _ops The GPIO operations.
 */
#define MR_GPIO_DEFINE(_name, _data, _priv, _ops)                              \
    MR_DRIVER_DEFINE(_name, MR_DRIVER_CLAZZES_STATIK(gpio),                    \
                     MR_DRIVER_TYPE_GPIO, _data, _priv, _ops)

/**
 * @brief This macro function installs a GPIO driver.
 *
 * @param _name The GPIO driver name.
 * @param _data The GPIO driver data.
 * @param _priv The GPIO private data.
 * @param _ops The GPIO operations.
 * @param _level The init level.
 */
#define MR_GPIO_INSTALL(_name, _data, _priv, _ops, _level)                     \
    MR_DRIVER_INSTALL(_name, MR_DRIVER_CLAZZES_STATIK(gpio),                   \
                      MR_DRIVER_TYPE_GPIO, _data, _priv, _ops, _level)

/**
 * @brief This function initializes a GPIO driver.
 *
 * @param drv The GPIO driver.
 * @param data The GPIO driver data.
 * @param priv The GPIO private data.
 * @param ops The GPIO operations.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_gpio_init(mr_driver_t *drv, mr_gpio_data_t *data,
                                void *priv, mr_gpio_ops_t *ops) {
    const mr_driver_clazz_t *dclazz = MR_DRIVER_CLAZZES_STATIK(gpio);

    /* Check parameter */
    MR_ASSERT(drv != MR_NULL);
    MR_ASSERT(data != MR_NULL);
    MR_ASSERT(ops != MR_NULL);

    /* Init GPIO driver */
    return mr_driver_init(drv, dclazz, MR_DRIVER_TYPE_GPIO, data, priv, ops);
}

/**
 * @brief This function creates a GPIO driver.
 *
 * @param data The GPIO driver data.
 * @param priv The GPIO private data.
 * @param ops The GPIO operations.
 * @return The GPIO driver on success, MR_NULL on failure.
 */
MR_INLINE mr_driver_t *mr_gpio_create(mr_gpio_data_t *data, void *priv,
                                      mr_gpio_ops_t *ops) {
    const mr_driver_clazz_t *dclazz = MR_DRIVER_CLAZZES_DYNAMIC(gpio);

    /* Check parameter */
    MR_ASSERT(data != MR_NULL);
    MR_ASSERT(ops != MR_NULL);

    /* Create GPIO driver */
    return mr_driver_create(dclazz, MR_DRIVER_TYPE_GPIO, data, priv, ops);
}

/**
 * @brief This function deletes a GPIO driver.
 *
 * @param drv The GPIO driver.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_gpio_del(mr_driver_t *drv) {
    /* Check parameter */
    MR_DRIVER_ASSERT_TYPE(drv, MR_DRIVER_TYPE_GPIO);

    /* Delete driver */
    return mr_driver_del(drv);
}

/**
 * @brief This function configures a GPIO pin.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @param config The GPIO pin configuration.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_gpio_configure(mr_driver_t *drv, mr_uint32_t pin,
                           const mr_gpio_config_t *config);

/**
 * @brief This function gets a GPIO pin configuration.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @param config The GPIO pin configuration.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_gpio_configuration(mr_driver_t *drv, mr_uint32_t pin,
                               mr_gpio_config_t *config);

/**
 * @brief This function writes a GPIO pin value.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @param value The GPIO pin value.
 * @return The number of bytes written on success, a negative error code on
 * failure.
 */
MR_INLINE mr_ssize_t mr_gpio_write(mr_driver_t *drv, mr_uint32_t pin,
                                   mr_uint8_t value) {
    const mr_gpio_ops_t *gp_ops;
    mr_gpio_data_t *gp_data;
    mr_err_t ret;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_GPIO);
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(pin < 32U);

    /* Get GPIO operations and data */
    gp_ops = (const mr_gpio_ops_t *)MR_DRIVER_OPS(drv);
    gp_data = (mr_gpio_data_t *)MR_DRIVER_DATA(drv);
    MR_ASSERT(gp_ops->pin_write != MR_NULL);

    /* Write pin value */
    value = (!!value) ^ (!!(gp_data->invert_mask & (1U << pin)));
    ret = gp_ops->pin_write(drv, pin, value);
    if (ret != 0) {
        return (mr_ssize_t)ret;
    }
    return sizeof(value);
}

/**
 * @brief This function reads a GPIO pin value.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @param value The GPIO pin value.
 * @return The number of bytes read on success, a negative error code on
 * failure.
 */
MR_INLINE mr_ssize_t mr_gpio_read(mr_driver_t *drv, mr_uint32_t pin,
                                  mr_uint8_t *value) {
    const mr_gpio_ops_t *gp_ops;
    mr_gpio_data_t *gp_data;
    mr_err_t ret;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_GPIO);
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(value != MR_NULL);
    MR_ASSERT(pin < 32U);

    /* Get GPIO operations and data */
    gp_ops = (const mr_gpio_ops_t *)MR_DRIVER_OPS(drv);
    gp_data = (mr_gpio_data_t *)MR_DRIVER_DATA(drv);
    MR_ASSERT(gp_ops->pin_read != MR_NULL);

    /* Read pin value */
    ret = gp_ops->pin_read(drv, pin, value);
    if (ret != 0) {
        return (mr_ssize_t)ret;
    }
    *value = (!!(*value)) ^ (!!(gp_data->invert_mask & (1U << pin)));
    return sizeof(*value);
}

/**
 * @brief This function writes a GPIO port value mask.
 *
 * @param drv The GPIO driver.
 * @param mask The GPIO port value mask.
 * @return The number of bytes written on success, a negative error code on
 * failure.
 */
MR_INLINE mr_ssize_t mr_gpio_port_write(mr_driver_t *drv, mr_uint32_t mask) {
    const mr_gpio_ops_t *gp_ops;
    mr_gpio_data_t *gp_data;
    mr_err_t ret;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_GPIO);
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get GPIO operations and data */
    gp_ops = (const mr_gpio_ops_t *)MR_DRIVER_OPS(drv);
    gp_data = (mr_gpio_data_t *)MR_DRIVER_DATA(drv);
    MR_ASSERT(gp_ops->port_write != MR_NULL);

    /* Write port value mask */
    mask = mask ^ gp_data->invert_mask;
    mask = mask & gp_data->exist_mask;
    ret = gp_ops->port_write(drv, mask);
    if (ret != 0) {
        return (mr_ssize_t)ret;
    }
    return sizeof(mask);
}

/**
 * @brief This function gets a GPIO port value.
 *
 * @param drv The GPIO driver.
 * @param mask The GPIO port value mask.
 * @return The number of bytes read on success, a negative error code on
 * failure.
 */
MR_INLINE mr_ssize_t mr_gpio_port_read(mr_driver_t *drv, mr_uint32_t *mask) {
    const mr_gpio_ops_t *gp_ops;
    mr_gpio_data_t *gp_data;
    mr_err_t ret;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_GPIO);
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(mask != MR_NULL);

    /* Get GPIO operations and data */
    gp_ops = (const mr_gpio_ops_t *)MR_DRIVER_OPS(drv);
    gp_data = (mr_gpio_data_t *)MR_DRIVER_DATA(drv);
    MR_ASSERT(gp_ops->port_read != MR_NULL);

    /* Read port value mask */
    ret = gp_ops->port_read(drv, mask);
    if (ret != 0) {
        return (mr_ssize_t)ret;
    }
    *mask = *mask ^ gp_data->invert_mask;
    *mask = *mask & gp_data->exist_mask;
    return sizeof(*mask);
}

/**
 * @brief This function attaches a GPIO pin event.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @param entry The GPIO event entry.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_gpio_event_attach(mr_driver_t *drv, mr_uint32_t pin,
                                        mr_waiter_t *entry) {
    const mr_gpio_ops_t *gp_ops;
    mr_gpio_data_t *gp_data;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_GPIO);
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(entry != MR_NULL);

    /* Get GPIO operations and data */
    gp_ops = (const mr_gpio_ops_t *)MR_DRIVER_OPS(drv);
    gp_data = (mr_gpio_data_t *)MR_DRIVER_DATA(drv);

    /* Check whether pin is existed */
    if ((pin >= 32U) || (!(gp_data->exist_mask & (1U << pin)))) {
        return -MR_EINVAL;
    }

    /* Check whether event attach is supported */
    if (!gp_ops->event_attach) {
        return -MR_ENOSYS;
    }

    /* Attach GPIO pin event */
    return gp_ops->event_attach(drv, pin, entry);
}

/**
 * @brief This function enables GPIO pin events.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @param events The GPIO event mask.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_gpio_event_enable(mr_driver_t *drv, mr_uint32_t pin,
                                        mr_uint32_t events) {
    const mr_gpio_ops_t *gp_ops;
    mr_gpio_data_t *gp_data;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_GPIO);
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get GPIO operations and data */
    gp_ops = (const mr_gpio_ops_t *)MR_DRIVER_OPS(drv);
    gp_data = (mr_gpio_data_t *)MR_DRIVER_DATA(drv);

    /* Check whether pin is existed */
    if ((pin >= 32U) || (!(gp_data->exist_mask & (1U << pin)))) {
        return -MR_EINVAL;
    }

    /* Check whether event control is supported */
    if (!gp_ops->event_control) {
        return -MR_ENOSYS;
    }

    /* Enable GPIO pin events */
    return gp_ops->event_control(drv, pin, events, MR_TRUE);
}

/**
 * @brief This function disables GPIO pin events.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @param events The GPIO event mask.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_gpio_event_disable(mr_driver_t *drv, mr_uint32_t pin,
                                         mr_uint32_t events) {
    const mr_gpio_ops_t *gp_ops;
    mr_gpio_data_t *gp_data;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_GPIO);
    MR_ASSERT(MR_DRIVER_DATA(drv) != MR_NULL);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get GPIO operations and data */
    gp_ops = (const mr_gpio_ops_t *)MR_DRIVER_OPS(drv);
    gp_data = (mr_gpio_data_t *)MR_DRIVER_DATA(drv);

    /* Check whether pin is existed */
    if ((pin >= 32U) || (!(gp_data->exist_mask & (1U << pin)))) {
        return -MR_EINVAL;
    }

    /* Check whether event control is supported */
    if (!gp_ops->event_control) {
        return -MR_ENOSYS;
    }

    /* Disable GPIO pin events */
    return gp_ops->event_control(drv, pin, events, MR_FALSE);
}

/**
 * @brief This function configures a GPIO pin as input.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @param pull The GPIO pull-up/pull-down.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_gpio_input(mr_driver_t *drv, mr_uint32_t pin,
                                 mr_gpio_pull_t pull) {
    mr_gpio_config_t config;

    /* Configure GPIO pin as input */
    config.pull = (mr_uint8_t)pull & 0x3U;
    config.mode = MR_GPIO_MODE_INPUT;
    config.alt = MR_FALSE;

    /* Configure GPIO pin */
    return mr_gpio_configure(drv, pin, &config);
}

/**
 * @brief This function configures a GPIO pin as output.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @param otype The GPIO output type.
 * @param value The GPIO output value.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_gpio_output(mr_driver_t *drv, mr_uint32_t pin,
                                  mr_gpio_otype_t otype, mr_uint8_t value) {
    mr_gpio_config_t config;

    /* Configure GPIO pin as output */
    config.otype = (mr_uint8_t)otype & 0x1U;
    config.mode = MR_GPIO_MODE_OUTPUT;
    config.pull = MR_GPIO_PULL_NONE;
    config.level = value & 0x1U;
    config.alt = MR_FALSE;

    /* Configure GPIO pin */
    return mr_gpio_configure(drv, pin, &config);
}

/**
 * @brief This function toggles a GPIO pin.
 *
 * @param drv The GPIO driver.
 * @param pin The GPIO pin.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_gpio_toggle(mr_driver_t *drv, mr_uint32_t pin) {
    const mr_gpio_ops_t *gp_ops;
    mr_uint8_t value;
    mr_err_t ret;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_GPIO);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);
    MR_ASSERT(pin < 32U);

    /* Get GPIO operations */
    gp_ops = (const mr_gpio_ops_t *)MR_DRIVER_OPS(drv);

    /* Read pin value */
    ret = gp_ops->pin_read(drv, pin, &value);
    if (ret != 0) {
        return ret;
    }

    /* Toggle pin value */
    value = (!!value) ^ 0x1U;
    ret = gp_ops->pin_write(drv, pin, value);
    if (ret != 0) {
        return ret;
    }
    return 0;
}

/**
 * @brief This function toggles a GPIO port.
 *
 * @param drv The GPIO driver.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_gpio_port_toggle(mr_driver_t *drv) {
    const mr_gpio_ops_t *gp_ops;
    mr_uint32_t mask;
    mr_err_t ret;

    /* Check parameter */
    MR_DRIVER_ASSERT(drv, MR_DRIVER_TYPE_GPIO);
    MR_ASSERT(MR_DRIVER_OPS(drv) != MR_NULL);

    /* Get GPIO operations */
    gp_ops = (const mr_gpio_ops_t *)MR_DRIVER_OPS(drv);

    /* Get port value */
    ret = gp_ops->port_read(drv, &mask);
    if (ret != 0) {
        return ret;
    }

    /* Toggle port value */
    mask = mask ^ 0xffffffffU;
    ret = gp_ops->port_write(drv, mask);
    if (ret != 0) {
        return ret;
    }
    return 0;
}

/**
 * @brief This function gets a GPIO driver.
 *
 * @param drv The GPIO driver.
 * @return The GPIO driver on success, MR_NULL on failure.
 */
MR_INLINE mr_driver_t *mr_gpio_get(mr_driver_t *drv) {
    /* Get driver reference */
    return mr_driver_get(drv);
}

/**
 * @brief This function puts a GPIO driver.
 *
 * @param drv The GPIO driver.
 * @return MR_TRUE on end of life cycle, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_gpio_put(mr_driver_t *drv) {
    /* Put driver reference */
    return mr_driver_put(drv);
}

/* ================================ HardTree ================================ */

/**
 * @brief This macro function installs a GPIO instance through hardtree.
 *
 * @param _id The instance id.
 * @param _priv The GPIO private data.
 * @param _ops The GPIO operations.
 */
#define MR_HT_GPIO_INSTALL(_id, _priv, _ops)                                   \
    static mr_gpio_data_t MR_CAT(__mr_gpio_data_, MR_HT_DRIVER_NAME(_id))      \
        = MR_GPIO_DATA_INIT(                                                   \
            MR_HT_DRIVER_PROP_OR(_id, exist_mask, 0xffffffffU),                \
            MR_HT_DRIVER_PROP_OR(_id, invert_mask, 0x00000000U));              \
    MR_HT_DRIVER_INSTALL(_id, MR_DRIVER_CLAZZES_STATIK(gpio),                  \
                         MR_DRIVER_TYPE_GPIO,                                  \
                         &MR_CAT(__mr_gpio_data_, MR_HT_DRIVER_NAME(_id)),     \
                         _priv, _ops)

/* GPIO hardtree specification type */
typedef struct mr_ht_gpio_spec {
    mr_driver_t *drv;
    mr_uint8_t pin;
} mr_ht_gpio_spec_t;

/**
 * @brief This function configures a GPIO specification.
 *
 * @param spec The GPIO specification.
 * @param config The GPIO pin configuration.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_ht_gpio_configure(mr_ht_gpio_spec_t *spec,
                                        const mr_gpio_config_t *config) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Configure GPIO pin */
    return mr_gpio_configure(spec->drv, spec->pin, config);
}

/**
 * @brief This function gets a GPIO specification configuration.
 *
 * @param spec The GPIO specification.
 * @param config The GPIO pin configuration.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_ht_gpio_configuration(mr_ht_gpio_spec_t *spec,
                                            mr_gpio_config_t *config) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Get GPIO pin configuration */
    return mr_gpio_configuration(spec->drv, spec->pin, config);
}

/**
 * @brief This function configures a GPIO specification as input.
 *
 * @param spec The GPIO specification.
 * @param pull The GPIO pull.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_ht_gpio_input(mr_ht_gpio_spec_t *spec,
                                    mr_gpio_pull_t pull) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Configure GPIO pin as input */
    return mr_gpio_input(spec->drv, spec->pin, pull);
}

/**
 * @brief This function configures a GPIO specification as output.
 *
 * @param spec The GPIO specification.
 * @param otype The GPIO output type.
 * @param value The GPIO value.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_ht_gpio_output(mr_ht_gpio_spec_t *spec,
                                     mr_gpio_otype_t otype, mr_uint8_t value) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Configure GPIO pin as output */
    return mr_gpio_output(spec->drv, spec->pin, otype, value);
}

/**
 * @brief This function writes a GPIO specification.
 *
 * @param spec The GPIO specification.
 * @param value The GPIO value.
 * @return The number of bytes written on success, a negative error code on
 * failure.
 */
MR_INLINE mr_ssize_t mr_ht_gpio_write(mr_ht_gpio_spec_t *spec,
                                      mr_uint8_t value) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Write GPIO pin */
    return mr_gpio_write(spec->drv, spec->pin, value);
}

/**
 * @brief This function reads a GPIO specification.
 *
 * @param spec The GPIO specification.
 * @param value The GPIO value.
 * @return The number of bytes read on success, a negative error code on
 * failure.
 */
MR_INLINE mr_ssize_t mr_ht_gpio_read(mr_ht_gpio_spec_t *spec,
                                     mr_uint8_t *value) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Read GPIO pin */
    return mr_gpio_read(spec->drv, spec->pin, value);
}

/**
 * @brief This function toggles a GPIO specification.
 *
 * @param spec The GPIO specification.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_ht_gpio_toggle(mr_ht_gpio_spec_t *spec) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Toggle GPIO pin */
    return mr_gpio_toggle(spec->drv, spec->pin);
}

/**
 * @brief This function attaches a GPIO specification event.
 *
 * @param spec The GPIO specification.
 * @param entry The GPIO event entry.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_ht_gpio_event_attach(mr_ht_gpio_spec_t *spec,
                                           mr_waiter_t *entry) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Attach GPIO pin event */
    return mr_gpio_event_attach(spec->drv, spec->pin, entry);
}

/**
 * @brief This function enables a GPIO specification event.
 *
 * @param spec The GPIO specification.
 * @param mask The GPIO event mask.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_ht_gpio_event_enable(mr_ht_gpio_spec_t *spec,
                                           mr_uint32_t mask) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Enable GPIO pin event */
    return mr_gpio_event_enable(spec->drv, spec->pin, mask);
}

/**
 * @brief This function disables a GPIO specification event.
 *
 * @param spec The GPIO specification.
 * @param mask The GPIO event mask.
 * @return 0 on success, a negative error code on failure.
 */
MR_INLINE mr_err_t mr_ht_gpio_event_disable(mr_ht_gpio_spec_t *spec,
                                            mr_uint32_t mask) {
    /* Check parameter */
    MR_ASSERT(spec != MR_NULL);

    /* Disable GPIO pin event */
    return mr_gpio_event_disable(spec->drv, spec->pin, mask);
}

/**
 * @brief This macro function creates a GPIO specification structure from
 * hardtree properties.
 *
 * @param _node The node.
 * @param _prop The property name.
 * @return The initialized mr_ht_gpio_spec_t structure.
 *
 * @note Property cells: [phandle, pin].
 */
#define MR_HT_NODE_GPIO_SPEC(_node, _prop)                                     \
    __MR_HT_NODE_GPIO_SPEC_IMPL(0, _node, _prop)
#define __MR_HT_NODE_GPIO_SPEC_IMPL(_elem, _node, _prop)                       \
    {                                                                          \
        .drv = MR_HT_DRIVER_FIND(MR_HT_NODE_PROP_ELEM(_node, _prop, _elem, 0)),\
        .pin = (mr_uint8_t)MR_HT_NODE_PROP_ELEM(_node, _prop, _elem, 1),       \
    }

/**
 * @brief This macro function creates a GPIO specification structure from
 * hardtree properties or returns a default initializer if the property does
 * not exist.
 *
 * @param _node The node.
 * @param _prop The property name.
 * @param ... The default initializer, e.g. `{0}`.
 * @return The initialized mr_ht_gpio_spec_t structure or default initializer.
 */
#define MR_HT_NODE_GPIO_SPEC_OR(_node, _prop, ...)                             \
    MR_MACRO_IF(MR_HT_NODE_HAS_PROP(_node, _prop),                             \
                (MR_HT_NODE_GPIO_SPEC(_node, _prop)), (__VA_ARGS__))

/**
 * @brief This macro function iterates over all GPIO specification elements in a
 * property array and creates corresponding structures.
 *
 * @param _node The node.
 * @param _prop The property name.
 *
 * @note Property cells: [phandle, pin].
 */
#define MR_HT_NODE_GPIO_SPEC_FOREACH(_node, _prop)                             \
    MR_HT_NODE_PROP_ELEM_FOREACH(_node, _prop, __MR_HT_NODE_GPIO_SPEC_IMPL)

/**
 * @brief This macro function creates a GPIO specification structure from
 * hardtree driver properties.
 *
 * @param _id The driver instance id.
 * @param _prop The property name.
 * @return The initialized mr_ht_gpio_spec_t structure.
 *
 * @note Property cells: [phandle, pin].
 */
#define MR_HT_GPIO_SPEC(_id, _prop)                                            \
    MR_HT_NODE_GPIO_SPEC(MR_HT_DRIVER(_id), _prop)

/**
 * @brief This macro function creates a GPIO specification structure from
 * hardtree driver properties or returns a default initializer if the property
 * does not exist.
 *
 * @param _id The driver instance id.
 * @param _prop The property name.
 * @param ... The default initializer, e.g. `{0}`.
 * @return The initialized mr_ht_gpio_spec_t structure or default initializer.
 */
#define MR_HT_GPIO_SPEC_OR(_id, _prop, ...)                                    \
    MR_HT_NODE_GPIO_SPEC_OR(MR_HT_DRIVER(_id), _prop, __VA_ARGS__)

/**
 * @brief This macro function iterates over all GPIO specification elements in a
 * hardtree driver property array and creates corresponding structures.
 *
 * @param _id The driver instance id.
 * @param _prop The property name.
 *
 * @note Property cells: [phandle, pin].
 */
#define MR_HT_GPIO_SPEC_FOREACH(_id, _prop)                                    \
    MR_HT_NODE_GPIO_SPEC_FOREACH(MR_HT_DRIVER(_id), _prop)
#endif /* defined(MR_USE_DRIVER_GPIO) */

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_DRIVER_GPIO_H__ */
