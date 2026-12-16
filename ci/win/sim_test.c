/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_WIN)
#include <mrX/platform/mr_platform.h>
#include <mrX/libc/mr_string.h>
#include <setjmp.h>
#include <stdio.h>

/* ================================ GPIO Tests ============================== */
#if defined(MR_USE_DRIVER_GPIO)
static volatile int __win_gpio_irq_count = 0;
static volatile mr_uint32_t __win_gpio_irq_pin = 0xFFFFFFFFU;

static void win_test_gpio_irq_cb(mr_waiter_t *waiter, void *param,
                                 mr_wait_event_t events, const void *data) {
    const mr_gpio_event_data_t *ev = (const mr_gpio_event_data_t *)data;

    MR_IGNORE(waiter);
    MR_IGNORE(param);
    if ((events & MR_GPIO_WAIT_EXTI) && ev) {
        __win_gpio_irq_count++;
        __win_gpio_irq_pin = ev->pin;
    }
}

MR_TEST(win_sim, gpio_io_and_exti) {
    mr_driver_t drv;
    mr_sim_gpio_t sim;
    mr_gpio_config_t cfg = {0};
    mr_waiter_t waiter;
    mr_uint8_t val = 0;
    mr_uint32_t port_val = 0;
    mr_err_t ret;

    ret = mr_sim_gpio_init(&drv, &sim, 0x0000FFFFU, (1U << 1));
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    ret = mr_gpio_output(&drv, 0, MR_GPIO_OTYPE_PP, MR_GPIO_LEVEL_HIGH);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_sim_gpio_get(&drv, 0, &val), 0);
    MR_TEST_EXPECT_EQ_UINT(val, 1U);

    /* Inverted pin 1: logical HIGH -> physical LOW */
    ret = mr_gpio_output(&drv, 1, MR_GPIO_OTYPE_PP, MR_GPIO_LEVEL_HIGH);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_sim_gpio_get(&drv, 1, &val), 0);
    MR_TEST_EXPECT_EQ_UINT(val, 0U);
    MR_TEST_EXPECT_EQ_INT((int)mr_gpio_read(&drv, 1, &val), 1);
    MR_TEST_EXPECT_EQ_UINT(val, 1U);

    /* Input pin 2 via mr_sim_gpio_set */
    ret = mr_gpio_input(&drv, 2, MR_GPIO_PULL_NONE);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_sim_gpio_set(&drv, 2, 1U), 0);
    MR_TEST_EXPECT_EQ_INT((int)mr_gpio_read(&drv, 2, &val), 1);
    MR_TEST_EXPECT_EQ_UINT(val, 1U);

    MR_TEST_EXPECT_EQ_INT((int)mr_gpio_port_read(&drv, &port_val), 4);
    MR_TEST_EXPECT_EQ_UINT(port_val & 0x7U, 0x7U);

    /* EXTI rising edge on pin 3 */
    __win_gpio_irq_count = 0;
    __win_gpio_irq_pin = 0xFFFFFFFFU;
    cfg.mode = MR_GPIO_MODE_IRQ_RISING;
    cfg.pull = MR_GPIO_PULL_NONE;
    ret = mr_gpio_configure(&drv, 3, &cfg);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_waiter_init(&waiter, win_test_gpio_irq_cb, MR_NULL,
                         MR_GPIO_WAIT_EXTI);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_event_attach(&drv, 3, &waiter), 0);
    MR_TEST_ASSERT_EQ_INT(mr_gpio_event_enable(&drv, 3, MR_GPIO_WAIT_EXTI), 0);

    MR_TEST_EXPECT_EQ_INT(mr_sim_gpio_set(&drv, 3, 0U), 0);
    MR_TEST_EXPECT_EQ_INT(__win_gpio_irq_count, 0);
    MR_TEST_EXPECT_EQ_INT(mr_sim_gpio_set(&drv, 3, 1U), 0);
    MR_TEST_EXPECT_EQ_INT(__win_gpio_irq_count, 1);
    MR_TEST_EXPECT_EQ_UINT(__win_gpio_irq_pin, 3U);

    MR_TEST_EXPECT_EQ_INT(mr_sim_gpio_set(&drv, 16, 1U), -MR_EINVAL);

    mr_waiter_del(&waiter);
    mr_driver_shutdown(&drv);
    mr_gpio_del(&drv);
}
#endif /* defined(MR_USE_DRIVER_GPIO) */

