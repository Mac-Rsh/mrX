/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_MODULE_XMUX)
#include <mrX/libc/mr_malloc.h>
#include <mrX/libc/mr_string.h>
#include <mrX/modules/xmux/mr_xmux.h>
#if defined(MR_USE_TEST_PTHREAD)
#include <pthread.h>
#endif /* defined(MR_USE_TEST_PTHREAD) */

#define TEST_WIRE_CAP                   (4096U)
#define TEST_RX_CAP                     (1024U)
#define TEST_CH_GDB                     (0U)
#define TEST_CH_SHELL                   (1U)
#define TEST_CH_XTRACE                  (3U)
#define TEST_CH_LOG                     (4U)
#define TEST_CH_USER                    (16U)

typedef struct test_wire {
    mr_uint8_t data[TEST_WIRE_CAP];
    mr_size_t len;
    mr_size_t max_chunk;
    mr_uint32_t eagain_every;
    mr_uint32_t send_calls;
    mr_uint32_t flush_calls;
    mr_uint32_t kick_calls;
    mr_uint32_t flush_eagain_left;
    mr_size_t drained_len;
    mr_bool_t wait_for_drain;
    mr_err_t force_err;
    mr_xmux_t *loopback;
} test_wire_t;

typedef struct test_ch_rx {
    mr_uint8_t buf[TEST_RX_CAP];
    mr_size_t len;
    mr_uint32_t frames;
    mr_xmux_ch_t *reply_ch;
    mr_xmux_t *reply_mux;
    mr_bool_t del_on_rx;
    mr_uint8_t *order_log;
    mr_size_t *order_cnt;
    mr_size_t order_cap;
} test_ch_rx_t;

typedef struct test_default_rx {
    mr_uint8_t last_id;
    mr_uint8_t last[64];
    mr_size_t last_len;
    mr_uint32_t count;
} test_default_rx_t;

static mr_ssize_t test_wire_send(void *priv, const mr_uint8_t *data,
                                 mr_size_t len) {
    test_wire_t *w;
    mr_size_t n;

    w = (test_wire_t *)priv;
    n = len;

    w->send_calls++;
    if (w->force_err != 0) {
        return w->force_err;
    }
    if ((w->eagain_every > 0U) && ((w->send_calls % w->eagain_every) == 1U)) {
        return -MR_EAGAIN;
    }
    if ((w->max_chunk > 0U) && (n > w->max_chunk)) {
        n = w->max_chunk;
    }
    if ((w->len + n) > TEST_WIRE_CAP) {
        return -MR_ENOMEM;
    }

    mr_memcpy(&w->data[w->len], data, n);
    w->len += n;

    if (w->loopback != MR_NULL) {
        mr_xmux_input(w->loopback, data, n);
    }
    return (mr_ssize_t)n;
}

static mr_err_t test_wire_flush(void *priv) {
    test_wire_t *w;

    w = (test_wire_t *)priv;

    w->flush_calls++;
    if (w->force_err != 0) {
        return w->force_err;
    }
    if (w->flush_eagain_left > 0U) {
        w->flush_eagain_left--;
        return -MR_EAGAIN;
    }
    if (w->wait_for_drain && (w->drained_len < w->len)) {
        return -MR_EAGAIN;
    }
    return 0;
}

static void test_wire_kick(void *priv) {
    test_wire_t *w;

    w = (test_wire_t *)priv;

    w->kick_calls++;
}

static const mr_xmux_ops_t test_wire_ops = {
    .send = test_wire_send,
    .flush = test_wire_flush,
    .tx_kick = test_wire_kick,
};

static void test_ch_on_rx(mr_xmux_ch_t *ch, const mr_uint8_t *data,
                          mr_size_t len, void *priv) {
    test_ch_rx_t *rx;

    rx = (test_ch_rx_t *)priv;

    rx->frames++;
    if ((rx->order_log != MR_NULL) && (*rx->order_cnt < rx->order_cap)) {
        rx->order_log[(*rx->order_cnt)++] = MR_XMUX_CH_ID(ch);
    }
    if ((len > 0U) && ((rx->len + len) <= TEST_RX_CAP)) {
        mr_memcpy(&rx->buf[rx->len], data, len);
        rx->len += len;
    }

    if ((rx->reply_ch != MR_NULL) && (rx->reply_mux != MR_NULL)) {
        mr_xmux_ch_write(rx->reply_ch, data, len);
        mr_xmux_tx_poll(rx->reply_mux);
    }
    if (rx->del_on_rx) {
        rx->del_on_rx = MR_FALSE;
        mr_xmux_ch_del(ch);
    }
}

static void test_on_default_rx(mr_xmux_t *mux, mr_uint8_t ch_id,
                               const mr_uint8_t *data, mr_size_t len,
                               void *priv) {
    test_default_rx_t *def;

    def = (test_default_rx_t *)priv;

    MR_IGNORE(mux);
    def->count++;
    def->last_id = ch_id;
    def->last_len = len;
    if ((len > 0U) && (len <= sizeof(def->last))) {
        mr_memcpy(def->last, data, len);
    }
}

MR_TEST(xmux, lifecycle_and_validation) {
    mr_uint8_t wire_tx[MR_XMUX_TX_BUF_SIZE(64)];
    mr_uint8_t wire_rx[MR_XMUX_RX_BUF_SIZE(64)];
    mr_xmux_ch_config_t ch_cfg;
    mr_uint8_t ch_buf[64];
    mr_xmux_ch_t ch1, ch2;
    mr_xmux_config_t cfg;
    test_wire_t wire;
    mr_xmux_t mux;

    /* Prepare test data */
    cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;

    mr_memset(&wire, 0, sizeof(wire));

    /* Invalid CRC mode */
    cfg.crc = (mr_xmux_crc_t)99;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), -MR_EINVAL);

    /* Mismatched buffer & size */
    cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    cfg.tx_buf = wire_tx;
    cfg.tx_buf_size = 0U;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), -MR_EINVAL);

    /* Init XMux */
    cfg.tx_buf = MR_NULL;
    cfg.tx_buf_size = sizeof(wire_tx);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), -MR_EINVAL);

    /* MTU exceeding tx_buf capacity */
    cfg.tx_buf = wire_tx;
    cfg.tx_buf_size = sizeof(wire_tx);
    cfg.mtu = 128U;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), -MR_EINVAL);

    /* Too-small RX buffer */
    cfg.mtu = 64U;
    cfg.rx_buf = wire_rx;
    cfg.rx_buf_size = 1U;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), -MR_EINVAL);

    /* Valid static init */
    cfg.ops = &test_wire_ops;
    cfg.priv = &wire;
    cfg.rx_buf_size = sizeof(wire_rx);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), 0);

    /* Invalid channel buffer/size mismatch */
    ch_cfg.id = TEST_CH_SHELL;
    ch_cfg.tx_buf = ch_buf;
    ch_cfg.tx_buf_size = 0U;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch1, &ch_cfg), -MR_EINVAL);

    /* Valid channel init & registration */
    ch_cfg.prio = MR_XMUX_PRIO_HIGH;
    ch_cfg.tx_buf_size = sizeof(ch_buf);
    ch_cfg.rx_entry = test_ch_on_rx;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch1, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch2, &ch_cfg), 0);

    /* Register XMux */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch1), 0);
    MR_TEST_ASSERT_EQ_UINT(MR_XMUX_CH_ID(&ch1), TEST_CH_SHELL);
    MR_TEST_ASSERT_EQ_UINT(MR_XMUX_CH_PRIO(&ch1), MR_XMUX_PRIO_HIGH);
    MR_TEST_ASSERT_EQ_PTR(MR_XMUX_CH_OWNER(&ch1), &mux);
    MR_TEST_ASSERT_EQ_PTR(mr_xmux_find(&mux, TEST_CH_SHELL), &ch1);
    MR_TEST_ASSERT_EQ_PTR(mr_xmux_find(&mux, TEST_CH_LOG), MR_NULL);

    /* Duplicate registration & duplicate ID */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch1), -MR_EEXIST);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch2), -MR_EEXIST);

    /* Unregister & write while unregistered */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_unregister(&ch1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_unregister(&ch1), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&ch1, "hi", 2U), -MR_ENODEV);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch2), 0);

    /* Delete mux auto-detaches registered channels */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&mux), 0);
    MR_TEST_ASSERT_EQ_PTR(MR_XMUX_CH_OWNER(&ch2), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch2), 0);
}

