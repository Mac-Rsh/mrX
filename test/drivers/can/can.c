/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_DRIVER_CAN)
#include <mrX/drivers/can/mr_can.h>

typedef struct can_test {
    mr_driver_t drv;
    mr_can_data_t data;
    mr_can_ops_t ops;
    mr_can_config_t config;
    mr_can_timing_config_t timing;
    mr_can_state_t state;
    mr_uint16_t pending_marker;
    mr_bool_t has_pending;
    mr_err_t disable_ret;
    mr_err_t clear_ret;
    mr_uint32_t writes;
    mr_uint32_t cancels;
    mr_uint32_t clears;
} can_test_t;

typedef struct can_results {
    mr_can_event_data_t data;
    mr_wait_event_t event;
    mr_uint32_t count;
} can_results_t;

static mr_err_t can_configure(const mr_driver_t *drv,
                              const mr_can_config_t *config) {
    can_test_t *test;

    test = (can_test_t *)MR_DRIVER_PRIV(drv);

    if ((config->bitrate == 0U) && (test->disable_ret != 0)) {
        return test->disable_ret;
    }
    test->config = *config;

    /* Abort pending frame */
    if ((config->bitrate == 0U) && test->has_pending) {
        mr_can_event_data_t data = {
            .marker = test->pending_marker,
            .flags = MR_CAN_TX_ABORTED,
        };

        test->has_pending = MR_FALSE;
        return mr_can_event_raise(&test->drv, MR_CAN_WAIT_TX_ERROR, &data);
    }
    return 0;
}

static mr_ssize_t can_read(const mr_driver_t *drv, mr_can_frame_t *frames,
                           mr_size_t count) {
    MR_IGNORE(drv);
    MR_IGNORE(count);
    frames[0].id = 0x123U;
    frames[0].timestamp = 0x12345678U;
    frames[0].marker = 0U;
    return 1;
}

static mr_ssize_t can_write(const mr_driver_t *drv,
                            const mr_can_frame_t *frames, mr_size_t count) {
    can_test_t *test;

    test = (can_test_t *)MR_DRIVER_PRIV(drv);

    MR_IGNORE(frames);
    test->writes++;
    return (mr_ssize_t)count;
}

static mr_err_t can_timing_configure(const mr_driver_t *drv,
                                     mr_can_phase_t phase,
                                     const mr_can_timing_config_t *config) {
    can_test_t *test;

    test = (can_test_t *)MR_DRIVER_PRIV(drv);

    MR_IGNORE(phase);
    test->timing = *config;
    return 0;
}

static mr_err_t can_timing_configuration(const mr_driver_t *drv,
                                         mr_can_phase_t phase,
                                         mr_can_timing_config_t *config) {
    can_test_t *test;

    test = (can_test_t *)MR_DRIVER_PRIV(drv);

    MR_IGNORE(phase);
    *config = test->timing;
    return 0;
}

static mr_err_t can_state(const mr_driver_t *drv, mr_can_state_t *state) {
    can_test_t *test;

    test = (can_test_t *)MR_DRIVER_PRIV(drv);

    *state = test->state;
    return 0;
}

static mr_err_t can_tx_cancel(const mr_driver_t *drv, mr_uint16_t marker) {
    can_test_t *test;

    test = (can_test_t *)MR_DRIVER_PRIV(drv);

    if ((!test->has_pending) || (test->pending_marker != marker)) {
        return -MR_ENOENT;
    }
    test->has_pending = MR_FALSE;
    test->cancels++;
    return 0;
}

static mr_ssize_t can_filter_add(const mr_driver_t *drv,
                                 const mr_can_filter_t *filter) {
    MR_IGNORE(drv);
    MR_IGNORE(filter);
    return 7;
}

static mr_err_t can_filter_clear(const mr_driver_t *drv) {
    can_test_t *test;

    test = (can_test_t *)MR_DRIVER_PRIV(drv);

    test->clears++;
    return test->clear_ret;
}

