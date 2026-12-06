/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_DRIVER_ADC)
#include <mrX/drivers/adc/mr_adc.h>
#include <mrX/libc/mr_malloc.h>

static int adc_configure_count;
static int adc_configuration_count;
static int adc_read_count;
static int adc_stream_start_count;
static int adc_stream_stop_count;
static mr_uint32_t adc_last_channel;
static mr_uint32_t adc_events;
static mr_bool_t adc_events_enabled;
static mr_adc_config_t adc_last_config;
static mr_adc_seq_t adc_last_seq;
#if defined(MR_USE_DRIVER_ADC_STREAM)
static mr_adc_stream_config_t adc_last_stream_config;
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */
static mr_bool_t adc_busy;
static mr_size_t adc_offset;
static mr_err_t adc_configure_ret;
static mr_err_t adc_configuration_ret;
static mr_err_t adc_read_ret;
static mr_err_t adc_stream_start_ret;
static mr_err_t adc_stream_stop_ret;
static mr_err_t adc_stream_busy_ret;
static mr_err_t adc_stream_offset_ret;

static void adc_test_reset(void) {
    adc_configure_count = 0;
    adc_configuration_count = 0;
    adc_read_count = 0;
    adc_stream_start_count = 0;
    adc_stream_stop_count = 0;
    adc_last_channel = 0;
    adc_last_config = (mr_adc_config_t){0};
    adc_last_seq = (mr_adc_seq_t){0};
#if defined(MR_USE_DRIVER_ADC_STREAM)
    adc_last_stream_config = (mr_adc_stream_config_t){0};
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */
    adc_busy = MR_FALSE;
    adc_offset = 0;
    adc_configure_ret = 0;
    adc_configuration_ret = 0;
    adc_read_ret = 0;
    adc_stream_start_ret = 0;
    adc_stream_stop_ret = 0;
    adc_stream_busy_ret = 0;
    adc_stream_offset_ret = 0;
}

static mr_err_t adc_channel_configure(const mr_driver_t *drv,
                                      mr_uint32_t channel,
                                      const mr_adc_config_t *config) {
    MR_IGNORE(drv);
    adc_configure_count++;
    adc_last_channel = channel;
    adc_last_config = *config;
    return adc_configure_ret;
}

static mr_err_t adc_channel_configuration(const mr_driver_t *drv,
                                          mr_uint32_t channel,
                                          mr_adc_config_t *config) {
    MR_IGNORE(drv);
    adc_configuration_count++;
    adc_last_channel = channel;
    if (adc_configuration_ret == 0) {
        *config = adc_last_config;
    }
    return adc_configuration_ret;
}

static mr_ssize_t adc_read(const mr_driver_t *drv, mr_adc_seq_t *seq) {
    MR_IGNORE(drv);
    adc_read_count++;
    adc_last_seq = *seq;
    return adc_read_ret;
}

#if defined(MR_USE_DRIVER_ADC_STREAM)
static mr_err_t adc_stream_start(const mr_driver_t *drv, mr_adc_seq_t *seq,
                                 const mr_adc_stream_config_t *config) {
    MR_IGNORE(drv);
    adc_stream_start_count++;
    adc_last_seq = *seq;
    adc_last_stream_config = *config;
    return adc_stream_start_ret;
}

static mr_err_t adc_stream_stop(const mr_driver_t *drv) {
    MR_IGNORE(drv);
    adc_stream_stop_count++;
    return adc_stream_stop_ret;
}

static mr_err_t adc_stream_is_busy(const mr_driver_t *drv, mr_bool_t *busy) {
    MR_IGNORE(drv);
    *busy = adc_busy;
    return adc_stream_busy_ret;
}

static mr_err_t adc_stream_get_offset(const mr_driver_t *drv,
                                      mr_size_t *offset) {
    MR_IGNORE(drv);
    *offset = adc_offset;
    return adc_stream_offset_ret;
}
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */

static mr_err_t adc_event_control(const mr_driver_t *drv, mr_uint32_t events,
                                  mr_bool_t enable) {
    MR_IGNORE(drv);
    adc_events = events;
    adc_events_enabled = enable;
    return 0;
}

