/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_DRIVER_GPIO)
#include <mrX/drivers/gpio/mr_gpio.h>
#include <mrX/libc/mr_malloc.h>

static int gpio_configure_count;
static int gpio_configuration_count;
static int gpio_write_count;
static int gpio_event_attach_count;
static mr_uint8_t gpio_last_value;
static mr_uint32_t gpio_last_pin;
static mr_uint32_t gpio_last_port_mask;
static mr_uint32_t gpio_port_read_mask;
static mr_uint32_t gpio_events;
static mr_bool_t gpio_events_enabled;
static mr_gpio_config_t gpio_last_config;
static mr_err_t gpio_configure_ret;
static mr_err_t gpio_configuration_ret;
static mr_err_t gpio_write_ret;
static mr_err_t gpio_read_ret;
static mr_err_t gpio_port_write_ret;
static mr_err_t gpio_port_read_ret;
static mr_err_t gpio_event_attach_ret;

static void gpio_test_reset(void) {
    gpio_configure_count = 0;
    gpio_configuration_count = 0;
    gpio_write_count = 0;
    gpio_event_attach_count = 0;
    gpio_last_value = 0;
    gpio_last_pin = 0;
    gpio_last_port_mask = 0U;
    gpio_port_read_mask = 0xa5a5a5a5U;
    gpio_last_config = (mr_gpio_config_t){0};
    gpio_configure_ret = 0;
    gpio_configuration_ret = 0;
    gpio_write_ret = 0;
    gpio_read_ret = 0;
    gpio_port_write_ret = 0;
    gpio_port_read_ret = 0;
    gpio_event_attach_ret = 0;
}

static mr_err_t gpio_pin_configure(const mr_driver_t *drv, mr_uint32_t pin,
                                   const mr_gpio_config_t *config) {
    MR_IGNORE(drv);
    gpio_configure_count++;
    gpio_last_pin = pin;
    gpio_last_config = *config;
    return gpio_configure_ret;
}

static mr_err_t gpio_pin_configuration(const mr_driver_t *drv, mr_uint32_t pin,
                                       mr_gpio_config_t *config) {
    MR_IGNORE(drv);
    gpio_configuration_count++;
    gpio_last_pin = pin;
    if (gpio_configuration_ret == 0) {
        *config = gpio_last_config;
    }
    return gpio_configuration_ret;
}

static mr_err_t gpio_pin_write(const mr_driver_t *drv, mr_uint32_t pin,
                               mr_uint8_t value) {
    MR_IGNORE(drv);
    gpio_write_count++;
    gpio_last_pin = pin;
    gpio_last_value = value;
    return gpio_write_ret;
}

static mr_err_t gpio_pin_read(const mr_driver_t *drv, mr_uint32_t pin,
                              mr_uint8_t *value) {
    MR_IGNORE(drv);
    MR_IGNORE(pin);
    if (gpio_read_ret == 0) {
        *value = gpio_last_value;
    }
    return gpio_read_ret;
}

static mr_err_t gpio_port_write(const mr_driver_t *drv, mr_uint32_t mask) {
    MR_IGNORE(drv);
    gpio_last_port_mask = mask;
    return gpio_port_write_ret;
}

static mr_err_t gpio_port_read(const mr_driver_t *drv, mr_uint32_t *mask) {
    MR_IGNORE(drv);
    if (gpio_port_read_ret == 0) {
        *mask = gpio_port_read_mask;
    }
    return gpio_port_read_ret;
}

static mr_err_t gpio_event_attach(const mr_driver_t *drv, mr_uint32_t pin,
                                  mr_waiter_t *entry) {
    MR_IGNORE(drv);
    MR_IGNORE(entry);
    gpio_event_attach_count++;
    gpio_last_pin = pin;
    return gpio_event_attach_ret;
}