static void can_notify(mr_waiter_t *waiter, void *param, mr_wait_event_t event,
                       const void *data) {
    can_results_t *results;

    results = (can_results_t *)param;

    MR_IGNORE(waiter);
    results->count++;
    results->event = event;
    if (data != MR_NULL) {
        results->data = *(const mr_can_event_data_t *)data;
    }
}

static mr_err_t can_test_setup(can_test_t *test) {
    mr_err_t ret;

    test->ops.configure = can_configure;
    test->ops.write = can_write;
    ret = mr_can_init(&test->drv, &test->data, test, &test->ops);
    if (ret != 0) {
        return ret;
    }
    return mr_driver_setup(&test->drv);
}

MR_TEST(can, payload_lengths) {
    mr_uint8_t dlc;

    for (dlc = 0U; dlc <= 15U; dlc++) {
        MR_TEST_EXPECT_EQ_UINT(mr_can_dlc_to_len(dlc, MR_FALSE),
                               MR_MIN(dlc, 8U));
        MR_TEST_EXPECT_EQ_UINT(mr_can_len_to_dlc(dlc, MR_FALSE),
                               (dlc <= 8U) ? dlc : MR_CAN_DLC_INVALID);
    }
    MR_TEST_EXPECT_EQ_UINT(mr_can_dlc_to_len(16U, MR_FALSE),
                           MR_CAN_DLC_INVALID);
    MR_TEST_EXPECT_EQ_UINT(mr_can_dlc_to_len(16U, MR_TRUE), MR_CAN_DLC_INVALID);
#if defined(MR_USE_DRIVER_CAN_FD)
    static const mr_uint8_t lengths[] = {
        0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 12U, 16U, 20U, 24U, 32U, 48U, 64U,
    };
    for (dlc = 0U; dlc < MR_ARRAY_SIZE(lengths); dlc++) {
        MR_TEST_EXPECT_EQ_UINT(mr_can_dlc_to_len(dlc, MR_TRUE), lengths[dlc]);
        MR_TEST_EXPECT_EQ_UINT(mr_can_len_to_dlc(lengths[dlc], MR_TRUE), dlc);
    }
    MR_TEST_EXPECT_EQ_UINT(mr_can_len_to_dlc(65U, MR_TRUE), MR_CAN_DLC_INVALID);
#else
    MR_TEST_EXPECT_EQ_UINT(mr_can_dlc_to_len(8U, MR_TRUE), MR_CAN_DLC_INVALID);
    MR_TEST_EXPECT_EQ_UINT(mr_can_len_to_dlc(8U, MR_TRUE), MR_CAN_DLC_INVALID);
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
}

MR_TEST(can, validate_before_write) {
    static const struct {
        mr_uint32_t id;
        mr_uint8_t flags;
        mr_uint8_t len;
        mr_err_t error;
    } invalid[] = {
        {     0x800U,                                  0U,  0U, -MR_EINVAL},
        {0x20000000U,                    MR_CAN_FRAME_IDE,  0U, -MR_EINVAL},
        {         0U,                                  0U,  9U, -MR_ERANGE},
#if defined(MR_USE_DRIVER_CAN_FD)
        {         0U,                    MR_CAN_FRAME_BRS,  8U, -MR_EINVAL},
        {         0U,                    MR_CAN_FRAME_ESI,  8U, -MR_EINVAL},
        {         0U, MR_CAN_FRAME_FDF | MR_CAN_FRAME_RTR,  8U, -MR_EINVAL},
        {         0U,                    MR_CAN_FRAME_FDF, 10U, -MR_ERANGE},
#endif  /* defined(MR_USE_DRIVER_CAN_FD) */
    };
    can_test_t test = {0};
    mr_can_frame_t frames[2] = {
        {.id = 0x7ffU, .len = 8U}
    };
    mr_size_t i;

    MR_TEST_ASSERT_EQ_INT(can_test_setup(&test), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_write(&test.drv, MR_NULL, 0U), 0);

    /* Ensure an invalid trailing frame does not submit the valid prefix */
    for (i = 0U; i < MR_ARRAY_SIZE(invalid); i++) {
        frames[1].id = invalid[i].id;
        frames[1].flags = invalid[i].flags;
        frames[1].len = invalid[i].len;
        MR_TEST_EXPECT_EQ_INT(mr_can_write(&test.drv, frames, 2U),
                              invalid[i].error);
    }
    MR_TEST_EXPECT_EQ_UINT(test.writes, 0U);
    frames[1] = (mr_can_frame_t){.id = 0x1fffffffU, .flags = MR_CAN_FRAME_IDE};
    MR_TEST_EXPECT_EQ_INT(mr_can_write(&test.drv, frames, 2U), 2);
    MR_TEST_EXPECT_EQ_UINT(test.writes, 1U);
#if defined(MR_USE_DRIVER_CAN_FD)
    frames[0].flags = MR_CAN_FRAME_FDF | MR_CAN_FRAME_BRS;
    frames[0].len = 64U;
    MR_TEST_EXPECT_EQ_INT(mr_can_send(&test.drv, &frames[0]), 1);
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&test.drv), 0);
}