static const mr_adc_ops_t adc_ops = {
    .channel_configure = adc_channel_configure,
    .channel_configuration = adc_channel_configuration,
    .read = adc_read,
#if defined(MR_USE_DRIVER_ADC_STREAM)
    .stream_start = adc_stream_start,
    .stream_stop = adc_stream_stop,
    .stream_is_busy = adc_stream_is_busy,
    .stream_offset = adc_stream_get_offset,
#endif
    .event_control = adc_event_control,
};

static void adc_waiter_entry(mr_waiter_t *waiter, void *param,
                             mr_wait_event_t event, const void *data) {
    int *count;

    count = (int *)param;

    MR_IGNORE(waiter);
    MR_IGNORE(event);
    MR_IGNORE(data);
    (*count)++;
}

static mr_driver_t *adc_create(mr_uint32_t exist_mask) {
    mr_adc_data_t *data;

    data = mr_malloc(sizeof(*data));

    if (data == MR_NULL) {
        return MR_NULL;
    }
    data->ref_internal = 1200;
    data->exist_mask = exist_mask;
    return mr_adc_create(data, MR_NULL, (mr_adc_ops_t *)&adc_ops);
}

MR_TEST(adc, lifecycle_and_reference) {
    mr_driver_t *drv;

    /* Create ADC */
    adc_test_reset();
    drv = adc_create(0xffffffffU);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);
    MR_TEST_ASSERT_EQ_INT(mr_driver_is_ready(drv), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_adc_ref_internal(drv), 1200);
    MR_TEST_ASSERT_EQ_INT(mr_adc_del(drv), 0);
}