static mr_err_t gpio_event_control(const mr_driver_t *drv, mr_uint32_t pin,
                                   mr_uint32_t events, mr_bool_t enable) {
    MR_IGNORE(drv);
    gpio_last_pin = pin;
    gpio_events = events;
    gpio_events_enabled = enable;
    return 0;
}

static const mr_gpio_ops_t gpio_ops = {
    .pin_configure = gpio_pin_configure,
    .pin_configuration = gpio_pin_configuration,
    .pin_write = gpio_pin_write,
    .pin_read = gpio_pin_read,
    .port_write = gpio_port_write,
    .port_read = gpio_port_read,
};

static void gpio_waiter_entry(mr_waiter_t *waiter, void *param,
                              mr_wait_event_t event, const void *data) {
    MR_IGNORE(waiter);
    MR_IGNORE(param);
    MR_IGNORE(event);
    MR_IGNORE(data);
}

static mr_driver_t *gpio_create(mr_uint32_t exist, mr_uint32_t invert) {
    mr_gpio_data_t *data;

    data = mr_malloc(sizeof(*data));

    if (!data) {
        return MR_NULL;
    }
    data->exist_mask = exist;
    data->invert_mask = invert;
    return mr_gpio_create(data, MR_NULL, (mr_gpio_ops_t *)&gpio_ops);
}

MR_TEST(gpio, configure_paths) {
    mr_gpio_config_t config;
    mr_driver_t *drv;
    mr_err_t ret;

    /* Init test data */
    config = (mr_gpio_config_t){.mode = MR_GPIO_MODE_INPUT};

    /* Create GPIO */
    gpio_test_reset();
    drv = gpio_create((1U << 0) | (1U << 31), 1U << 0);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* Configure GPIO */
    ret = mr_gpio_configure(drv, 2, &config);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
    ret = mr_gpio_configure(drv, 32, &config);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(gpio_configure_count, 0);

    gpio_configure_ret = -MR_EIO;

    /* Configure GPIO */
    ret = mr_gpio_configure(drv, 0, &config);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(gpio_configure_count, 1);

    gpio_configure_ret = 0;
    config.mode = MR_GPIO_MODE_OUTPUT;
    config.level = MR_GPIO_LEVEL_HIGH;
    ret = mr_gpio_configure(drv, 0, &config);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(config.level, MR_GPIO_LEVEL_HIGH);
    MR_TEST_ASSERT_EQ_INT(gpio_last_config.level, MR_GPIO_LEVEL_LOW);
    MR_TEST_ASSERT_EQ_INT(gpio_write_count, 0);

    ret = mr_gpio_configure(drv, 31, &config);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(gpio_last_config.level, MR_GPIO_LEVEL_HIGH);
    MR_TEST_ASSERT_EQ_INT(gpio_write_count, 0);

    /* Delete GPIO driver */
    mr_gpio_del(drv);
}

MR_TEST(gpio, configuration_and_io) {
    mr_gpio_config_t saved;
    mr_driver_t *drv;
    mr_uint8_t value;
    mr_uint32_t mask;

    /* Create GPIO */
    gpio_test_reset();
    drv = gpio_create(0xffffffffU, 0x0000000fU);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* Get GPIO configuration */
    MR_TEST_ASSERT_EQ_INT(mr_gpio_configuration(drv, 3, &saved), 0);
    MR_TEST_ASSERT_EQ_INT(gpio_configuration_count, 1);
    gpio_configuration_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_gpio_configuration(drv, 3, &saved), -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_configuration(drv, 32, &saved), -MR_EINVAL);

    /* Delete GPIO */
    MR_TEST_ASSERT_EQ_INT(mr_gpio_input(drv, 3, MR_GPIO_PULL_UP), 0);
    MR_TEST_ASSERT_EQ_INT(gpio_last_config.pull, MR_GPIO_PULL_UP);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_output(drv, 3, MR_GPIO_OTYPE_OD, 1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_write(drv, 0, 1), sizeof(value));
    MR_TEST_ASSERT_EQ_INT(gpio_last_value, 0);
    value = 0;
    MR_TEST_ASSERT_EQ_INT(mr_gpio_read(drv, 0, &value), sizeof(value));
    MR_TEST_ASSERT_EQ_INT(value, 1);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_port_write(drv, 0xffffffffU), sizeof(mask));
    MR_TEST_ASSERT_EQ_INT(mr_gpio_port_read(drv, &mask), sizeof(mask));
    MR_TEST_ASSERT_EQ_UINT(mask, 0xa5a5a5aaU);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_toggle(drv, 3), 0);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_port_toggle(drv), 0);

    /* Delete GPIO driver */
    mr_gpio_del(drv);
}