/* ================================ ADC Tests =============================== */
#if defined(MR_USE_DRIVER_ADC)
static volatile mr_uint32_t __win_adc_events = 0U;

static void win_test_adc_ev_cb(mr_waiter_t *waiter, void *param,
                               mr_wait_event_t events, const void *data) {
    MR_IGNORE(waiter);
    MR_IGNORE(param);
    MR_IGNORE(data);
    __win_adc_events |= (mr_uint32_t)events;
}

MR_TEST(win_sim, adc_sample_and_stream) {
    mr_driver_t drv;
    mr_sim_adc_t sim;
    mr_adc_config_t cfg = {
        .diff = MR_ADC_DIFF_SINGLE,
        .ref = MR_ADC_REF_INTERNAL,
        .gain = MR_ADC_GAIN_1,
    };
    mr_uint16_t samples[4] = {0};
    mr_adc_seq_t seq = {
        .channels = (1U << 0) | (1U << 2),
        .resolution = 12U,
        .oversample = 0U,
        .size = sizeof(samples),
        .buf = samples,
    };
    mr_uint32_t raw = 0U;
    mr_err_t ret;

    ret = mr_sim_adc_init(&drv, &sim, 3300U, 0x000000FFU);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_adc_configure(&drv, 0, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_adc_configure(&drv, 2, &cfg), 0);

    MR_TEST_ASSERT_EQ_INT(mr_sim_adc_set(&drv, 0, 1234U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_sim_adc_set_millivolt(&drv, 2, 1650, 12U), 0);
    MR_TEST_EXPECT_EQ_INT(mr_sim_adc_get(&drv, 2, &raw), 0);
    MR_TEST_EXPECT_EQ_UINT(raw, 2048U);

    MR_TEST_EXPECT_EQ_INT((int)mr_adc_read(&drv, &seq), (int)sizeof(samples));
    MR_TEST_EXPECT_EQ_UINT(samples[0], 1234U);
    MR_TEST_EXPECT_EQ_UINT(samples[1], 2048U);
    MR_TEST_EXPECT_EQ_UINT(samples[2], 1234U);
    MR_TEST_EXPECT_EQ_UINT(samples[3], 2048U);

#if defined(MR_USE_DRIVER_ADC_STREAM)
    {
        mr_adc_stream_config_t scfg = {
            .source = MR_ADC_STREAM_SOURCE_SOFTWARE,
            .circular = MR_FALSE,
        };
        mr_waiter_t waiter;
        mr_bool_t busy = MR_FALSE;

        __win_adc_events = 0U;
        MR_TEST_ASSERT_EQ_INT(
            mr_waiter_init(&waiter, win_test_adc_ev_cb, MR_NULL,
                           MR_ADC_WAIT_STREAM_HALF | MR_ADC_WAIT_STREAM_FULL),
            0);
        MR_TEST_ASSERT_EQ_INT(mr_adc_event_attach(&drv, &waiter), 0);
        MR_TEST_ASSERT_EQ_INT(
            mr_adc_event_enable(&drv, MR_ADC_WAIT_STREAM_HALF
                                          | MR_ADC_WAIT_STREAM_FULL),
            0);
        MR_TEST_ASSERT_EQ_INT(mr_adc_stream_start(&drv, &seq, &scfg), 0);
        MR_TEST_ASSERT_EQ_INT(mr_sim_adc_stream_step(&drv), 0);
        MR_TEST_EXPECT_EQ_UINT(__win_adc_events, MR_ADC_WAIT_STREAM_HALF);
        MR_TEST_ASSERT_EQ_INT(mr_sim_adc_stream_step(&drv), 0);
        MR_TEST_EXPECT_EQ_UINT(__win_adc_events, MR_ADC_WAIT_STREAM_HALF
                                                     | MR_ADC_WAIT_STREAM_FULL);
        MR_TEST_ASSERT_EQ_INT(mr_adc_stream_is_busy(&drv, &busy), 0);
        MR_TEST_EXPECT_EQ_INT(busy, MR_FALSE);
        mr_waiter_del(&waiter);
    }
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */

    mr_driver_shutdown(&drv);
    mr_adc_del(&drv);
}
#endif /* defined(MR_USE_DRIVER_ADC) */

/* ================================ FLASH Tests ============================= */
#if defined(MR_USE_DRIVER_FLASH)
static jmp_buf __win_flash_pl_jmp;

static void win_test_flash_pl_cb(mr_driver_t *drv, void *user_data) {
    MR_IGNORE(drv);
    MR_IGNORE(user_data);
    longjmp(__win_flash_pl_jmp, 1);
}

MR_TEST(win_sim, flash_nor_and_power_loss) {
    const char *path = "ci_test_win_flash.bin";
    mr_driver_t drv;
    mr_sim_flash_t sim;
    mr_sim_flash_config_t cfg = {
        .path = path,
        .size = 16384U,
        .erase_size = 4096U,
        .program_size = 4U,
        .page_size = 256U,
        .erased_byte = 0xFFU,
        .strict = MR_TRUE,
    };
    mr_uint8_t wbuf[8] = {0xAA, 0x55, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC};
    mr_uint8_t rbuf[8] = {0};
    mr_uint8_t illegal[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    mr_err_t ret;

    remove(path);
    ret = mr_sim_flash_init(&drv, &sim, &cfg);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    MR_TEST_ASSERT_EQ_INT((int)mr_flash_read(&drv, 0U, rbuf, sizeof(rbuf)), 8);
    MR_TEST_EXPECT_EQ_UINT(rbuf[0], 0xFFU);
    MR_TEST_EXPECT_EQ_UINT(rbuf[7], 0xFFU);

    MR_TEST_EXPECT_EQ_INT((int)mr_flash_program(&drv, 1U, wbuf, 4U),
                          -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(mr_flash_erase(&drv, 1024U, 4096U), -MR_EINVAL);

    MR_TEST_ASSERT_EQ_INT((int)mr_flash_program(&drv, 0U, wbuf, sizeof(wbuf)),
                          8);
    MR_TEST_ASSERT_EQ_INT((int)mr_flash_read(&drv, 0U, rbuf, sizeof(rbuf)), 8);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(wbuf, rbuf, sizeof(wbuf)), 0);

    MR_TEST_EXPECT_EQ_INT((int)mr_flash_program(&drv, 0U, illegal, 4U),
                          -MR_EIO);

    MR_TEST_ASSERT_EQ_INT(mr_flash_erase(&drv, 0U, 4096U), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_flash_read(&drv, 0U, rbuf, sizeof(rbuf)), 8);
    MR_TEST_EXPECT_EQ_UINT(rbuf[0], 0xFFU);

    /* Power-loss injection with partial write (4 of 8 bytes) + longjmp reset */
    MR_TEST_ASSERT_EQ_INT(mr_sim_flash_power_loss_arm(
                              &drv, 0U, 4U, win_test_flash_pl_cb, MR_NULL),
                          0);
    if (setjmp(__win_flash_pl_jmp) == 0) {
        (void)mr_flash_program(&drv, 0U, wbuf, sizeof(wbuf));
        MR_TEST_EXPECT_EQ_INT(1, 0);
    }
    MR_TEST_EXPECT_EQ_INT(mr_sim_flash_power_loss_triggered(&drv), MR_TRUE);

    /* Re-open file to verify persistence & torn write */
    MR_TEST_ASSERT_EQ_INT(mr_sim_flash_deinit(&drv), 0);
    MR_TEST_ASSERT_EQ_INT(mr_sim_flash_init(&drv, &sim, &cfg), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_flash_read(&drv, 0U, rbuf, sizeof(rbuf)), 8);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(rbuf, wbuf, 4U), 0);
    MR_TEST_EXPECT_EQ_UINT(rbuf[4], 0xFFU);
    MR_TEST_EXPECT_EQ_UINT(rbuf[7], 0xFFU);

    MR_TEST_ASSERT_EQ_INT(mr_sim_flash_deinit(&drv), 0);
    remove(path);
}
#endif /* defined(MR_USE_DRIVER_FLASH) */

/* ================================ UART Tests ============================== */
#if defined(MR_USE_DRIVER_UART)
#if defined(MR_USE_WIN_UART_TCP)
static mr_bool_t win_test_uart_tcp_exchange(mr_driver_t *drv,
                                            mr_uint16_t port) {
    SOCKET cli = INVALID_SOCKET;
    struct sockaddr_in sa;
    DWORD timeout = 3000U;
    DWORD start;
    char buf[4];
    int total, n;
    mr_bool_t ok = MR_FALSE;

    if (port == 0U) {
        return MR_FALSE;
    }
    cli = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (cli == INVALID_SOCKET) {
        return MR_FALSE;
    }
    if (setsockopt(cli, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout,
                   sizeof(timeout))
            == SOCKET_ERROR
        || setsockopt(cli, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout,
                      sizeof(timeout))
               == SOCKET_ERROR) {
        goto cleanup;
    }

    mr_memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr) != 1
        || connect(cli, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        goto cleanup;
    }

    start = GetTickCount();
    while (!mr_sim_uart_tcp_connected(drv)) {
        if ((GetTickCount() - start) >= timeout) {
            goto cleanup;
        }
        Sleep(10);
    }

    /* TCP may send and receive any positive prefix of a byte stream. */
    for (total = 0; total < (int)sizeof(buf); total += n) {
        n = send(cli, "ping" + total, (int)sizeof(buf) - total, 0);
        if (n <= 0) {
            goto cleanup;
        }
    }

    start = GetTickCount();
    total = 0;
    while (total < (int)sizeof(buf)) {
        mr_ssize_t got = mr_uart_read(drv, buf + total, sizeof(buf) - total);

        if (got < 0 || got > (mr_ssize_t)(sizeof(buf) - total)) {
            goto cleanup;
        }
        total += (int)got;
        if (total < (int)sizeof(buf)) {
            if ((GetTickCount() - start) >= timeout) {
                goto cleanup;
            }
            Sleep(10);
        }
    }
    if (mr_memcmp(buf, "ping", sizeof(buf)) != 0
        || mr_uart_write(drv, "pong", sizeof(buf)) != (mr_ssize_t)sizeof(buf)) {
        goto cleanup;
    }

    for (total = 0; total < (int)sizeof(buf); total += n) {
        n = recv(cli, buf + total, (int)sizeof(buf) - total, 0);
        if (n <= 0) {
            goto cleanup;
        }
    }
    ok = mr_memcmp(buf, "pong", sizeof(buf)) == 0 ? MR_TRUE : MR_FALSE;

cleanup:
    closesocket(cli);
    return ok;
}
#endif /* defined(MR_USE_WIN_UART_TCP) */