MR_TEST(adc, channel_configuration_paths) {
    mr_adc_config_t config;
    mr_adc_config_t saved;
    mr_driver_t *drv;

    /* Init test data */
    config = (mr_adc_config_t){
        .diff = MR_ADC_DIFF_DIFF,
        .ref = MR_ADC_REF_EXTERNAL_1,
        .gain = MR_ADC_GAIN_16,
    };
    saved = (mr_adc_config_t){0};

    /* Create ADC */
    adc_test_reset();
    drv = adc_create((1U << 0) | (1U << 31));
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* Configure ADC */
    MR_TEST_ASSERT_EQ_INT(mr_adc_configure(drv, 1, &config), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_adc_configure(drv, 32, &config), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(adc_configure_count, 0);
    adc_configure_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_adc_configure(drv, 0, &config), -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(adc_last_channel, 0);
    adc_configure_ret = 0;

    /* Check channel configuration */
    MR_TEST_ASSERT_EQ_INT(mr_adc_configure(drv, 31, &config), 0);
    MR_TEST_ASSERT_EQ_INT(adc_last_channel, 31);
    MR_TEST_ASSERT_EQ_INT(adc_last_config.gain, MR_ADC_GAIN_16);

    /* Get ADC configuration */
    MR_TEST_ASSERT_EQ_INT(mr_adc_configuration(drv, 31, &saved), 0);
    MR_TEST_ASSERT_EQ_INT(adc_configuration_count, 1);
    MR_TEST_ASSERT_EQ_INT(saved.ref, MR_ADC_REF_EXTERNAL_1);
    adc_configuration_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_adc_configuration(drv, 31, &saved), -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(mr_adc_configuration(drv, 30, &saved), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_adc_del(drv), 0);
}

MR_TEST(adc, read_and_conversion) {
    mr_driver_t *drv;
    mr_uint16_t samples[2] = {100, 200};
    mr_adc_seq_t seq;

    /* Init test data */
    seq = (mr_adc_seq_t){
        .channels = 3,
        .resolution = 12,
        .oversample = 2,
        .buf = samples,
        .size = sizeof(samples),
    };

    /* Create ADC */
    adc_test_reset();
    drv = adc_create(3U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);
    adc_read_ret = sizeof(samples);
    MR_TEST_ASSERT_EQ_INT(mr_adc_read(drv, &seq), sizeof(samples));
    MR_TEST_ASSERT_EQ_INT(adc_read_count, 1);
    MR_TEST_ASSERT_EQ_UINT(adc_last_seq.channels, 3U);
    MR_TEST_ASSERT_EQ_INT(adc_last_seq.resolution, 12);
    adc_read_ret = -MR_EIO;

    /* Check ADC read */
    MR_TEST_ASSERT_EQ_INT(mr_adc_read(drv, &seq), -MR_EIO);

    /* Check ADC voltage conversion */
    MR_TEST_ASSERT_EQ_INT(mr_adc_raw2millivolt(3300, MR_ADC_GAIN_1, 12, 2048),
                          1650);
    MR_TEST_ASSERT_EQ_INT(mr_adc_raw2millivolt(3300, MR_ADC_GAIN_2, 12, 2048),
                          825);
    MR_TEST_ASSERT_EQ_INT(mr_adc_raw2microvolt(3300, MR_ADC_GAIN_1_2, 12, 1),
                          1611);
    MR_TEST_ASSERT_EQ_INT(
        mr_adc_raw2volt(3300, MR_ADC_GAIN_1, 12, 4095) > 3.29f, MR_TRUE);

    /* Delete ADC driver */
    mr_adc_del(drv);
}

#if defined(MR_USE_DRIVER_ADC_STREAM)
MR_TEST(adc, stream_paths) {
    mr_driver_t *drv;
    mr_bool_t busy;
    mr_uint16_t buffer[4] = {0};
    mr_adc_stream_config_t config;
    mr_adc_seq_t seq;
    mr_size_t offset;

    /* Init test data */
    seq = (mr_adc_seq_t){
        .channels = 1,
        .resolution = 16,
        .buf = buffer,
        .size = sizeof(buffer),
    };
    config = (mr_adc_stream_config_t){
        .source = MR_ADC_STREAM_SOURCE_EXTERNAL,
        .circular = MR_TRUE,
    };

    /* Create ADC */
    adc_test_reset();
    drv = adc_create(1U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);
    adc_busy = MR_TRUE;
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_is_busy(drv, &busy), 0);
    MR_TEST_ASSERT_EQ_INT(busy, MR_TRUE);
    adc_busy = MR_FALSE;
    adc_stream_busy_ret = -MR_EIO;

    /* Check stream busy state */
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_is_busy(drv, &busy), -MR_EIO);
    adc_stream_busy_ret = 0;
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_start(drv, &seq, &config), 0);
    MR_TEST_ASSERT_EQ_INT(adc_stream_start_count, 1);
    MR_TEST_ASSERT_EQ_INT(adc_last_stream_config.source,
                          MR_ADC_STREAM_SOURCE_EXTERNAL);
    MR_TEST_ASSERT_EQ_INT(adc_last_stream_config.circular, MR_TRUE);
    adc_offset = sizeof(buffer) / 2;

    /* Check stream offset */
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_offset(drv, &offset), 0);
    MR_TEST_ASSERT_EQ_INT(offset, sizeof(buffer) / 2);
    adc_stream_offset_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_offset(drv, &offset), -MR_EIO);
    adc_stream_stop_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_stop(drv), -MR_EIO);
    adc_stream_stop_ret = 0;
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_stop(drv), 0);
    MR_TEST_ASSERT_EQ_INT(adc_stream_stop_count, 2);

    /* Delete ADC driver */
    mr_adc_del(drv);
}