MR_TEST(gpio, event_attach_and_reference) {
    mr_waiter_t waiter;
    mr_driver_t *drv;

    /* Create GPIO */
    gpio_test_reset();
    drv = gpio_create(1U, 0);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_waiter_init(&waiter, gpio_waiter_entry, MR_NULL, MR_WAIT_IN), 0);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_event_attach(drv, 1, &waiter), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_event_attach(drv, 0, &waiter), -MR_ENOSYS);
    mr_waiter_del(&waiter);
    mr_gpio_del(drv);
}

MR_TEST(gpio, io_error_and_supported_event) {
    mr_gpio_ops_t event_ops;
    mr_waiter_t waiter;
    mr_driver_t *drv;
    mr_uint8_t value;
    mr_uint32_t mask;
    int writes;

    /* Prepare test data */
    event_ops = gpio_ops;
    value = 0x5aU;
    mask = 0xdeadbeefU;

    /* Create GPIO */
    gpio_test_reset();
    drv = gpio_create(1U << 2, 0);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);
    gpio_write_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_gpio_write(drv, 2, 1), -MR_EIO);
    gpio_write_ret = 0;
    gpio_read_ret = -MR_EIO;

    /* Check GPIO read */
    MR_TEST_ASSERT_EQ_INT(mr_gpio_read(drv, 2, &value), -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(value, 0x5a);
    writes = gpio_write_count;
    MR_TEST_EXPECT_EQ_INT(mr_gpio_toggle(drv, 2), -MR_EIO);
    MR_TEST_EXPECT_EQ_INT(gpio_write_count, writes);
    gpio_read_ret = 0;
    gpio_port_write_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_gpio_port_write(drv, 0xffffffffU), -MR_EIO);
    gpio_port_write_ret = 0;
    gpio_port_read_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_gpio_port_read(drv, &mask), -MR_EIO);
    MR_TEST_ASSERT_EQ_UINT(mask, 0xdeadbeefU);
    gpio_port_read_ret = 0;
    MR_TEST_ASSERT_EQ_INT(mr_gpio_toggle(drv, 2), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_value, 0);
    MR_TEST_EXPECT_EQ_INT(gpio_write_count, writes + 1);
    gpio_port_write_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_gpio_port_toggle(drv), -MR_EIO);
    gpio_port_write_ret = 0;

    /* Init waiter */
    event_ops.event_attach = gpio_event_attach;
    drv->ops = (mr_ptr_t)&event_ops;
    MR_TEST_ASSERT_EQ_INT(
        mr_waiter_init(&waiter, gpio_waiter_entry, MR_NULL, MR_WAIT_IN), 0);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_event_attach(drv, 2, &waiter), 0);
    MR_TEST_ASSERT_EQ_INT(gpio_event_attach_count, 1);
    MR_TEST_ASSERT_EQ_UINT(gpio_last_pin, 2U);
    gpio_event_attach_ret = -MR_EIO;

    /* Attach GPIO event */
    MR_TEST_ASSERT_EQ_INT(mr_gpio_event_attach(drv, 2, &waiter), -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(gpio_event_attach_count, 2);
    MR_TEST_ASSERT_EQ_INT(mr_waiter_del(&waiter), 0);
    mr_gpio_del(drv);
}