MR_TEST(win_sim, uart_mem_and_tcp) {
    mr_driver_t drv;
    mr_sim_uart_t sim;
    mr_sim_uart_config_t mem_cfg = {
        .mode = MR_SIM_UART_MODE_MEM,
    };
    char buf[32] = {0};

    MR_TEST_ASSERT_EQ_INT(mr_sim_uart_init(&drv, &sim, &mem_cfg), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_uart_write(&drv, "hello", 5U), 5);
    MR_TEST_EXPECT_EQ_INT((int)mr_sim_uart_tx_pop(&drv, buf, sizeof(buf)), 5);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(buf, "hello", 5U), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_sim_uart_rx_push(&drv, "world", 5U), 5);
    MR_TEST_EXPECT_EQ_INT((int)mr_uart_read(&drv, buf, sizeof(buf)), 5);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(buf, "world", 5U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_sim_uart_deinit(&drv), 0);

#if defined(MR_USE_WIN_UART_TCP)
    {
        mr_sim_uart_config_t tcp_cfg = {
            .mode = MR_SIM_UART_MODE_TCP,
            .host = "127.0.0.1",
            .port = 0U,
        };
        mr_bool_t ok;

        MR_TEST_ASSERT_EQ_INT(mr_sim_uart_init(&drv, &sim, &tcp_cfg), 0);
        ok = win_test_uart_tcp_exchange(&drv, mr_sim_uart_tcp_port(&drv));
        /* Always stop the backend before the stack-owned simulation is freed.
         */
        MR_TEST_EXPECT_EQ_INT(mr_sim_uart_deinit(&drv), 0);
        MR_TEST_EXPECT_EQ_INT(ok, MR_TRUE);
    }