MR_TEST(can, forward_received_frame) {
    can_test_t test = {0};
    mr_can_frame_t frames[2] = {{.marker = 1U}, {.marker = 2U}};

    MR_TEST_ASSERT_EQ_INT(can_test_setup(&test), 0);
    test.ops.read = can_read;
    MR_TEST_EXPECT_EQ_INT(mr_can_read(&test.drv, frames, 2U), 1);
    MR_TEST_EXPECT_EQ_UINT(frames[0].marker, 0U);
    MR_TEST_EXPECT_EQ_UINT(frames[0].timestamp, 0x12345678U);
    MR_TEST_EXPECT_EQ_UINT(frames[1].marker, 2U);
    MR_TEST_EXPECT_EQ_INT(mr_can_send(&test.drv, frames), 1);
    MR_TEST_EXPECT_EQ_INT(mr_can_write(&test.drv, frames, 2U), 2);
    MR_TEST_EXPECT_EQ_UINT(test.writes, 2U);
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&test.drv), 0);
}

MR_TEST(can, tx_events) {
    can_test_t test = {0};
    can_results_t results = {0};
    mr_waiter_t waiter;
    mr_uint32_t done = MR_CAN_WAIT_TX_DONE;
    mr_uint32_t error = MR_CAN_WAIT_TX_ERROR;
    mr_can_event_data_t data = {0};

    MR_TEST_ASSERT_EQ_INT(can_test_setup(&test), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_waiter_init(&waiter, can_notify, &results, done | error), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_event_attach(&test.drv, &waiter), 0);

    /* Any marker including 0 reports completion when TX events are enabled */
    MR_TEST_EXPECT_EQ_INT(mr_can_event_raise(&test.drv, done, &data), 0);
    MR_TEST_EXPECT_EQ_UINT(results.count, 1U);
    MR_TEST_EXPECT_EQ_UINT(results.event, done);
    MR_TEST_EXPECT_EQ_UINT(results.data.marker, 0U);
    MR_TEST_EXPECT_EQ_UINT(results.data.flags, MR_CAN_TX_NONE);

    MR_TEST_EXPECT_EQ_INT(
        mr_can_event_raise(&test.drv, MR_CAN_WAIT_RX_READY, MR_NULL), 0);
    MR_TEST_EXPECT_EQ_UINT(results.count, 1U);
    data.marker = 0xffffU;
    data.timestamp = 0xfedcba98U;
    MR_TEST_EXPECT_EQ_INT(mr_can_event_raise(&test.drv, done, &data), 0);
    MR_TEST_EXPECT_EQ_UINT(results.count, 2U);
    MR_TEST_EXPECT_EQ_UINT(results.data.marker, 0xffffU);
    MR_TEST_EXPECT_EQ_UINT(results.data.timestamp, 0xfedcba98U);
    MR_TEST_EXPECT_EQ_UINT(results.data.flags, MR_CAN_TX_NONE);

    /* Verify TX fault flags are delivered on TX_ERROR */
    data.marker = 1U;
    data.timestamp = 0U;
    data.flags = MR_CAN_TX_ABORTED;
    MR_TEST_EXPECT_EQ_INT(mr_can_event_raise(&test.drv, error, &data), 0);
    MR_TEST_EXPECT_EQ_UINT(results.event, error);
    MR_TEST_EXPECT_EQ_UINT(results.data.flags, MR_CAN_TX_ABORTED);

    data.flags = MR_CAN_TX_ARB_LOST;
    MR_TEST_EXPECT_EQ_INT(mr_can_event_raise(&test.drv, error, &data), 0);
    MR_TEST_EXPECT_EQ_UINT(results.data.flags, MR_CAN_TX_ARB_LOST);

    data.flags = MR_CAN_TX_BUS_ERROR | MR_CAN_TX_BUS_OFF;
    MR_TEST_EXPECT_EQ_INT(mr_can_event_raise(&test.drv, error, &data), 0);
    MR_TEST_EXPECT_EQ_UINT(results.data.flags,
                           MR_CAN_TX_BUS_ERROR | MR_CAN_TX_BUS_OFF);

    MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&waiter), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&test.drv), 0);
}