MR_TEST(gpio, init_static_and_reference) {
    mr_gpio_data_t *data;
    mr_driver_t drv;

    /* Reset test state */
    gpio_test_reset();
    data = mr_malloc(sizeof(*data));
    MR_TEST_ASSERT_NE_PTR(data, MR_NULL);
    *data = (mr_gpio_data_t)MR_GPIO_DATA_INIT(0x3U, 1U << 0);

    /* A statically initialized driver shares the core lifecycle */
    MR_TEST_ASSERT_EQ_INT(
        mr_gpio_init(&drv, data, MR_NULL, (mr_gpio_ops_t *)&gpio_ops), 0);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(&drv), 0);
    MR_TEST_ASSERT_EQ_INT(mr_driver_is_ready(&drv), MR_TRUE);

    /* A held reference delays the release until the final put */
    MR_TEST_ASSERT_EQ_PTR(mr_gpio_get(&drv), &drv);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_del(&drv), 0);
    MR_TEST_ASSERT_EQ_INT(mr_driver_is_ready(&drv), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_put(&drv), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_driver_is_ready(&drv), MR_FALSE);

    /* A statically initialized driver does not own the data, the module
       release hook only runs for dynamically created drivers */
    mr_free(data);
}

MR_TEST(gpio, configuration_restores_inverted_level) {
    mr_gpio_config_t saved;
    mr_driver_t *drv;

    saved = (mr_gpio_config_t){0};

    /* Create GPIO */
    gpio_test_reset();
    drv = gpio_create((1U << 0) | (1U << 1), 1U << 0);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* The backend reports a raw high output level */
    gpio_last_config.mode = MR_GPIO_MODE_OUTPUT;
    gpio_last_config.level = MR_GPIO_LEVEL_HIGH;

    /* An inverted pin maps the raw high back to a logical low */
    MR_TEST_ASSERT_EQ_INT(mr_gpio_configuration(drv, 0, &saved), 0);
    MR_TEST_ASSERT_EQ_INT(saved.level, MR_GPIO_LEVEL_LOW);

    /* A non inverted pin keeps the raw level */
    MR_TEST_ASSERT_EQ_INT(mr_gpio_configuration(drv, 1, &saved), 0);
    MR_TEST_ASSERT_EQ_INT(saved.level, MR_GPIO_LEVEL_HIGH);

    /* Delete GPIO */
    mr_gpio_del(drv);
}