#endif /* defined(MR_USE_WIN_UART_TCP) */
}
#endif /* defined(MR_USE_DRIVER_UART) */

/* ================================ CAN Tests =============================== */
#if defined(MR_USE_DRIVER_CAN)
typedef struct win_can_events {
    mr_size_t ready;
    mr_size_t overflow;
    mr_size_t done;
    mr_size_t error;
    mr_can_event_data_t tx;
} win_can_events_t;

static void win_test_can_cb(mr_waiter_t *waiter, void *param,
                            mr_wait_event_t event, const void *data) {
    win_can_events_t *events = param;

    /* Record CAN events */
    MR_IGNORE(waiter);
    if (event == MR_CAN_WAIT_RX_READY) {
        events->ready++;
    } else if (event == MR_CAN_WAIT_RX_OVERFLOW) {
        events->overflow++;
    } else if (event == MR_CAN_WAIT_TX_DONE) {
        events->done++;
        events->tx = *(const mr_can_event_data_t *)data;
    } else if (event == MR_CAN_WAIT_TX_ERROR) {
        events->error++;
        events->tx = *(const mr_can_event_data_t *)data;
    }
}

MR_TEST(win_sim, can_filters_and_loopback) {
    mr_can_config_t config = {.bitrate = 500000U};
    mr_can_filter_t filter = {
        .id = 0x120U,
        .mask = 0x7f0U,
        .flags = MR_CAN_FILTER_RTR_MASK,
    };
    mr_can_frame_t frame
        = {.id = 0x123U, .marker = 7U, .len = 1U, .data = {42U}};
    mr_uint32_t events = MR_CAN_WAIT_RX_READY | MR_CAN_WAIT_RX_OVERFLOW;
    win_can_events_t results = {0};
    mr_can_frame_t rx;
    mr_can_state_t state;
    mr_sim_can_t sim;
    mr_driver_t drv;
    mr_waiter_t waiter;
    mr_size_t i;

    /* Init CAN controller */
    MR_TEST_ASSERT_EQ_INT(mr_sim_can_init(&drv, &sim), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_state(&drv, &state), 0);
    MR_TEST_EXPECT_EQ_INT(state.bus_state, MR_CAN_STATE_STOPPED);
    MR_TEST_EXPECT_EQ_INT(mr_can_recv(&drv, &rx), -MR_ENODEV);
    MR_TEST_ASSERT_EQ_INT(mr_can_configure(&drv, &config), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_waiter_init(&waiter, win_test_can_cb, &results, events), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_event_attach(&drv, &waiter), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_event_enable(&drv, events), 0);

    /* Check receive filters */
    MR_TEST_EXPECT_EQ_INT(mr_sim_can_rx_push(&drv, &frame), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_filter_add(&drv, &filter), 0);
    frame.flags = MR_CAN_FRAME_IDE;
    MR_TEST_EXPECT_EQ_INT(mr_sim_can_rx_push(&drv, &frame), 0);
    frame.flags = MR_CAN_FRAME_RTR;
    MR_TEST_EXPECT_EQ_INT(mr_sim_can_rx_push(&drv, &frame), 0);
    frame.flags = 0U;
    frame.id = 0x130U;
    MR_TEST_EXPECT_EQ_INT(mr_sim_can_rx_push(&drv, &frame), 0);
    frame.id = 0x123U;
    MR_TEST_ASSERT_EQ_INT(mr_sim_can_rx_push(&drv, &frame), 1);
    MR_TEST_EXPECT_EQ_UINT(results.ready, 1U);
    MR_TEST_ASSERT_EQ_INT(mr_can_recv(&drv, &rx), 1);
    MR_TEST_EXPECT_EQ_UINT(rx.marker, 0U);
    MR_TEST_EXPECT_EQ_UINT(rx.data[0], 42U);
    MR_TEST_ASSERT_EQ_INT(mr_can_filter_remove(&drv, 0U), 0);
    MR_TEST_EXPECT_EQ_INT(mr_sim_can_rx_push(&drv, &frame), 0);

    /* Check internal loopback */
    config.mode = MR_CAN_MODE_INT_LOOPBACK;
    MR_TEST_ASSERT_EQ_INT(mr_can_configure(&drv, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_filter_add(&drv, &filter), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_event_disable(&drv, MR_CAN_WAIT_RX_READY), 0);
    for (i = 0U; i < MR_SIM_CAN_FRAME_MAX; i++) {
        frame.data[0] = (mr_uint8_t)i;
        MR_TEST_ASSERT_EQ_INT(mr_can_send(&drv, &frame), 1);
    }
    MR_TEST_EXPECT_EQ_INT(mr_can_send(&drv, &frame), 1);
    MR_TEST_EXPECT_EQ_UINT(results.overflow, 1U);
    MR_TEST_EXPECT_EQ_UINT(results.ready, 1U);
    for (i = 0U; i < MR_SIM_CAN_FRAME_MAX; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_can_recv(&drv, &rx), 1);
        MR_TEST_EXPECT_EQ_UINT(rx.data[0], i);
    }
    MR_TEST_EXPECT_EQ_INT(mr_can_recv(&drv, &rx), 0);

    /* Clear receive filters */
    MR_TEST_ASSERT_EQ_INT(mr_can_filter_clear(&drv), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_send(&drv, &frame), 1);
    MR_TEST_EXPECT_EQ_INT(mr_can_recv(&drv, &rx), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&drv), 0);
    MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&waiter), 0);
}