MR_TEST(adc, stream_optional_operations) {
    mr_adc_ops_t empty_ops;
    mr_driver_t *drv;
    mr_bool_t busy;
    mr_uint16_t buffer[2] = {0};
    mr_adc_stream_config_t config;
    mr_adc_seq_t seq;
    mr_size_t offset;

    /* Prepare test data */
    empty_ops = adc_ops;
    seq = (mr_adc_seq_t){
        .channels = 1,
        .resolution = 8,
        .buf = buffer,
        .size = sizeof(buffer),
    };
    config = (mr_adc_stream_config_t){
        .source = MR_ADC_STREAM_SOURCE_SOFTWARE,
        .circular = MR_FALSE,
    };
    offset = 99;

    /* Create ADC */
    adc_test_reset();
    empty_ops.stream_stop = MR_NULL;
    empty_ops.stream_is_busy = MR_NULL;
    empty_ops.stream_offset = MR_NULL;
    drv = adc_create(1U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);
    drv->ops = (mr_ptr_t)&empty_ops;

    /* Stop ADC stream */
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_stop(drv), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_is_busy(drv, &busy), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_offset(drv, &offset), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_UINT(offset, 99U);

    /* Delete ADC */
    drv->ops = (mr_ptr_t)&adc_ops;
    adc_stream_start_ret = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(mr_adc_stream_start(drv, &seq, &config), -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(adc_stream_start_count, 1);
    mr_adc_del(drv);
}

#endif

MR_TEST(adc, hardtree_specification) {
    mr_ht_adc_spec_t spec;
    mr_uint8_t value;
    mr_adc_seq_t seq;

#if defined(MR_USE_DRIVER_ADC_STREAM)
    const mr_adc_stream_config_t config = {0};
    mr_size_t offset;
    mr_bool_t busy;
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */

    /* Init test specification */
    spec = (mr_ht_adc_spec_t){
        .channel = 3U,
        .resolution = 8U,
        .config = {.gain = MR_ADC_GAIN_1},
    };
    value = 0;
    seq = (mr_adc_seq_t){.size = sizeof(value), .buf = &value};
#if defined(MR_USE_DRIVER_ADC_STREAM)
    /* Prepare test data */
    offset = 0U;
    busy = MR_FALSE;
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */

    adc_test_reset();
    spec.drv = adc_create(1U << 3);
    MR_TEST_ASSERT_NE_PTR(spec.drv, MR_NULL);

    /* Setup driver */
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(spec.drv), 0);

    /* Init ADC sequence */
    MR_TEST_EXPECT_EQ_INT(mr_ht_adc_configure(&spec), 0);
    MR_TEST_EXPECT_EQ_UINT(adc_last_channel, 3U);
    MR_TEST_EXPECT_EQ_UINT(adc_last_config.gain, MR_ADC_GAIN_1);
    mr_ht_adc_seq_init(&spec, &seq);
    MR_TEST_EXPECT_EQ_UINT(seq.channels, 1U << 3);
    MR_TEST_EXPECT_EQ_UINT(seq.resolution, 8U);
    MR_TEST_EXPECT_EQ_PTR(seq.buf, &value);
    adc_read_ret = sizeof(value);
    MR_TEST_EXPECT_EQ_INT(mr_ht_adc_read(&spec, &seq), sizeof(value));
    MR_TEST_EXPECT_EQ_UINT(adc_last_seq.channels, 1U << 3);
    MR_TEST_EXPECT_EQ_INT(mr_ht_adc_raw2millivolt(&spec, 128), 600);
    spec.ref_voltage = 2000;
    MR_TEST_EXPECT_EQ_INT(mr_ht_adc_raw2microvolt(&spec, 128), 1000000);
    MR_TEST_EXPECT_EQ_FLOAT(mr_ht_adc_raw2volt(&spec, 128), 1.0f);

    /* Enable ADC event */
    MR_TEST_EXPECT_EQ_INT(
        mr_ht_adc_event_enable(&spec, MR_ADC_WAIT_STREAM_HALF), 0);
    MR_TEST_EXPECT_EQ_UINT(adc_events, MR_ADC_WAIT_STREAM_HALF);
    MR_TEST_EXPECT_EQ_INT(adc_events_enabled, MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(
        mr_ht_adc_event_disable(&spec, MR_ADC_WAIT_STREAM_FULL), 0);
    MR_TEST_EXPECT_EQ_UINT(adc_events, MR_ADC_WAIT_STREAM_FULL);
    MR_TEST_EXPECT_EQ_INT(adc_events_enabled, MR_FALSE);

#if defined(MR_USE_DRIVER_ADC_STREAM)
    /* Start ADC stream */
    MR_TEST_EXPECT_EQ_INT(mr_ht_adc_stream_start(&spec, &seq, &config), 0);
    MR_TEST_EXPECT_EQ_INT(adc_stream_start_count, 1);
    adc_busy = MR_TRUE;
    adc_offset = 1U;
    MR_TEST_EXPECT_EQ_INT(mr_ht_adc_stream_is_busy(&spec, &busy), 0);
    MR_TEST_EXPECT_EQ_INT(busy, MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_ht_adc_stream_offset(&spec, &offset), 0);
    MR_TEST_EXPECT_EQ_UINT(offset, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_ht_adc_stream_stop(&spec), 0);
    MR_TEST_EXPECT_EQ_INT(adc_stream_stop_count, 1);
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */

    MR_TEST_EXPECT_EQ_INT(mr_adc_del(spec.drv), 0);
}

MR_TEST(adc, init_static_and_reference) {
    mr_adc_data_t *data;
    mr_driver_t drv;

    /* Reset test state */
    adc_test_reset();
    data = mr_malloc(sizeof(*data));
    MR_TEST_ASSERT_NE_PTR(data, MR_NULL);
    *data = (mr_adc_data_t)MR_ADC_DATA_INIT(2500, 1U);

    /* A statically initialized driver shares the core lifecycle */
    MR_TEST_ASSERT_EQ_INT(
        mr_adc_init(&drv, data, MR_NULL, (mr_adc_ops_t *)&adc_ops), 0);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(&drv), 0);
    MR_TEST_ASSERT_EQ_INT(mr_driver_is_ready(&drv), MR_TRUE);
    MR_TEST_ASSERT_EQ_UINT(mr_adc_ref_internal(&drv), 2500U);

    /* A held reference delays the release until the final put */
    MR_TEST_ASSERT_EQ_PTR(mr_adc_get(&drv), &drv);
    MR_TEST_ASSERT_EQ_INT(mr_adc_del(&drv), 0);
    MR_TEST_ASSERT_EQ_INT(mr_driver_is_ready(&drv), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_adc_put(&drv), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_driver_is_ready(&drv), MR_FALSE);

    /* A statically initialized driver does not own the data, the module
       release hook only runs for dynamically created drivers */
    mr_free(data);
}