MR_TEST(can, tx_cancel_and_state) {
    can_test_t test = {0};
    mr_can_state_t state = {0};

    MR_TEST_ASSERT_EQ_INT(can_test_setup(&test), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_state(&test.drv, &state), -MR_ENOSYS);
    MR_TEST_EXPECT_EQ_INT(mr_can_tx_cancel(&test.drv, 0U), -MR_ENOSYS);
    test.ops.state = can_state;
    test.ops.tx_cancel = can_tx_cancel;
    test.state.bus_state = MR_CAN_STATE_WARNING;
    test.state.tx_err_cnt = 100U;
    test.state.rx_err_cnt = 12U;
    test.state.last_error = MR_CAN_ERR_ACK;
    MR_TEST_EXPECT_EQ_INT(mr_can_state(&test.drv, &state), 0);
    MR_TEST_EXPECT_EQ_UINT(state.bus_state, MR_CAN_STATE_WARNING);
    MR_TEST_EXPECT_EQ_UINT(state.tx_err_cnt, 100U);
    MR_TEST_EXPECT_EQ_UINT(state.rx_err_cnt, 12U);
    MR_TEST_EXPECT_EQ_UINT(state.last_error, MR_CAN_ERR_ACK);

    MR_TEST_EXPECT_EQ_INT(mr_can_tx_cancel(&test.drv, 0U), -MR_ENOENT);
    test.has_pending = MR_TRUE;
    test.pending_marker = 0U;
    MR_TEST_EXPECT_EQ_INT(mr_can_tx_cancel(&test.drv, 1U), -MR_ENOENT);
    MR_TEST_EXPECT_EQ_INT(mr_can_tx_cancel(&test.drv, 0U), 0);
    MR_TEST_EXPECT_EQ_UINT(test.cancels, 1U);
    test.has_pending = MR_TRUE;
    test.pending_marker = 0x1234U;
    MR_TEST_EXPECT_EQ_INT(mr_can_tx_cancel(&test.drv, 0x1234U), 0);
    MR_TEST_EXPECT_EQ_UINT(test.cancels, 2U);
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&test.drv), 0);
}