MR_TEST(win_sim, can_tx_completion_and_abort) {
    mr_can_config_t config = {.bitrate = 500000U};
    mr_can_frame_t frames[MR_SIM_CAN_FRAME_MAX + 1U] = {0};
    mr_uint32_t events = MR_CAN_WAIT_TX_DONE | MR_CAN_WAIT_TX_ERROR;
    win_can_events_t results = {0};
    mr_can_frame_t tx;
    mr_sim_can_t sim;
    mr_driver_t drv;
    mr_waiter_t waiter;
    mr_size_t i;

    /* Init CAN controller */
    MR_TEST_ASSERT_EQ_INT(mr_sim_can_init(&drv, &sim), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_configure(&drv, &config), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_waiter_init(&waiter, win_test_can_cb, &results, events), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_event_attach(&drv, &waiter), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_event_enable(&drv, events), 0);

    /* Fill TX queue */
    for (i = 0U; i < MR_ARRAY_SIZE(frames); i++) {
        frames[i].marker = (mr_uint16_t)i;
    }
    MR_TEST_ASSERT_EQ_INT(mr_can_write(&drv, frames, MR_ARRAY_SIZE(frames)),
                          MR_SIM_CAN_FRAME_MAX);
    MR_TEST_EXPECT_EQ_INT(mr_can_send(&drv, frames), -MR_EAGAIN);
    MR_TEST_EXPECT_EQ_INT(mr_can_configure(&drv, &config), -MR_EBUSY);
    MR_TEST_EXPECT_EQ_UINT(results.done, 0U);

    /* Cancel queued frame */
    MR_TEST_EXPECT_EQ_INT(mr_can_tx_cancel(&drv, 1U), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_tx_cancel(&drv, 1U), -MR_ENOENT);
    MR_TEST_EXPECT_EQ_UINT(results.error, 1U);
    MR_TEST_EXPECT_EQ_UINT(results.tx.marker, 1U);
    MR_TEST_EXPECT_EQ_UINT(results.tx.flags, MR_CAN_TX_ABORTED);

    /* Complete frames in order */
    MR_TEST_ASSERT_EQ_INT(mr_sim_can_tx_pop(&drv, &tx), 1);
    MR_TEST_EXPECT_EQ_UINT(results.tx.marker, 0U);
    MR_TEST_EXPECT_EQ_UINT(results.tx.flags, MR_CAN_TX_NONE);
    MR_TEST_ASSERT_EQ_INT(mr_sim_can_tx_pop(&drv, &tx), 1);
    MR_TEST_EXPECT_EQ_UINT(tx.marker, 2U);
    MR_TEST_EXPECT_EQ_UINT(results.tx.marker, 2U);
    MR_TEST_EXPECT_EQ_UINT(results.done, 2U);

    /* Abort pending frames */
    MR_TEST_EXPECT_EQ_INT(mr_can_tx_abort(&drv), 0);
    MR_TEST_EXPECT_EQ_UINT(results.error, MR_SIM_CAN_FRAME_MAX - 2U);
    MR_TEST_EXPECT_EQ_INT(mr_sim_can_tx_pop(&drv, &tx), 0);

    /* Check final TX event */
    MR_TEST_ASSERT_EQ_INT(mr_can_send(&drv, &frames[3]), 1);
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&drv), 0);
    MR_TEST_EXPECT_EQ_UINT(results.error, MR_SIM_CAN_FRAME_MAX - 1U);
    MR_TEST_EXPECT_EQ_UINT(results.tx.marker, 3U);
    MR_TEST_EXPECT_EQ_UINT(results.tx.flags, MR_CAN_TX_ABORTED);
    MR_TEST_EXPECT_EQ_INT(mr_waiter_del(&waiter), 0);
}