MR_TEST(xmux, priority_preemption_and_mtu_slicing) {
    mr_uint8_t buf_gdb[32], buf_shell[32], buf_trace[64], buf_log[64];
    mr_xmux_ch_t ch_log, ch_trace, ch_shell, ch_gdb;
    test_ch_rx_t rx_log, rx_trace, rx_shell, rx_gdb;
    mr_uint8_t wire_tx[MR_XMUX_TX_BUF_SIZE(16)];
    mr_uint8_t wire_rx[MR_XMUX_RX_BUF_SIZE(16)];
    mr_xmux_ch_config_t ch_cfg;
    mr_uint8_t trace_data[32];
    mr_uint8_t log_data[64];
    mr_xmux_config_t cfg;
    mr_uint8_t order[32];
    mr_size_t order_cnt;
    mr_xmux_stats_t st;
    test_wire_t wire;
    mr_xmux_t mux;
    static const mr_uint8_t shell_data[] = "ls -la\n";
    static const mr_uint8_t gdb_data[] = "$g#67";
    mr_size_t i;

    /* Prepare test data */
    cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;
    order_cnt = 0U;

    /* Init test data */
    mr_memset(&wire, 0, sizeof(wire));
    mr_memset(&rx_log, 0, sizeof(rx_log));
    mr_memset(&rx_trace, 0, sizeof(rx_trace));
    mr_memset(&rx_shell, 0, sizeof(rx_shell));
    mr_memset(&rx_gdb, 0, sizeof(rx_gdb));
    for (i = 0U; i < sizeof(log_data); i++) {
        log_data[i] = (mr_uint8_t)('a' + (i % 26U));
    }
    for (i = 0U; i < sizeof(trace_data); i++) {
        trace_data[i] = (mr_uint8_t)(0x10U + i);
    }

    /* Init XMux */
    cfg.ops = &test_wire_ops;
    cfg.priv = &wire;
    cfg.tx_buf = wire_tx;
    cfg.tx_buf_size = sizeof(wire_tx);
    cfg.rx_buf = wire_rx;
    cfg.rx_buf_size = sizeof(wire_rx);
    cfg.mtu = 16U;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), 0);

    /* Register channels in REVERSE priority order to verify sorted insertion */
    rx_log.order_log = order;
    rx_log.order_cnt = &order_cnt;
    rx_log.order_cap = sizeof(order);
    ch_cfg.id = TEST_CH_LOG;
    ch_cfg.prio = MR_XMUX_PRIO_LOW;
    ch_cfg.tx_buf = buf_log;
    ch_cfg.tx_buf_size = sizeof(buf_log);
    ch_cfg.rx_entry = test_ch_on_rx;
    ch_cfg.priv = &rx_log;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch_log, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch_log), 0);

    /* Init XMux channel */
    rx_trace.order_log = order;
    rx_trace.order_cnt = &order_cnt;
    rx_trace.order_cap = sizeof(order);
    ch_cfg.id = TEST_CH_XTRACE;
    ch_cfg.prio = MR_XMUX_PRIO_NORMAL;
    ch_cfg.tx_buf = buf_trace;
    ch_cfg.tx_buf_size = sizeof(buf_trace);
    ch_cfg.priv = &rx_trace;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch_trace, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch_trace), 0);

    rx_shell.order_log = order;
    rx_shell.order_cnt = &order_cnt;
    rx_shell.order_cap = sizeof(order);
    ch_cfg.id = TEST_CH_SHELL;
    ch_cfg.prio = MR_XMUX_PRIO_HIGH;
    ch_cfg.tx_buf = buf_shell;
    ch_cfg.tx_buf_size = sizeof(buf_shell);
    ch_cfg.priv = &rx_shell;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch_shell, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch_shell), 0);

    rx_gdb.order_log = order;
    rx_gdb.order_cnt = &order_cnt;
    rx_gdb.order_cap = sizeof(order);
    ch_cfg.id = TEST_CH_GDB;
    ch_cfg.prio = MR_XMUX_PRIO_CRITICAL;
    ch_cfg.tx_buf = buf_gdb;
    ch_cfg.tx_buf_size = sizeof(buf_gdb);
    ch_cfg.priv = &rx_gdb;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch_gdb, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch_gdb), 0);

    /* Flood Log (64B = 4 slices) + XTrace (32B = 2 slices); verify tx_kick */
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xmux_ch_write(&ch_log, log_data, sizeof(log_data)),
        (int)sizeof(log_data));
    MR_TEST_ASSERT_EQ_UINT(wire.kick_calls, 1U);

    /* Extra write to full Log FIFO drops gracefully without blocking */
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&ch_log, "overflow", 8U), 0);
    MR_TEST_ASSERT_EQ_UINT(MR_XMUX_CH_TX_DROP(&ch_log), 8U);

    /* Write XMux channel */
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xmux_ch_write(&ch_trace, trace_data, sizeof(trace_data)),
        (int)sizeof(trace_data));

    /* Model a UART that can enqueue many frames but has not drained yet. */
    wire.wait_for_drain = MR_TRUE;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), -MR_EAGAIN);
    MR_TEST_ASSERT_EQ_UINT(wire.send_calls, 1U);

    /* Mid-flood: Shell (HIGH) and GDB (CRITICAL) arrive! */
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xmux_ch_write(&ch_shell, shell_data, sizeof(shell_data)),
        (int)sizeof(shell_data));
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xmux_ch_write(&ch_gdb, gdb_data, sizeof(gdb_data)),
        (int)sizeof(gdb_data));

    /* Further polls must not enqueue another frame before TX completion. */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), -MR_EAGAIN);
    MR_TEST_ASSERT_EQ_UINT(wire.send_calls, 1U);

    /* Simulate TX completion one frame at a time. */
    for (mr_uint32_t i = 1U; i < 8U; i++) {
        wire.drained_len = wire.len;
        MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), -MR_EAGAIN);
        MR_TEST_ASSERT_EQ_UINT(wire.send_calls, i + 1U);
    }
    wire.drained_len = wire.len;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_pending(&mux), MR_FALSE);

    /* Returning to idle re-enables the producer wakeup. */
    wire.kick_calls = 0U;

    /* Decode entire wire stream and verify strict preemption order */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&mux, wire.data, wire.len), 0);

    /* Expected frame order:
     * [0] XTRACE (1st 16B slice already in-flight)
     * [1] GDB    (CRITICAL preempts immediately!)
     * [2] SHELL  (HIGH preempts remaining XTRACE & LOG!)
     * [3] XTRACE (2nd 16B slice)
     * [4..7] LOG (4 x 16B slices) */
    MR_TEST_ASSERT_EQ_UINT(order_cnt, 8U);
    MR_TEST_ASSERT_EQ_UINT(order[0], TEST_CH_XTRACE);
    MR_TEST_ASSERT_EQ_UINT(order[1], TEST_CH_GDB);
    MR_TEST_ASSERT_EQ_UINT(order[2], TEST_CH_SHELL);
    MR_TEST_ASSERT_EQ_UINT(order[3], TEST_CH_XTRACE);
    MR_TEST_ASSERT_EQ_UINT(order[4], TEST_CH_LOG);
    MR_TEST_ASSERT_EQ_UINT(order[5], TEST_CH_LOG);
    MR_TEST_ASSERT_EQ_UINT(order[6], TEST_CH_LOG);
    MR_TEST_ASSERT_EQ_UINT(order[7], TEST_CH_LOG);

    /* Verify exact reassembled payloads for all 4 channels */
    MR_TEST_ASSERT_EQ_UINT(rx_gdb.len, sizeof(gdb_data));
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(rx_gdb.buf, gdb_data, sizeof(gdb_data)), 0);
    MR_TEST_ASSERT_EQ_UINT(rx_shell.len, sizeof(shell_data));
    MR_TEST_ASSERT_EQ_INT(
        mr_memcmp(rx_shell.buf, shell_data, sizeof(shell_data)), 0);
    MR_TEST_ASSERT_EQ_UINT(rx_trace.len, sizeof(trace_data));
    MR_TEST_ASSERT_EQ_INT(
        mr_memcmp(rx_trace.buf, trace_data, sizeof(trace_data)), 0);
    MR_TEST_ASSERT_EQ_UINT(rx_log.len, sizeof(log_data));
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(rx_log.buf, log_data, sizeof(log_data)), 0);

    /* Get XMux statistics */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_stats_get(&mux, &st), 0);
    MR_TEST_ASSERT_EQ_UINT(st.tx_drop, 8U);
    MR_TEST_ASSERT_EQ_UINT(st.tx_frames, 8U);

    /* Write XMux channel */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_write(&ch_shell, "x", 1U), 1);
    MR_TEST_ASSERT_EQ_UINT(wire.kick_calls, 1U);

    /* Delete XMux */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch_gdb), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch_shell), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch_trace), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch_log), 0);
}