MR_TEST(can, configuration_bounds) {
    can_test_t test = {0};
    mr_can_config_t config = {.bitrate = 500000U, .sample_point = 999U};

    MR_TEST_ASSERT_EQ_INT(can_test_setup(&test), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_configure(&test.drv, &config), 0);
    config.sample_point = 1000U;
    MR_TEST_EXPECT_EQ_INT(mr_can_configure(&test.drv, &config), -MR_ERANGE);
    MR_TEST_EXPECT_EQ_UINT(test.config.sample_point, 999U);
    config.bitrate = 0U;
    MR_TEST_EXPECT_EQ_INT(mr_can_configure(&test.drv, &config), 0);
    MR_TEST_EXPECT_EQ_UINT(test.config.bitrate, 0U);
#if defined(MR_USE_DRIVER_CAN_FD)
    config = (mr_can_config_t){.bitrate = 500000U, .data_bitrate = 250000U};
    MR_TEST_EXPECT_EQ_INT(mr_can_configure(&test.drv, &config), -MR_EINVAL);
    config.fd = 1U;
    MR_TEST_EXPECT_EQ_INT(mr_can_configure(&test.drv, &config), -MR_EINVAL);
    config.data_bitrate = 500000U;
    config.data_sample_point = 1000U;
    MR_TEST_EXPECT_EQ_INT(mr_can_configure(&test.drv, &config), -MR_ERANGE);
    config.data_sample_point = 750U;
    MR_TEST_EXPECT_EQ_INT(mr_can_configure(&test.drv, &config), 0);
    MR_TEST_EXPECT_EQ_UINT(test.config.data_sample_point, 750U);
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&test.drv), 0);
}

MR_TEST(can, timing_and_filters) {
    can_test_t test = {0};
    mr_can_timing_config_t timing = {
        .prescaler = 1U,
        .sjw = 2U,
        .seg1 = 3U,
        .seg2 = 2U,
    };
    mr_can_timing_config_t readback = {0};
    mr_can_filter_t filter = {.id = 0x7ffU, .mask = 0x7ffU};
    mr_driver_t *drv = &test.drv;

    MR_TEST_ASSERT_EQ_INT(can_test_setup(&test), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_filter_add(drv, &filter), -MR_ENOSYS);
    MR_TEST_EXPECT_EQ_INT(
        mr_can_timing_configure(drv, MR_CAN_PHASE_NOMINAL, &timing),
        -MR_ENOSYS);
    MR_TEST_EXPECT_EQ_INT(
        mr_can_timing_configuration(drv, MR_CAN_PHASE_NOMINAL, &readback),
        -MR_ENOSYS);
    test.ops.timing_configure = can_timing_configure;
    test.ops.timing_configuration = can_timing_configuration;
    test.ops.filter_add = can_filter_add;
    MR_TEST_EXPECT_EQ_INT(
        mr_can_timing_configure(drv, MR_CAN_PHASE_NOMINAL, &timing), 0);
    MR_TEST_EXPECT_EQ_INT(
        mr_can_timing_configure(drv, (mr_can_phase_t)99, &timing), -MR_EINVAL);
    timing.sjw = 3U;
    MR_TEST_EXPECT_EQ_INT(
        mr_can_timing_configure(drv, MR_CAN_PHASE_NOMINAL, &timing),
        -MR_EINVAL);
#if defined(MR_USE_DRIVER_CAN_FD)
    timing.sjw = 2U;
    timing.tdc_mode = 3U;
    MR_TEST_EXPECT_EQ_INT(
        mr_can_timing_configure(drv, MR_CAN_PHASE_DATA, &timing), -MR_EINVAL);
    timing.tdc_mode = MR_CAN_TDC_AUTO;
    timing.tdc_offset = 12U;
    timing.tdc_filter = 4U;
    MR_TEST_EXPECT_EQ_INT(
        mr_can_timing_configure(drv, MR_CAN_PHASE_DATA, &timing), 0);
    MR_TEST_EXPECT_EQ_INT(
        mr_can_timing_configuration(drv, MR_CAN_PHASE_DATA, &readback), 0);
    MR_TEST_EXPECT_EQ_UINT(readback.tdc_mode, MR_CAN_TDC_AUTO);
    MR_TEST_EXPECT_EQ_UINT(readback.tdc_offset, 12U);
    MR_TEST_EXPECT_EQ_UINT(readback.tdc_filter, 4U);
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
    MR_TEST_EXPECT_EQ_INT(mr_can_filter_add(drv, &filter), 7);
    filter.flags = MR_CAN_FILTER_RTR;
    MR_TEST_EXPECT_EQ_INT(mr_can_filter_add(drv, &filter), -MR_EINVAL);
    filter.flags |= MR_CAN_FILTER_RTR_MASK;
    MR_TEST_EXPECT_EQ_INT(mr_can_filter_add(drv, &filter), 7);
    filter.mask = 0x800U;
    MR_TEST_EXPECT_EQ_INT(mr_can_filter_add(drv, &filter), -MR_EINVAL);
    filter.flags |= MR_CAN_FILTER_IDE;
    MR_TEST_EXPECT_EQ_INT(mr_can_filter_add(drv, &filter), 7);
    MR_TEST_EXPECT_EQ_INT(mr_can_del(drv), 0);
}