MR_TEST(adc, read_zero_size_and_exist_free) {
    mr_adc_config_t config;
    mr_driver_t *drv;
    mr_adc_seq_t seq;

    /* Prepare test data */
    drv = MR_NULL;
    config = (mr_adc_config_t){0};
    seq = (mr_adc_seq_t){
        .channels = 1,
        .resolution = 32,
        .buf = MR_NULL,
        .size = 0,
    };

    adc_test_reset();

    /* A driver without any existing channel still reads and configures */
    drv = adc_create(0U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* Configure on an empty mask is rejected for any channel */
    MR_TEST_EXPECT_EQ_INT(mr_adc_configure(drv, 0, &config), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(adc_configure_count, 0);

    /* Current behavior: the read path does not check the exist mask and
     * passes the sequence through, a zero size buffer is legal */
    adc_read_ret = 0;
    MR_TEST_EXPECT_EQ_INT(mr_adc_read(drv, &seq), 0);
    MR_TEST_EXPECT_EQ_INT(adc_read_count, 1);
    MR_TEST_EXPECT_EQ_UINT(adc_last_seq.size, 0U);
    MR_TEST_EXPECT_EQ_PTR(adc_last_seq.buf, MR_NULL);

    /* Delete ADC */
    mr_adc_del(drv);
}

MR_TEST(adc, event_edge_latch_and_rewait) {
    mr_waiter_t level_waiter;
    mr_waiter_t edge_waiter;
    mr_waiter_t full_waiter;
    mr_driver_t *drv;
    int level_count;
    int full_count;
    int edge_count;

    /* Prepare test data */
    drv = MR_NULL;
    full_count = 0;
    level_count = 0;
    edge_count = 0;

    adc_test_reset();

    /* Create ADC */
    drv = adc_create(1U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* Raising without any waiter is not an error */
    MR_TEST_EXPECT_EQ_INT(mr_adc_event_raise(drv, MR_ADC_WAIT_STREAM_HALF), 0);
    MR_TEST_EXPECT_EQ_INT(level_count, 0);

    /* Init waiter */
    MR_TEST_ASSERT_EQ_INT(mr_waiter_init(&level_waiter, adc_waiter_entry,
                                         &level_count, MR_ADC_WAIT_STREAM_HALF),
                          0);
    MR_TEST_ASSERT_EQ_INT(
        mr_waiter_init(&edge_waiter, adc_waiter_entry, &edge_count,
                       MR_ADC_WAIT_STREAM_HALF | MR_WAIT_EDGE),
        0);

    MR_TEST_ASSERT_EQ_INT(mr_waiter_init(&full_waiter, adc_waiter_entry,
                                         &full_count, MR_ADC_WAIT_STREAM_FULL),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_adc_event_attach(drv, &full_waiter), 0);

    /* Attaching the same waiter twice must be rejected */
    MR_TEST_EXPECT_EQ_INT(mr_adc_event_attach(drv, &level_waiter), 0);
    MR_TEST_EXPECT_EQ_INT(mr_adc_event_attach(drv, &level_waiter), -MR_EBUSY);
    MR_TEST_EXPECT_EQ_INT(mr_adc_event_attach(drv, &edge_waiter), 0);

    /* Level waiter fires on every raise, edge waiter only on new events */
    MR_TEST_EXPECT_EQ_INT(mr_adc_event_raise(drv, MR_ADC_WAIT_STREAM_HALF), 0);
    MR_TEST_EXPECT_EQ_INT(level_count, 1);
    MR_TEST_EXPECT_EQ_INT(edge_count, 1);
    MR_TEST_EXPECT_EQ_INT(mr_adc_event_raise(drv, MR_ADC_WAIT_STREAM_HALF), 0);
    MR_TEST_EXPECT_EQ_INT(level_count, 2);
    MR_TEST_EXPECT_EQ_INT(edge_count, 1);

    /* Check event edge latch and rewait */
    MR_TEST_EXPECT_EQ_INT(full_count, 0);

    /* An unrelated event triggers neither waiter */
    MR_TEST_EXPECT_EQ_INT(mr_adc_event_raise(drv, MR_ADC_WAIT_STREAM_FULL), 0);
    MR_TEST_EXPECT_EQ_INT(level_count, 2);
    MR_TEST_EXPECT_EQ_INT(edge_count, 1);

    /* Raise ADC event */
    MR_TEST_EXPECT_EQ_INT(full_count, 1);
    MR_TEST_EXPECT_EQ_INT(
        mr_adc_event_raise(drv,
                           MR_ADC_WAIT_STREAM_HALF | MR_ADC_WAIT_STREAM_FULL),
        0);
    MR_TEST_EXPECT_EQ_INT(full_count, 2);

    /* Delete waiter */
    mr_waiter_del(&full_waiter);
    mr_waiter_del(&level_waiter);
    mr_waiter_del(&edge_waiter);
    mr_adc_del(drv);
}

MR_TEST(adc, d2_read_exact_and_oversize_buffer) {
    mr_driver_t *drv;
    mr_uint16_t small[1] = {0};
    mr_uint16_t large[8] = {0};
    mr_adc_seq_t oversize;
    mr_adc_seq_t exact;

    /* Prepare test data */
    drv = MR_NULL;
    exact = (mr_adc_seq_t){
        .channels = 1,
        .resolution = 16,
        .buf = small,
        .size = sizeof(small),
    };
    oversize = (mr_adc_seq_t){
        .channels = 1,
        .resolution = 16,
        .buf = large,
        .size = sizeof(large),
    };

    adc_test_reset();

    /* Create ADC */
    drv = adc_create(1U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* The core dispatches the buffer size untouched, exact or oversize */
    adc_read_ret = (mr_ssize_t)sizeof(small);
    MR_TEST_EXPECT_EQ_INT(mr_adc_read(drv, &exact), (int)sizeof(small));
    MR_TEST_EXPECT_EQ_UINT(adc_last_seq.size, sizeof(small));
    MR_TEST_EXPECT_EQ_PTR(adc_last_seq.buf, small);
    adc_read_ret = (mr_ssize_t)sizeof(small);
    MR_TEST_EXPECT_EQ_INT(mr_adc_read(drv, &oversize), (int)sizeof(small));
    MR_TEST_EXPECT_EQ_UINT(adc_last_seq.size, sizeof(large));

    /* A short read from the backend propagates unchanged */
    adc_read_ret = 1;
    MR_TEST_EXPECT_EQ_INT(mr_adc_read(drv, &exact), 1);

    /* Delete ADC */
    mr_adc_del(drv);
}

MR_TEST(adc, d2_conversion_resolution_bounds) {
    /* A one bit resolution divides the reference into two codes */
    MR_TEST_EXPECT_EQ_INT(mr_adc_raw2millivolt(3300, MR_ADC_GAIN_1, 1, 0), 0);
    MR_TEST_EXPECT_EQ_INT(mr_adc_raw2millivolt(3300, MR_ADC_GAIN_1, 1, 1),
                          1650);

    /* A 32 bit resolution with the maximum raw code stays in range */
    MR_TEST_EXPECT_EQ_INT(
        mr_adc_raw2millivolt(3300, MR_ADC_GAIN_1, 32, 4294967295LL), 3299);
    MR_TEST_EXPECT_EQ_INT(mr_adc_raw2millivolt(3300, MR_ADC_GAIN_1, 32, 0), 0);

    /* Negative raw values pass through with the gain applied, the
       integer division truncates toward zero so small negatives yield 0
       while a full scale negative code maps to the negative reference */
    MR_TEST_EXPECT_EQ_INT(mr_adc_raw2millivolt(3300, MR_ADC_GAIN_2, 12, -2), 0);
    MR_TEST_EXPECT_EQ_INT(mr_adc_raw2millivolt(3300, MR_ADC_GAIN_2, 12, -4096),
                          -1650);
}

#if defined(MR_USE_DRIVER_ADC_STREAM)
MR_TEST(adc, d2_stream_start_zero_size_and_all_channels) {
    mr_adc_stream_config_t circular;
    mr_adc_stream_config_t linear;
    mr_adc_seq_t zero;
    mr_driver_t *drv;
    mr_adc_seq_t all;
    mr_bool_t busy;

    /* Prepare test data */
    drv = MR_NULL;
    zero = (mr_adc_seq_t){
        .channels = 0U,
        .resolution = 12,
        .buf = MR_NULL,
        .size = 0,
    };
    all = (mr_adc_seq_t){
        .channels = 0xffffffffU,
        .resolution = 12,
        .buf = MR_NULL,
        .size = 0,
    };
    linear = (mr_adc_stream_config_t){
        .source = MR_ADC_STREAM_SOURCE_SOFTWARE,
        .circular = MR_FALSE,
    };
    circular = (mr_adc_stream_config_t){
        .source = MR_ADC_STREAM_SOURCE_EXTERNAL,
        .circular = MR_TRUE,
    };

    adc_test_reset();

    /* Create ADC */
    drv = adc_create(1U);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(drv), 0);

    /* A zero channel zero size stream reaches the backend untouched */
    MR_TEST_EXPECT_EQ_INT(mr_adc_stream_start(drv, &zero, &linear), 0);
    MR_TEST_EXPECT_EQ_INT(adc_stream_start_count, 1);
    MR_TEST_EXPECT_EQ_UINT(adc_last_seq.channels, 0U);
    MR_TEST_EXPECT_EQ_INT(adc_last_stream_config.source,
                          MR_ADC_STREAM_SOURCE_SOFTWARE);
    MR_TEST_EXPECT_EQ_INT(adc_last_stream_config.circular, MR_FALSE);

    /* An all channels mask passes through without exist mask filtering */
    MR_TEST_EXPECT_EQ_INT(mr_adc_stream_start(drv, &all, &circular), 0);
    MR_TEST_EXPECT_EQ_UINT(adc_last_seq.channels, 0xffffffffU);
    MR_TEST_EXPECT_EQ_INT(adc_last_stream_config.source,
                          MR_ADC_STREAM_SOURCE_EXTERNAL);
    MR_TEST_EXPECT_EQ_INT(adc_last_stream_config.circular, MR_TRUE);

    /* Stop after start, then a second stop, both succeed */
    MR_TEST_EXPECT_EQ_INT(mr_adc_stream_stop(drv), 0);
    MR_TEST_EXPECT_EQ_INT(adc_stream_stop_count, 1);
    MR_TEST_EXPECT_EQ_INT(mr_adc_stream_stop(drv), 0);
    MR_TEST_EXPECT_EQ_INT(adc_stream_stop_count, 2);
    MR_TEST_EXPECT_EQ_INT(mr_adc_stream_is_busy(drv, &busy), 0);
    MR_TEST_EXPECT_EQ_INT(busy, MR_FALSE);

    /* Delete ADC */
    mr_adc_del(drv);
}
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */
#endif