static mr_err_t test_roundtrip_payload(mr_xmux_crc_t crc_mode,
                                       const mr_uint8_t *payload,
                                       mr_size_t len) {
    static mr_uint8_t wire_tx[MR_XMUX_TX_BUF_SIZE(600)];
    static mr_uint8_t wire_rx[MR_XMUX_RX_BUF_SIZE(600)];
    static mr_uint8_t ch_tx[1024];
    mr_xmux_ch_config_t ch_cfg;
    mr_xmux_config_t cfg;
    test_wire_t wire;
    mr_xmux_ch_t ch;
    test_ch_rx_t rx;
    mr_xmux_t mux;
    mr_err_t ret;
    mr_size_t i;

    cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;
    ret = 0;

    mr_memset(&wire, 0, sizeof(wire));
    mr_memset(&rx, 0, sizeof(rx));

    cfg.ops = &test_wire_ops;
    cfg.priv = &wire;
    cfg.tx_buf = wire_tx;
    cfg.tx_buf_size = sizeof(wire_tx);
    cfg.rx_buf = wire_rx;
    cfg.rx_buf_size = sizeof(wire_rx);
    cfg.mtu = 600U;
    cfg.crc = crc_mode;
    if (mr_xmux_init(&mux, &cfg) != 0) {
        return -1;
    }

    ch_cfg.id = 0x5aU;
    ch_cfg.prio = MR_XMUX_PRIO_NORMAL;
    ch_cfg.tx_buf = ch_tx;
    ch_cfg.tx_buf_size = sizeof(ch_tx);
    ch_cfg.rx_entry = test_ch_on_rx;
    ch_cfg.priv = &rx;
    if ((mr_xmux_ch_init(&ch, &ch_cfg) != 0)
        || (mr_xmux_register(&mux, &ch) != 0)) {
        mr_xmux_del(&mux);
        return -2;
    }

    /* Advance FIFO cursor partway to also exercise two-segment wraparound */
    mr_fifo_write(&ch.tx_fifo, payload, 17U);
    mr_fifo_skip(&ch.tx_fifo, 17U);

    if ((mr_xmux_ch_write(&ch, payload, len) != (mr_ssize_t)len)
        || (mr_xmux_tx_poll(&mux) != 0) || (wire.len < 2U)
        || (wire.data[wire.len - 1U] != MR_XMUX_DELIMITER)) {
        ret = -3;
    }

    for (i = 0U; (ret == 0) && (i < (wire.len - 1U)); i++) {
        if (wire.data[i] == MR_XMUX_DELIMITER) {
            ret = -4;
        }
    }

    if ((ret == 0)
        && ((mr_xmux_input(&mux, wire.data, wire.len) != 0) || (rx.len != len)
            || (mr_memcmp(rx.buf, payload, len) != 0))) {
        ret = -5;
    }

    if ((mr_xmux_ch_del(&ch) != 0) || (mr_xmux_del(&mux) != 0)) {
        return -6;
    }
    return ret;
}