#if defined(MR_USE_DRIVER_CAN_FD)
MR_TEST(win_sim, can_fd_external_loopback) {
    mr_can_config_t config
        = {.bitrate = 500000U, .mode = MR_CAN_MODE_EXT_LOOPBACK};
    mr_can_filter_t filter = {.flags = MR_CAN_FILTER_IDE};
    mr_can_frame_t frame = {
        .id = MR_CAN_EXT_ID_MAX,
        .flags = MR_CAN_FRAME_IDE | MR_CAN_FRAME_FDF | MR_CAN_FRAME_BRS,
        .len = MR_CAN_FD_DATA_MAX,
    };
    mr_can_frame_t rx;
    mr_sim_can_t sim;
    mr_driver_t drv;

    /* Check FD and BRS support */
    MR_TEST_ASSERT_EQ_INT(mr_sim_can_init(&drv, &sim), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_configure(&drv, &config), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_send(&drv, &frame), -MR_ENOSYS);
    config.fd = 1U;
    MR_TEST_ASSERT_EQ_INT(mr_can_configure(&drv, &config), 0);
    MR_TEST_EXPECT_EQ_INT(mr_can_send(&drv, &frame), -MR_ENOSYS);

    /* Loop back FD payload */
    config.data_bitrate = 2000000U;
    MR_TEST_ASSERT_EQ_INT(mr_can_configure(&drv, &config), 0);
    MR_TEST_ASSERT_EQ_INT(mr_can_filter_add(&drv, &filter), 0);
    frame.data[63] = 0xa5U;
    MR_TEST_ASSERT_EQ_INT(mr_can_send(&drv, &frame), 1);
    MR_TEST_EXPECT_EQ_INT(mr_can_recv(&drv, &rx), 0);
    MR_TEST_ASSERT_EQ_INT(mr_sim_can_tx_pop(&drv, &rx), 1);
    MR_TEST_ASSERT_EQ_INT(mr_can_recv(&drv, &rx), 1);
    MR_TEST_EXPECT_EQ_UINT(rx.id, frame.id);
    MR_TEST_EXPECT_EQ_UINT(rx.flags, frame.flags);
    MR_TEST_EXPECT_EQ_UINT(rx.len, frame.len);
    MR_TEST_EXPECT_EQ_UINT(rx.data[63], 0xa5U);
    MR_TEST_EXPECT_EQ_INT(mr_can_del(&drv), 0);
}
#endif /* defined(MR_USE_DRIVER_CAN_FD) */
#endif /* defined(MR_USE_DRIVER_CAN) */