MR_TEST(can, abort_on_final_put) {
    can_test_t test = {0};
    can_results_t results = {0};
    mr_waiter_t waiter;
    mr_driver_t *ref;

    /* Init CAN event waiter */
    MR_TEST_ASSERT_EQ_INT(can_test_setup(&test), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_waiter_init(&waiter, can_notify, &results, MR_CAN_WAIT_TX_ERROR), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_event_attach(&test.drv, &waiter), 0);

    /* Set pending frame */
    test.has_pending = MR_TRUE;
    test.pending_marker = 42U;

    /* Check deferred deletion */
    ref = mr_can_get(&test.drv);
    MR_TEST_ASSERT_NE_PTR(ref, MR_NULL);
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&test.drv), 0);
    MR_TEST_EXPECT_EQ_UINT(results.count, 0U);

    /* Check TX abort on final put */
    MR_TEST_EXPECT_EQ_INT(mr_can_put(ref), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(results.count, 1U);
    MR_TEST_EXPECT_EQ_UINT(results.event, MR_CAN_WAIT_TX_ERROR);
    MR_TEST_EXPECT_EQ_UINT(results.data.marker, 42U);
    MR_TEST_EXPECT_EQ_UINT(results.data.flags, MR_CAN_TX_ABORTED);
    MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&waiter), 0);
}

MR_TEST(can, shutdown_retry) {
    can_test_t test = {0};
    mr_can_config_t config = {.bitrate = 500000U};

    MR_TEST_ASSERT_EQ_INT(can_test_setup(&test), 0);
    test.ops.filter_clear = can_filter_clear;
    MR_TEST_EXPECT_EQ_INT(mr_can_configure(&test.drv, &config), 0);
    test.disable_ret = -MR_EIO;
    MR_TEST_EXPECT_EQ_INT(mr_driver_shutdown(&test.drv), -MR_EIO);
    MR_TEST_EXPECT_NE_INT(MR_DRIVER_IS_SETUP(&test.drv), 0);
    MR_TEST_EXPECT_EQ_UINT(test.clears, 0U);
    test.disable_ret = 0;
    test.clear_ret = -MR_EBUSY;
    MR_TEST_EXPECT_EQ_INT(mr_driver_shutdown(&test.drv), -MR_EBUSY);
    MR_TEST_EXPECT_NE_INT(MR_DRIVER_IS_SETUP(&test.drv), 0);
    MR_TEST_EXPECT_EQ_UINT(test.config.bitrate, 0U);
    test.clear_ret = 0;
    MR_TEST_EXPECT_EQ_INT(mr_driver_shutdown(&test.drv), 0);
    MR_TEST_EXPECT_EQ_UINT(test.clears, 2U);
    MR_TEST_EXPECT_EQ_INT(MR_DRIVER_IS_SETUP(&test.drv), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&test.drv), 0);
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_DRIVER_CAN) */