MR_TEST(xmux, cobs_and_crc_modes) {
    static const mr_xmux_crc_t modes[] = {
        MR_XMUX_CRC_NONE,
#if defined(MR_USE_MODULE_XMUX_CRC16)
        MR_XMUX_CRC_16,
#endif /* defined(MR_USE_MODULE_XMUX_CRC16) */
#if defined(MR_USE_MODULE_XMUX_CRC32)
        MR_XMUX_CRC_32,
#endif /* defined(MR_USE_MODULE_XMUX_CRC32) */
    };
    mr_uint8_t buf[520];
    mr_size_t m;
    mr_size_t i;

    /* Check cobs and CRC modes */
    for (m = 0U; m < (sizeof(modes) / sizeof(modes[0])); m++) {
        /* Single zero & all zeros */
        mr_memset(buf, 0x00, 32U);
        MR_TEST_ASSERT_EQ_INT(test_roundtrip_payload(modes[m], buf, 1U), 0);
        MR_TEST_ASSERT_EQ_INT(test_roundtrip_payload(modes[m], buf, 32U), 0);

        /* Non-zero payloads crossing 254-byte COBS block boundaries */
        for (i = 0U; i < sizeof(buf); i++) {
            buf[i] = (mr_uint8_t)((i % 255U) + 1U);
        }
        MR_TEST_ASSERT_EQ_INT(test_roundtrip_payload(modes[m], buf, 252U), 0);
        MR_TEST_ASSERT_EQ_INT(test_roundtrip_payload(modes[m], buf, 253U), 0);
        MR_TEST_ASSERT_EQ_INT(test_roundtrip_payload(modes[m], buf, 254U), 0);
        MR_TEST_ASSERT_EQ_INT(test_roundtrip_payload(modes[m], buf, 255U), 0);
        MR_TEST_ASSERT_EQ_INT(test_roundtrip_payload(modes[m], buf, 512U), 0);

        /* 254 non-zero bytes followed by 0x00 */
        buf[254] = 0x00U;
        MR_TEST_ASSERT_EQ_INT(test_roundtrip_payload(modes[m], buf, 255U), 0);

        /* Full 0x00..0xFF byte range */
        for (i = 0U; i < 256U; i++) {
            buf[i] = (mr_uint8_t)i;
        }
        MR_TEST_ASSERT_EQ_INT(test_roundtrip_payload(modes[m], buf, 256U), 0);
    }
}

MR_TEST(xmux, sticky_and_fragmented_frames) {
    mr_size_t n;
    mr_xmux_ch_t ch_gdb, ch_shell, ch_trace, ch_log;
    test_ch_rx_t rx_gdb, rx_shell, rx_trace, rx_log;
    mr_uint8_t wire_tx[MR_XMUX_TX_BUF_SIZE(64)];
    mr_uint8_t wire_rx[MR_XMUX_RX_BUF_SIZE(64)];
    mr_uint8_t b0[64], b1[64], b2[64], b3[64];
    mr_uint8_t stream[TEST_WIRE_CAP];
    mr_xmux_ch_config_t ch_cfg;
    mr_xmux_config_t cfg;
    mr_size_t stream_len;
    test_wire_t wire;
    mr_xmux_t mux;
    mr_size_t pos;
    static const mr_uint8_t p_gdb[] = "$g#67";
    static const mr_uint8_t p_shell[] = "help\n";
    static const mr_uint8_t p_trace[] = {0x00, 0x01, 0x02, 0x00, 0xff};
    static const mr_uint8_t p_log[] = "[INFO] boot ok\n";
    static const mr_size_t chunks[] = {1U, 2U, 3U, 5U, 1U, 7U, 4U, 11U};
    mr_size_t ci;

    /* Prepare test data */
    cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;
    stream_len = 0U;

    /* Init test data */
    mr_memset(&wire, 0, sizeof(wire));
    mr_memset(&rx_gdb, 0, sizeof(rx_gdb));
    mr_memset(&rx_shell, 0, sizeof(rx_shell));
    mr_memset(&rx_trace, 0, sizeof(rx_trace));
    mr_memset(&rx_log, 0, sizeof(rx_log));

    /* Init XMux */
    cfg.ops = &test_wire_ops;
    cfg.priv = &wire;
    cfg.tx_buf = wire_tx;
    cfg.tx_buf_size = sizeof(wire_tx);
    cfg.rx_buf = wire_rx;
    cfg.rx_buf_size = sizeof(wire_rx);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), 0);

    /* Init XMux channel */
    ch_cfg.rx_entry = test_ch_on_rx;
    ch_cfg.id = TEST_CH_GDB;
    ch_cfg.prio = MR_XMUX_PRIO_CRITICAL;
    ch_cfg.tx_buf = b0;
    ch_cfg.tx_buf_size = sizeof(b0);
    ch_cfg.priv = &rx_gdb;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch_gdb, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch_gdb), 0);

    ch_cfg.id = TEST_CH_SHELL;
    ch_cfg.prio = MR_XMUX_PRIO_HIGH;
    ch_cfg.tx_buf = b1;
    ch_cfg.tx_buf_size = sizeof(b1);
    ch_cfg.priv = &rx_shell;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch_shell, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch_shell), 0);

    ch_cfg.id = TEST_CH_XTRACE;
    ch_cfg.prio = MR_XMUX_PRIO_NORMAL;
    ch_cfg.tx_buf = b2;
    ch_cfg.tx_buf_size = sizeof(b2);
    ch_cfg.priv = &rx_trace;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch_trace, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch_trace), 0);

    ch_cfg.id = TEST_CH_LOG;
    ch_cfg.prio = MR_XMUX_PRIO_LOW;
    ch_cfg.tx_buf = b3;
    ch_cfg.tx_buf_size = sizeof(b3);
    ch_cfg.priv = &rx_log;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch_log, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch_log), 0);

    /* Write XMux channel */
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&ch_gdb, p_gdb, sizeof(p_gdb)),
                          (int)sizeof(p_gdb));
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xmux_ch_write(&ch_shell, p_shell, sizeof(p_shell)),
        (int)sizeof(p_shell));
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xmux_ch_write(&ch_trace, p_trace, sizeof(p_trace)),
        (int)sizeof(p_trace));
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&ch_log, p_log, sizeof(p_log)),
                          (int)sizeof(p_log));
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), 0);

    /* Build sticky stream with extra idle 0x00 delimiters */
    stream[stream_len++] = 0x00U;
    stream[stream_len++] = 0x00U;
    mr_memcpy(&stream[stream_len], wire.data, wire.len);
    stream_len += wire.len;
    stream[stream_len++] = 0x00U;

    /* 1. Sticky packet: all 4 frames in one input call */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&mux, stream, stream_len), 0);
    MR_TEST_ASSERT_EQ_UINT(rx_gdb.frames, 1U);
    MR_TEST_ASSERT_EQ_UINT(rx_shell.frames, 1U);
    MR_TEST_ASSERT_EQ_UINT(rx_trace.frames, 1U);
    MR_TEST_ASSERT_EQ_UINT(rx_log.frames, 1U);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(rx_gdb.buf, p_gdb, sizeof(p_gdb)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(rx_shell.buf, p_shell, sizeof(p_shell)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(rx_trace.buf, p_trace, sizeof(p_trace)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(rx_log.buf, p_log, sizeof(p_log)), 0);

    /* 2. Fragmented packet: 1 byte at a time */
    for (pos = 0U; pos < stream_len; pos++) {
        MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&mux, &stream[pos], 1U), 0);
    }
    MR_TEST_ASSERT_EQ_UINT(rx_gdb.frames, 2U);
    MR_TEST_ASSERT_EQ_UINT(rx_shell.frames, 2U);
    MR_TEST_ASSERT_EQ_UINT(rx_trace.frames, 2U);
    MR_TEST_ASSERT_EQ_UINT(rx_log.frames, 2U);

    /* 3. Irregular chunk fragmentation across frame boundaries */
    pos = 0U;
    ci = 0U;
    while (pos < stream_len) {
        n = chunks[ci % (sizeof(chunks) / sizeof(chunks[0]))];
        if (n > (stream_len - pos)) {
            n = stream_len - pos;
        }
        MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&mux, &stream[pos], n), 0);
        pos += n;
        ci++;
    }
    MR_TEST_ASSERT_EQ_UINT(rx_gdb.frames, 3U);
    MR_TEST_ASSERT_EQ_UINT(rx_shell.frames, 3U);
    MR_TEST_ASSERT_EQ_UINT(rx_trace.frames, 3U);
    MR_TEST_ASSERT_EQ_UINT(rx_log.frames, 3U);

    /* Delete XMux */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch_gdb), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch_shell), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch_trace), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch_log), 0);
}