MR_TEST(gpio, hardtree_specification) {
    mr_gpio_data_t data;
    const mr_gpio_config_t config = {.mode = MR_GPIO_MODE_INPUT};
    mr_gpio_config_t saved;
    mr_ht_gpio_spec_t spec;
    mr_waiter_t waiter;
    mr_gpio_ops_t ops;
    mr_uint8_t value;
    mr_driver_t drv;

    /* Check hardtree specification */
    data = (mr_gpio_data_t)MR_GPIO_DATA_INIT(1U << 2, 1U << 2);
    saved = (mr_gpio_config_t){0};
    ops = gpio_ops;
    spec = (mr_ht_gpio_spec_t){.drv = &drv, .pin = 2U};
    value = 0U;

    /* Init waiter */
    gpio_test_reset();
    ops.event_attach = gpio_event_attach;
    ops.event_control = gpio_event_control;
    MR_TEST_ASSERT_EQ_INT(mr_gpio_init(&drv, &data, MR_NULL, &ops), 0);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(&drv), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_waiter_init(&waiter, gpio_waiter_entry, MR_NULL, MR_GPIO_WAIT_EXTI),
        0);

    /* Configure GPIO spec */
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_configure(&spec, &config), 0);
    MR_TEST_EXPECT_EQ_UINT(gpio_last_pin, 2U);
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_input(&spec, MR_GPIO_PULL_UP), 0);
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_configuration(&spec, &saved), 0);
    MR_TEST_EXPECT_EQ_UINT(saved.pull, MR_GPIO_PULL_UP);
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_output(&spec, MR_GPIO_OTYPE_OD, 0U), 0);
    MR_TEST_EXPECT_EQ_UINT(gpio_last_config.level, MR_GPIO_LEVEL_HIGH);
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_write(&spec, 1U), sizeof(value));
    MR_TEST_EXPECT_EQ_UINT(gpio_last_value, 0U);
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_read(&spec, &value), sizeof(value));
    MR_TEST_EXPECT_EQ_UINT(value, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_toggle(&spec), 0);
    MR_TEST_EXPECT_EQ_UINT(gpio_last_value, 1U);

    /* Attach GPIO event */
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_event_attach(&spec, &waiter), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_event_attach_count, 1);
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_event_enable(&spec, MR_GPIO_WAIT_EXTI), 0);
    MR_TEST_EXPECT_EQ_UINT(gpio_last_pin, 2U);
    MR_TEST_EXPECT_EQ_UINT(gpio_events, MR_GPIO_WAIT_EXTI);
    MR_TEST_EXPECT_EQ_INT(gpio_events_enabled, MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_event_disable(&spec, MR_GPIO_WAIT_EXTI),
                          0);
    MR_TEST_EXPECT_EQ_INT(gpio_events_enabled, MR_FALSE);
    spec.pin = 1U;
    MR_TEST_EXPECT_EQ_INT(mr_ht_gpio_event_enable(&spec, MR_GPIO_WAIT_EXTI),
                          -MR_EINVAL);
    MR_TEST_EXPECT_EQ_UINT(gpio_last_pin, 2U);
    MR_TEST_EXPECT_EQ_INT(gpio_events_enabled, MR_FALSE);

    /* Delete waiter */
    MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&waiter), 0);
    MR_TEST_EXPECT_EQ_INT(mr_gpio_del(&drv), 0);
}

MR_TEST(gpio, output_helper_invert_matrix) {
    mr_driver_t *drv;

    drv = MR_NULL;

    gpio_test_reset();

    /* Create GPIO */
    drv = gpio_create((1U << 0) | (1U << 1), 1U << 1);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* Helpers reject pins outside the exist mask */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_output(drv, 5, MR_GPIO_OTYPE_PP, 1),
                          -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(mr_gpio_input(drv, 5, MR_GPIO_PULL_UP), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(gpio_configure_count, 0);

    /* The output helper masks the value to a single bit */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_output(drv, 0, MR_GPIO_OTYPE_PP, 0xffU), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.mode, MR_GPIO_MODE_OUTPUT);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.level, 1);
    MR_TEST_EXPECT_EQ_UINT(gpio_last_pin, 0U);

    /* An inverted output pin configures the complement of the level */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_output(drv, 1, MR_GPIO_OTYPE_PP, 0xffU), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.level, 0);
    MR_TEST_EXPECT_EQ_INT(mr_gpio_output(drv, 1, MR_GPIO_OTYPE_PP, 0), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.level, 1);
    MR_TEST_EXPECT_EQ_INT(mr_gpio_output(drv, 0, MR_GPIO_OTYPE_PP, 0), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.level, 0);

    /* Delete GPIO */
    mr_gpio_del(drv);
}