/* ============================ I2C & SPI Tests ============================= */
#if defined(MR_USE_DRIVER_I2C) && defined(MR_USE_DRIVER_SPI)
MR_TEST(win_sim, i2c_and_spi_eeprom) {
    mr_driver_t i2c_drv, spi_drv;
    mr_sim_i2c_t i2c_sim;
    mr_sim_spi_t spi_sim;
    mr_sim_i2c_eeprom_t i2c_ee;
    mr_sim_spi_eeprom_t spi_ee;
    mr_uint8_t ee_mem[256];
    mr_uint8_t wcmd[5] = {0x10, 0xDE, 0xAD, 0xBE, 0xEF};
    mr_uint8_t raddr = 0x10;
    mr_uint8_t rdata[4] = {0};
    mr_i2c_msg_t i2c_wr
        = {.addr = 0x50, .flags = MR_I2C_MSG_WRITE, .buf = wcmd, .len = 5};
    mr_i2c_msg_t i2c_rd[2] = {
        {.addr = 0x50, .flags = MR_I2C_MSG_WRITE, .buf = &raddr, .len = 1},
        {.addr = 0x50,  .flags = MR_I2C_MSG_READ,  .buf = rdata, .len = 4},
    };
    mr_i2c_msg_t i2c_nack
        = {.addr = 0x51, .flags = MR_I2C_MSG_READ, .buf = rdata, .len = 1};
    mr_spi_config_t scfg = {
        .clock_rate = 1000000U,
        .data_bits = 8U,
        .mode = MR_SPI_MODE_0,
        .bit_order = MR_SPI_BIT_ORDER_MSB,
        .role = MR_SPI_ROLE_MASTER,
    };
    mr_uint8_t spi_wren = 0x06U;
    mr_uint8_t spi_wr_hdr[2] = {0x02U, 0x20U};
    mr_uint8_t spi_wr_data[4] = {0x11, 0x22, 0x33, 0x44};
    mr_uint8_t spi_rd_hdr[2] = {0x03U, 0x20U};
    mr_spi_msg_t spi_m_wren = {.tx_buf = &spi_wren, .tx_len = 1};
    mr_spi_msg_t spi_m_wr[2] = {
        { .tx_buf = spi_wr_hdr, .tx_len = 2},
        {.tx_buf = spi_wr_data, .tx_len = 4},
    };
    mr_spi_msg_t spi_m_rd[2] = {
        {.tx_buf = spi_rd_hdr, .tx_len = 2},
        {     .rx_buf = rdata, .rx_len = 4},
    };

    mr_memset(ee_mem, 0xFF, sizeof(ee_mem));
    MR_TEST_ASSERT_EQ_INT(mr_sim_i2c_init(&i2c_drv, &i2c_sim), 0);
    MR_TEST_ASSERT_EQ_INT(mr_sim_i2c_eeprom_attach(&i2c_drv, &i2c_ee, 0x50,
                                                   ee_mem, sizeof(ee_mem), 1U),
                          0);
    MR_TEST_ASSERT_EQ_INT((int)mr_i2c_transfer(&i2c_drv, &i2c_wr, 1U), 1);
    MR_TEST_ASSERT_EQ_INT((int)mr_i2c_transfer(&i2c_drv, i2c_rd, 2U), 2);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(rdata, &wcmd[1], 4U), 0);
    MR_TEST_EXPECT_EQ_UINT(i2c_ee.cursor, 0x14U);
    MR_TEST_EXPECT_EQ_INT(mr_i2c_probe(&i2c_drv, 0x50U, MR_FALSE), 0);
    MR_TEST_EXPECT_EQ_UINT(i2c_ee.cursor, 0x14U);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(&ee_mem[0x10U], &wcmd[1], 4U), 0);
    MR_TEST_EXPECT_EQ_INT(mr_i2c_probe(&i2c_drv, 0x51U, MR_FALSE), -MR_ENOENT);
    MR_TEST_EXPECT_EQ_INT(mr_i2c_probe(&i2c_drv, 0x50U, MR_TRUE), -MR_ENOENT);
    MR_TEST_EXPECT_EQ_INT(mr_i2c_probe(&i2c_drv, 0x80U, MR_FALSE), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(mr_i2c_probe(&i2c_drv, 0x400U, MR_TRUE), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT((int)mr_i2c_transfer(&i2c_drv, &i2c_nack, 1U),
                          -MR_ENOENT);
    mr_driver_shutdown(&i2c_drv);
    mr_i2c_del(&i2c_drv);

    mr_memset(ee_mem, 0xFF, sizeof(ee_mem));
    mr_memset(rdata, 0, sizeof(rdata));
    MR_TEST_ASSERT_EQ_INT(mr_sim_spi_init(&spi_drv, &spi_sim, 4U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_spi_configure(&spi_drv, 0U, &scfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_sim_spi_eeprom_attach(&spi_drv, &spi_ee, 0U,
                                                   ee_mem, sizeof(ee_mem), 1U),
                          0);
    MR_TEST_ASSERT_EQ_INT((int)mr_spi_transfer(&spi_drv, 0U, &spi_m_wren, 1U),
                          1);
    MR_TEST_ASSERT_EQ_INT((int)mr_spi_transfer(&spi_drv, 0U, spi_m_wr, 2U), 2);
    MR_TEST_ASSERT_EQ_INT((int)mr_spi_transfer(&spi_drv, 0U, spi_m_rd, 2U), 2);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(rdata, spi_wr_data, 4U), 0);
    mr_driver_shutdown(&spi_drv);
    mr_spi_del(&spi_drv);
}
#endif /* defined(MR_USE_DRIVER_I2C) && defined(MR_USE_DRIVER_SPI) */
#endif /* defined(MR_USE_TEST) && defined(MR_USE_WIN) */