MR_TEST(xmux, error_recovery_and_resync) {
    mr_uint8_t wire_tx[MR_XMUX_TX_BUF_SIZE(64)];
    mr_uint8_t wire_rx[MR_XMUX_RX_BUF_SIZE(16)];
    mr_uint8_t ch_tx_buf[64], ch_drop_buf[32];
    mr_xmux_ch_t tx_ch, tx_drop_ch, rx_ch;
    mr_xmux_ch_config_t ch_cfg;
    mr_uint8_t big_payload[48];
    mr_uint8_t good_frame[64];
    mr_xmux_t tx_mux, rx_mux;
    test_default_rx_t def_rx;
    mr_uint8_t bad_frame[64];
    mr_xmux_config_t tx_cfg;
    mr_xmux_config_t rx_cfg;
    mr_xmux_stats_t st;
    mr_size_t good_len;
    test_wire_t wire;
    test_ch_rx_t rx;
    static const mr_uint8_t truncated_cobs[] = {0x05, 0xaa, 0xbb, 0x00};
    static const mr_uint8_t bad_flags_cobs[]
        = {0x05, 0x01, 0x80, 0xaa, 0xbb, 0x00};

    /* Prepare test data */
    tx_cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    rx_cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&wire, 0, sizeof(wire));
    mr_memset(&rx, 0, sizeof(rx));
    mr_memset(&def_rx, 0, sizeof(def_rx));
    mr_memset(big_payload, 0x33, sizeof(big_payload));

    /* Init XMux */
    tx_cfg.ops = &test_wire_ops;
    tx_cfg.priv = &wire;
    tx_cfg.tx_buf = wire_tx;
    tx_cfg.tx_buf_size = sizeof(wire_tx);
    tx_cfg.mtu = 64U;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&tx_mux, &tx_cfg), 0);

    /* Init XMux channel */
    ch_cfg.id = TEST_CH_SHELL;
    ch_cfg.tx_buf = ch_tx_buf;
    ch_cfg.tx_buf_size = sizeof(ch_tx_buf);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&tx_ch, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&tx_mux, &tx_ch), 0);

    ch_cfg.id = 0x77U;
    ch_cfg.tx_buf = ch_drop_buf;
    ch_cfg.tx_buf_size = sizeof(ch_drop_buf);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&tx_drop_ch, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&tx_mux, &tx_drop_ch), 0);

    /* Init XMux */
    rx_cfg.rx_buf = wire_rx;
    rx_cfg.rx_buf_size = sizeof(wire_rx);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&rx_mux, &rx_cfg), 0);

    /* Init XMux channel */
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;
    ch_cfg.id = TEST_CH_SHELL;
    ch_cfg.rx_entry = test_ch_on_rx;
    ch_cfg.priv = &rx;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&rx_ch, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&rx_mux, &rx_ch), 0);

    /* Generate a valid reference frame */
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&tx_ch, "hello", 5U), 5);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&tx_mux), 0);
    good_len = wire.len;
    mr_memcpy(good_frame, wire.data, good_len);

    /* 1. Truncated COBS frame followed immediately by valid frame */
    MR_TEST_ASSERT_EQ_INT(
        mr_xmux_input(&rx_mux, truncated_cobs, sizeof(truncated_cobs)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&rx_mux, good_frame, good_len), 0);
    MR_TEST_ASSERT_EQ_UINT(rx.frames, 1U);

    /* 2. Corrupt CRC (bit flip in payload) followed by valid frame */
    if (rx_cfg.crc != MR_XMUX_CRC_NONE) {
        mr_memcpy(bad_frame, good_frame, good_len);
        bad_frame[3] ^= 0x01U;
        MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&rx_mux, bad_frame, good_len), 0);
    }
    MR_TEST_ASSERT_EQ_UINT(rx.frames, 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&rx_mux, good_frame, good_len), 0);
    MR_TEST_ASSERT_EQ_UINT(rx.frames, 2U);

    /* 3. Reserved header flag bits set */
    MR_TEST_ASSERT_EQ_INT(
        mr_xmux_input(&rx_mux, bad_flags_cobs, sizeof(bad_flags_cobs)), 0);
    MR_TEST_ASSERT_EQ_UINT(rx.frames, 2U);

    /* 4. Oversized frame exceeding rx_buf (16B cap) then valid frame */
    wire.len = 0U;
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xmux_ch_write(&tx_ch, big_payload, sizeof(big_payload)),
        (int)sizeof(big_payload));
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&tx_mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&rx_mux, wire.data, wire.len), 0);
    MR_TEST_ASSERT_EQ_UINT(rx.frames, 2U);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&rx_mux, good_frame, good_len), 0);
    MR_TEST_ASSERT_EQ_UINT(rx.frames, 3U);

    /* 5. Unregistered channel drops when rx_default == MR_NULL */
    wire.len = 0U;
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&tx_drop_ch, "drop", 4U), 4);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&tx_mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&rx_mux, wire.data, wire.len), 0);

    /* Get XMux statistics */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_stats_get(&rx_mux, &st), 0);
    MR_TEST_ASSERT_EQ_UINT(st.rx_frames, 4U);
    MR_TEST_ASSERT_EQ_UINT(st.rx_frame_err, 2U);
    MR_TEST_ASSERT_EQ_UINT(st.rx_crc_err, rx_cfg.crc != MR_XMUX_CRC_NONE);
    MR_TEST_ASSERT_EQ_UINT(st.rx_overflow, 1U);
    MR_TEST_ASSERT_EQ_UINT(st.rx_drop, 1U);

    /* 6. Partial frame discarded by mr_xmux_rx_reset() */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&rx_mux, good_frame, good_len - 2U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_rx_reset(&rx_mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&rx_mux, good_frame, good_len), 0);
    MR_TEST_ASSERT_EQ_UINT(rx.frames, 4U);

    /* 7. Fallback rx_default callback for unregistered channels */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&rx_ch), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&rx_mux), 0);

    /* Init XMux */
    rx_cfg.rx_default = test_on_default_rx;
    rx_cfg.priv = &def_rx;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&rx_mux, &rx_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&rx_mux, wire.data, wire.len), 0);
    MR_TEST_ASSERT_EQ_UINT(def_rx.count, 1U);
    MR_TEST_ASSERT_EQ_UINT(def_rx.last_id, 0x77U);
    MR_TEST_ASSERT_EQ_UINT(def_rx.last_len, 4U);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(def_rx.last, "drop", 4U), 0);

    /* Delete XMux */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&rx_mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&tx_mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&tx_ch), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&tx_drop_ch), 0);
}