MR_TEST(gpio, port_mask_exist_clamp) {
    mr_driver_t *drv;
    mr_uint32_t mask;

    /* Prepare test data */
    drv = MR_NULL;
    mask = 0;

    gpio_test_reset();

    /* Create GPIO */
    drv = gpio_create(0x3U, 0x2U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* The port write is inverted first and then clamped to existing pins */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_port_write(drv, 0xffffffffU),
                          (int)sizeof(mask));
    MR_TEST_EXPECT_EQ_UINT(gpio_last_port_mask, 0x1U);

    /* The port read is clamped and inverted in the same order */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_port_read(drv, &mask), (int)sizeof(mask));
    MR_TEST_EXPECT_EQ_UINT(mask, 0x3U);

    /* Exercise upper bits as well as the lowest pins. */
    mr_gpio_del(drv);
    drv = gpio_create(0xf0f0f0f0U, 0x0f0f0f0fU);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);
    MR_TEST_EXPECT_EQ_INT(mr_gpio_port_write(drv, 0x0000ffffU), sizeof(mask));
    MR_TEST_EXPECT_EQ_UINT(gpio_last_port_mask, 0x0000f0f0U);
    gpio_port_read_mask = 0x12345678U;
    MR_TEST_EXPECT_EQ_INT(mr_gpio_port_read(drv, &mask), sizeof(mask));
    MR_TEST_EXPECT_EQ_UINT(mask, 0x10305070U);

    /* Delete GPIO driver */
    mr_gpio_del(drv);
}

MR_TEST(gpio, d2_output_input_mode_transitions) {
    mr_driver_t *drv;

    drv = MR_NULL;

    gpio_test_reset();

    /* Create GPIO */
    drv = gpio_create(0xffffffffU, 0U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* Output puts the configured level into pin_configure */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_output(drv, 3, MR_GPIO_OTYPE_PP, 1), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_write_count, 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.level, 1);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.mode, MR_GPIO_MODE_OUTPUT);

    /* Switching to input writes nothing */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_input(drv, 3, MR_GPIO_PULL_DOWN), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_write_count, 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.mode, MR_GPIO_MODE_INPUT);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.pull, MR_GPIO_PULL_DOWN);

    /* Back to output reconfigures the requested level */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_output(drv, 3, MR_GPIO_OTYPE_OD, 0), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_write_count, 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.level, 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.otype, MR_GPIO_OTYPE_OD);

    /* An out of range pull value is masked to two bits */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_input(drv, 3, (mr_gpio_pull_t)0x83U), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_last_config.pull, 3);

    /* Delete GPIO */
    mr_gpio_del(drv);
}

MR_TEST(gpio, d2_event_attach_boundary_pin) {
    mr_gpio_ops_t event_ops;
    mr_waiter_t waiter;
    mr_driver_t *drv;
    mr_uint8_t value;

    /* Prepare test data */
    drv = MR_NULL;
    event_ops = gpio_ops;
    value = 0U;

    gpio_test_reset();

    /* Create GPIO */
    drv = gpio_create(1U << 31, 0U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* Prepare test data */
    event_ops.event_attach = gpio_event_attach;
    drv->ops = (mr_ptr_t)&event_ops;

    /* Write GPIO */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_write(drv, 31, 1), sizeof(value));
    MR_TEST_EXPECT_EQ_UINT(gpio_last_pin, 31U);
    MR_TEST_EXPECT_EQ_INT(mr_gpio_read(drv, 31, &value), sizeof(value));
    MR_TEST_EXPECT_EQ_INT(value, 1);

    /* The highest existing pin accepts an event attachment */
    MR_TEST_ASSERT_EQ_INT(
        mr_waiter_init(&waiter, gpio_waiter_entry, MR_NULL, MR_WAIT_IN), 0);
    MR_TEST_EXPECT_EQ_INT(mr_gpio_event_attach(drv, 31, &waiter), 0);
    MR_TEST_EXPECT_EQ_INT(gpio_event_attach_count, 1);
    MR_TEST_EXPECT_EQ_UINT(gpio_last_pin, 31U);

    /* A non existing pin is rejected before reaching the backend */
    MR_TEST_EXPECT_EQ_INT(mr_gpio_event_attach(drv, 0, &waiter), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(gpio_event_attach_count, 1);

    /* Delete waiter */
    mr_waiter_del(&waiter);
    mr_gpio_del(drv);
}
#endif