MR_TEST(xmux, eagain_resume_and_partial_send) {
    mr_uint8_t wire_tx[MR_XMUX_TX_BUF_SIZE(32)];
    mr_uint8_t wire_rx[MR_XMUX_RX_BUF_SIZE(32)];
    mr_xmux_ch_config_t ch_cfg;
    mr_uint8_t ch_buf[64];
    mr_xmux_config_t cfg;
    mr_xmux_stats_t st;
    mr_uint32_t guard;
    test_wire_t wire;
    mr_xmux_ch_t ch;
    test_ch_rx_t rx;
    mr_xmux_t mux;
    mr_err_t ret;
    static const mr_uint8_t msg1[] = "resume-after-eagain!";
    static const mr_uint8_t msg2[] = "second-frame";

    /* Prepare test data */
    cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;
    guard = 0U;

    /* Init test data */
    mr_memset(&wire, 0, sizeof(wire));
    mr_memset(&rx, 0, sizeof(rx));

    /* Accept only 2 bytes per call and return -MR_EAGAIN every 2nd call */
    wire.max_chunk = 2U;
    wire.eagain_every = 2U;
    wire.flush_eagain_left = 1U;

    /* Init XMux */
    cfg.ops = &test_wire_ops;
    cfg.priv = &wire;
    cfg.tx_buf = wire_tx;
    cfg.tx_buf_size = sizeof(wire_tx);
    cfg.rx_buf = wire_rx;
    cfg.rx_buf_size = sizeof(wire_rx);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), 0);

    /* Init XMux channel */
    ch_cfg.id = TEST_CH_LOG;
    ch_cfg.tx_buf = ch_buf;
    ch_cfg.tx_buf_size = sizeof(ch_buf);
    ch_cfg.rx_entry = test_ch_on_rx;
    ch_cfg.priv = &rx;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch), 0);

    /* Write msg1, poll hits -MR_EAGAIN */
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&ch, msg1, sizeof(msg1)),
                          (int)sizeof(msg1));
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_pending(&mux), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), -MR_EAGAIN);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_pending(&mux), MR_TRUE);

    /* Resume with mr_xmux_tx_poll() until drained */
    do {
        ret = mr_xmux_tx_poll(&mux);
        guard++;
    } while ((ret == -MR_EAGAIN) && (guard < 128U));
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_pending(&mux), MR_FALSE);

    /* Verify wire output decodes to msg1 cleanly */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&mux, wire.data, wire.len), 0);
    MR_TEST_ASSERT_EQ_UINT(rx.len, sizeof(msg1));
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(rx.buf, msg1, sizeof(msg1)), 0);

    /* Get XMux statistics */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_stats_get(&mux, &st), 0);
    MR_TEST_ASSERT_EQ_UINT(st.tx_frames, 1U);
    MR_TEST_ASSERT_EQ_UINT(st.tx_bytes, sizeof(msg1));
    MR_TEST_ASSERT_GT_UINT(st.tx_eagain, 0U);
    MR_TEST_ASSERT_EQ_UINT(st.tx_err, 0U);

    /* Hard transport error clears in-flight wire state */
    wire.force_err = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&ch, msg2, sizeof(msg2)),
                          (int)sizeof(msg2));
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_pending(&mux), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_stats_get(&mux, &st), 0);
    MR_TEST_ASSERT_EQ_UINT(st.tx_err, 1U);

    /* tx_reset discards pending wire + channel FIFO data */
    wire.force_err = 0;
    wire.len = 0U;
    wire.send_calls = 0U;
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&ch, msg1, sizeof(msg1)),
                          (int)sizeof(msg1));
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), -MR_EAGAIN);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_reset(&mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_pending(&mux), MR_FALSE);
    MR_TEST_ASSERT_EQ_UINT(mr_xmux_ch_tx_pending(&ch), 0U);

    /* Delete XMux */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch), 0);
}

MR_TEST(xmux, tx_resync_after_partial_frame) {
    mr_uint8_t wire_tx[MR_XMUX_TX_BUF_SIZE(16)];
    mr_uint8_t wire_rx[MR_XMUX_RX_BUF_SIZE(16)];
    mr_xmux_ch_config_t ch_cfg;
    mr_uint8_t ch_buf[16];
    mr_xmux_config_t cfg;
    mr_xmux_stats_t st;
    unsigned int mode;
    test_wire_t wire;
    mr_xmux_ch_t ch;
    test_ch_rx_t rx;
    mr_xmux_t mux;

    /* Prepare test data */
    cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&wire, 0, sizeof(wire));
    mr_memset(&rx, 0, sizeof(rx));
    cfg.ops = &test_wire_ops;
    cfg.priv = &wire;
    cfg.tx_buf = wire_tx;
    cfg.tx_buf_size = sizeof(wire_tx);
    cfg.rx_buf = wire_rx;
    cfg.rx_buf_size = sizeof(wire_rx);
    cfg.crc = MR_XMUX_CRC_NONE;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), 0);

    /* Init XMux channel */
    ch_cfg.id = TEST_CH_SHELL;
    ch_cfg.tx_buf = ch_buf;
    ch_cfg.tx_buf_size = sizeof(ch_buf);
    ch_cfg.rx_entry = test_ch_on_rx;
    ch_cfg.priv = &rx;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch), 0);

    /* Write test data */
    for (mode = 0U; mode < 2U; mode++) {
        wire.len = 0U;
        wire.max_chunk = 1U;
        wire.eagain_every = 3U;
        wire.send_calls = 2U;
        MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_write(&ch, "old", 3U), 3);
        MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), -MR_EAGAIN);
        MR_TEST_ASSERT_EQ_UINT(wire.len, 1U);

        if (mode == 0U) {
            wire.force_err = -MR_EIO;
            MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), -MR_EIO);
            wire.force_err = 0;
        } else {
            MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_reset(&mux), 0);
        }
        MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_pending(&mux), MR_TRUE);

        MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_write(&ch, "new", 3U), 3);
        wire.max_chunk = 0U;
        wire.eagain_every = 0U;
        MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), 0);
        MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_pending(&mux), MR_FALSE);
        MR_TEST_ASSERT_EQ_UINT(wire.data[1], MR_XMUX_DELIMITER);
        MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&mux, wire.data, wire.len), 0);
        MR_TEST_ASSERT_EQ_UINT(rx.frames, mode + 1U);
    }

    /* Check data contents */
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(rx.buf, "newnew", 6U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_stats_get(&mux, &st), 0);
    MR_TEST_ASSERT_EQ_UINT(st.tx_frames, 2U);
    MR_TEST_ASSERT_EQ_UINT(st.tx_bytes, 6U);
    MR_TEST_ASSERT_EQ_UINT(st.tx_err, 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch), 0);
}

MR_TEST(xmux, bidirectional_and_reentrant_callback) {
    mr_uint8_t tx_a[MR_XMUX_TX_BUF_SIZE(64)], rx_a[MR_XMUX_RX_BUF_SIZE(64)];
    mr_uint8_t tx_b[MR_XMUX_TX_BUF_SIZE(64)], rx_b[MR_XMUX_RX_BUF_SIZE(64)];
    mr_uint8_t b_sh_a[64], b_sh_b[64], b_one_a[32];
    test_ch_rx_t rx_sh_a, rx_sh_b, rx_one_b;
    mr_xmux_ch_t sh_a, sh_b, one_a, one_b;
    test_wire_t wire_ab, wire_ba;
    mr_xmux_ch_config_t ch_cfg;
    mr_xmux_config_t cfg_a;
    mr_xmux_config_t cfg_b;
    mr_xmux_t mux_a, mux_b;

    /* Prepare test data */
    cfg_a = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    cfg_b = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&wire_ab, 0, sizeof(wire_ab));
    mr_memset(&wire_ba, 0, sizeof(wire_ba));
    mr_memset(&rx_sh_a, 0, sizeof(rx_sh_a));
    mr_memset(&rx_sh_b, 0, sizeof(rx_sh_b));
    mr_memset(&rx_one_b, 0, sizeof(rx_one_b));

    /* Prepare test data */
    wire_ab.loopback = &mux_b;
    wire_ba.loopback = &mux_a;

    /* Init XMux */
    cfg_a.ops = &test_wire_ops;
    cfg_a.priv = &wire_ab;
    cfg_a.tx_buf = tx_a;
    cfg_a.tx_buf_size = sizeof(tx_a);
    cfg_a.rx_buf = rx_a;
    cfg_a.rx_buf_size = sizeof(rx_a);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux_a, &cfg_a), 0);

    cfg_b.ops = &test_wire_ops;
    cfg_b.priv = &wire_ba;
    cfg_b.tx_buf = tx_b;
    cfg_b.tx_buf_size = sizeof(tx_b);
    cfg_b.rx_buf = rx_b;
    cfg_b.rx_buf_size = sizeof(rx_b);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux_b, &cfg_b), 0);

    /* Init XMux channel */
    ch_cfg.id = TEST_CH_SHELL;
    ch_cfg.prio = MR_XMUX_PRIO_HIGH;
    ch_cfg.tx_buf = b_sh_a;
    ch_cfg.tx_buf_size = sizeof(b_sh_a);
    ch_cfg.rx_entry = test_ch_on_rx;
    ch_cfg.priv = &rx_sh_a;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&sh_a, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux_a, &sh_a), 0);

    /* Endpoint B echoes Shell input directly inside rx_entry */
    rx_sh_b.reply_ch = &sh_b;
    rx_sh_b.reply_mux = &mux_b;
    ch_cfg.tx_buf = b_sh_b;
    ch_cfg.tx_buf_size = sizeof(b_sh_b);
    ch_cfg.priv = &rx_sh_b;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&sh_b, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux_b, &sh_b), 0);

    /* Self-deleting channel inside rx_entry */
    ch_cfg.id = TEST_CH_USER;
    ch_cfg.tx_buf = b_one_a;
    ch_cfg.tx_buf_size = sizeof(b_one_a);
    ch_cfg.rx_entry = MR_NULL;
    ch_cfg.priv = MR_NULL;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&one_a, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux_a, &one_a), 0);

    /* Init XMux channel */
    rx_one_b.del_on_rx = MR_TRUE;
    ch_cfg.tx_buf = MR_NULL;
    ch_cfg.tx_buf_size = 0U;
    ch_cfg.rx_entry = test_ch_on_rx;
    ch_cfg.priv = &rx_one_b;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&one_b, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux_b, &one_b), 0);

    /* A writes -> B receives and immediately echoes back to A */
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&sh_a, "ping", 4U), 4);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux_a), 0);
    MR_TEST_ASSERT_EQ_UINT(rx_sh_b.len, 4U);
    MR_TEST_ASSERT_EQ_UINT(rx_sh_a.len, 4U);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(rx_sh_a.buf, "ping", 4U), 0);

    /* Self-deleting channel */
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&one_a, "bye", 3U), 3);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux_a), 0);
    MR_TEST_ASSERT_EQ_UINT(rx_one_b.len, 3U);
    MR_TEST_ASSERT_EQ_PTR(mr_xmux_find(&mux_b, TEST_CH_USER), MR_NULL);

    /* Delete XMux */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&mux_a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&mux_b), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&sh_a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&sh_b), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&one_a), 0);
}

MR_TEST(xmux, zero_heap_static_operation) {
    mr_uint8_t wire_tx[MR_XMUX_TX_BUF_SIZE(32)];
    mr_uint8_t wire_rx[MR_XMUX_RX_BUF_SIZE(32)];
    mr_xmux_ch_config_t ch_cfg;
    mr_uint8_t ch_buf[64];
    mr_xmux_config_t cfg;
    test_wire_t wire;
    mr_xmux_ch_t ch;
    test_ch_rx_t rx;
    mr_xmux_t mux;

    /* Prepare test data */
    cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;

#if defined(MR_USE_MALLOC) && !defined(MR_USE_MALLOC_STD)
    mr_heap_info_t before;
    mr_heap_info_t after;
#endif /* defined(MR_USE_MALLOC) && !defined(MR_USE_MALLOC_STD) */

    mr_memset(&wire, 0, sizeof(wire));
    mr_memset(&rx, 0, sizeof(rx));

#if defined(MR_USE_MALLOC) && !defined(MR_USE_MALLOC_STD)
    /* Check heap information */
    before = mr_heap_information(MR_TRUE);
#endif /* defined(MR_USE_MALLOC) && !defined(MR_USE_MALLOC_STD) */

    cfg.ops = &test_wire_ops;
    cfg.priv = &wire;
    cfg.tx_buf = wire_tx;
    cfg.tx_buf_size = sizeof(wire_tx);
    cfg.rx_buf = wire_rx;
    cfg.rx_buf_size = sizeof(wire_rx);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), 0);

    /* Init XMux channel */
    ch_cfg.id = TEST_CH_XTRACE;
    ch_cfg.tx_buf = ch_buf;
    ch_cfg.tx_buf_size = sizeof(ch_buf);
    ch_cfg.rx_entry = test_ch_on_rx;
    ch_cfg.priv = &rx;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&ch, &ch_cfg), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &ch), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_xmux_ch_write(&ch, "zero-heap", 9U), 9);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&mux, wire.data, wire.len), 0);
    MR_TEST_ASSERT_EQ_UINT(rx.len, 9U);

    /* Delete XMux instance */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&mux), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&ch), 0);

#if defined(MR_USE_MALLOC) && !defined(MR_USE_MALLOC_STD)
    /* Check heap information */
    after = mr_heap_information(MR_TRUE);
    MR_TEST_ASSERT_EQ_UINT(after.used_bytes, before.used_bytes);
#endif /* defined(MR_USE_MALLOC) && !defined(MR_USE_MALLOC_STD) */
}

#if defined(MR_USE_TEST_PTHREAD)
#define TEST_MT_THREADS                 (4U)
#define TEST_MT_WRITES_PER_THREAD       (64U)
#define TEST_MT_BYTES_PER_WRITE         (8U)
#define TEST_MT_PIPE_CAP                (32768U)

typedef struct test_mt_pipe {
    pthread_mutex_t lock;
    mr_uint8_t buf[TEST_MT_PIPE_CAP];
    mr_size_t len;
} test_mt_pipe_t;

typedef struct test_mt_worker_arg {
    mr_xmux_t *mux;
    mr_xmux_ch_t *ch;
    mr_uint8_t ch_id;
    mr_err_t err;
} test_mt_worker_arg_t;

typedef struct test_mt_ch_stat {
    mr_uint32_t bytes;
    mr_uint32_t bad;
    mr_uint8_t expected_ch;
} test_mt_ch_stat_t;

static mr_ssize_t test_mt_pipe_send(void *priv, const mr_uint8_t *data,
                                    mr_size_t len) {
    test_mt_pipe_t *p;

    p = (test_mt_pipe_t *)priv;

    pthread_mutex_lock(&p->lock);
    if ((p->len + len) > TEST_MT_PIPE_CAP) {
        pthread_mutex_unlock(&p->lock);
        return -MR_ENOMEM;
    }
    mr_memcpy(&p->buf[p->len], data, len);
    p->len += len;
    pthread_mutex_unlock(&p->lock);
    return (mr_ssize_t)len;
}

static const mr_xmux_ops_t test_mt_ops = {
    .send = test_mt_pipe_send,
    .flush = MR_NULL,
    .tx_kick = MR_NULL,
};

static void test_mt_on_rx(mr_xmux_ch_t *ch, const mr_uint8_t *data,
                          mr_size_t len, void *priv) {
    test_mt_ch_stat_t *st;
    mr_size_t i;

    st = (test_mt_ch_stat_t *)priv;

    MR_IGNORE(ch);
    for (i = 0U; i < len; i++) {
        if (data[i] != (mr_uint8_t)(0x40U + st->expected_ch)) {
            st->bad++;
        } else {
            st->bytes++;
        }
    }
}

static void *test_mt_sender_thread(void *arg) {
    mr_size_t off;
    mr_ssize_t n;
    mr_uint8_t payload[TEST_MT_BYTES_PER_WRITE];
    test_mt_worker_arg_t *w;
    mr_uint32_t i;

    w = (test_mt_worker_arg_t *)arg;

    mr_memset(payload, (int)(0x40U + w->ch_id), sizeof(payload));
    for (i = 0U; i < TEST_MT_WRITES_PER_THREAD; i++) {
        off = 0U;

        while (off < sizeof(payload)) {
            n = mr_xmux_ch_write(w->ch, &payload[off], sizeof(payload) - off);
            if (n < 0) {
                w->err = (mr_err_t)n;
                return MR_NULL;
            }
            off += (mr_size_t)n;
            mr_xmux_tx_poll(w->mux);
        }
    }
    w->err = 0;
    return MR_NULL;
}

MR_TEST(xmux, mt_concurrent_channels) {
    mr_uint8_t wire_tx[MR_XMUX_TX_BUF_SIZE(32)];
    mr_uint8_t wire_rx[MR_XMUX_RX_BUF_SIZE(32)];
    test_mt_worker_arg_t args[TEST_MT_THREADS];
    mr_uint8_t ch_bufs[TEST_MT_THREADS][256];
    test_mt_ch_stat_t stats[TEST_MT_THREADS];
    pthread_t threads[TEST_MT_THREADS];
    mr_xmux_ch_t chs[TEST_MT_THREADS];
    mr_xmux_ch_config_t ch_cfg;
    mr_xmux_config_t cfg;
    test_mt_pipe_t pipe;
    mr_xmux_t mux;
    mr_uint32_t i;

    /* Prepare test data */
    cfg = (mr_xmux_config_t)MR_XMUX_CONFIG_DEFAULT;
    ch_cfg = (mr_xmux_ch_config_t)MR_XMUX_CH_CONFIG_DEFAULT;

    /* Init test data */
    mr_memset(&pipe, 0, sizeof(pipe));
    pthread_mutex_init(&pipe.lock, MR_NULL);

    /* Init XMux */
    cfg.ops = &test_mt_ops;
    cfg.priv = &pipe;
    cfg.tx_buf = wire_tx;
    cfg.tx_buf_size = sizeof(wire_tx);
    cfg.rx_buf = wire_rx;
    cfg.rx_buf_size = sizeof(wire_rx);
    cfg.mtu = 32U;
    MR_TEST_ASSERT_EQ_INT(mr_xmux_init(&mux, &cfg), 0);

    /* Check concurrent channels */
    for (i = 0U; i < TEST_MT_THREADS; i++) {
        mr_memset(&stats[i], 0, sizeof(stats[i]));
        stats[i].expected_ch = (mr_uint8_t)i;
        ch_cfg.id = (mr_uint8_t)i;
        ch_cfg.prio = (mr_uint8_t)i;
        ch_cfg.tx_buf = ch_bufs[i];
        ch_cfg.tx_buf_size = sizeof(ch_bufs[i]);
        ch_cfg.rx_entry = test_mt_on_rx;
        ch_cfg.priv = &stats[i];
        MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_init(&chs[i], &ch_cfg), 0);
        MR_TEST_ASSERT_EQ_INT(mr_xmux_register(&mux, &chs[i]), 0);
    }

    /* Start worker threads */
    for (i = 0U; i < TEST_MT_THREADS; i++) {
        args[i].mux = &mux;
        args[i].ch = &chs[i];
        args[i].ch_id = (mr_uint8_t)i;
        args[i].err = 0;
        MR_TEST_ASSERT_EQ_INT(pthread_create(&threads[i], MR_NULL,
                                             test_mt_sender_thread, &args[i]),
                              0);
    }
    for (i = 0U; i < TEST_MT_THREADS; i++) {
        pthread_join(threads[i], MR_NULL);
        MR_TEST_ASSERT_EQ_INT(args[i].err, 0);
    }

    /* Final drain in case last producer saw -MR_EBUSY on poll */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_tx_poll(&mux), 0);

    /* Decode the multiplexed byte stream and verify zero corruption */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_input(&mux, pipe.buf, pipe.len), 0);
    for (i = 0U; i < TEST_MT_THREADS; i++) {
        MR_TEST_ASSERT_EQ_UINT(stats[i].bad, 0U);
        MR_TEST_ASSERT_EQ_UINT(
            stats[i].bytes, TEST_MT_WRITES_PER_THREAD * TEST_MT_BYTES_PER_WRITE);
        MR_TEST_ASSERT_EQ_INT(mr_xmux_ch_del(&chs[i]), 0);
    }

    /* Check thread operation */
    MR_TEST_ASSERT_EQ_INT(mr_xmux_del(&mux), 0);
    pthread_mutex_destroy(&pipe.lock);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */
#endif /* defined(MR_USE_TEST) && defined(MR_USE_MODULE_XMUX) */
