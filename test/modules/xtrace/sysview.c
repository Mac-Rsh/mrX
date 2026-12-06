/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_MODULE_XTRACE_PROTO_SYSVIEW)
#include <mrX/libc/mr_string.h>
#include <mrX/modules/xtrace/proto/mr_xtrace_sysview.h>

static mr_size_t test_sv_decode_u32(const mr_uint8_t *buf, mr_size_t len,
                                    mr_uint32_t *out) {
    mr_uint32_t val = 0U;
    mr_uint32_t shift = 0U;
    mr_size_t i;

    for (i = 0U; (i < len) && (i < 5U); i++) {
        val |= (mr_uint32_t)(buf[i] & 0x7fU) << shift;
        if ((buf[i] & 0x80U) == 0U) {
            *out = val;
            return i + 1U;
        }
        shift += 7U;
    }
    *out = 0U;
    return 0U;
}

MR_TEST(xtrace_sysview, task_and_isr_events) {
    static const char task_name[] = "worker";
    mr_xtrace_task_info_t info = {
        .id = (mr_uintptr_t)0x1234U,
        .name = task_name,
        .prio = 3U,
    };
    mr_uint8_t buf[256];
    mr_uint32_t evtid, val, prio, delta, ext_len;
    mr_size_t size, pos, n, str_len;
    mr_bool_t running;

    running = mr_xtrace_is_running();
    /* Detach any active background output adapter so FIFO reads are exclusive */
    mr_xtrace_output_unregister();
    mr_xtrace_stop();
    MR_TEST_ASSERT_EQ_INT(mr_xtrace_clear(), 0);
    mr_xtrace_start();

    /* Emit task info, switch, ISR enter/exit, and idle */
    mr_xtrace_task_info(MR_NULL);
    mr_xtrace_task_info(&info);
    mr_xtrace_task_switch(info.id);
    mr_xtrace_isr_enter(7U);
    mr_xtrace_isr_exit();
    mr_xtrace_idle();

    mr_xtrace_stop();
    size = mr_xtrace_read(buf, sizeof(buf));
    MR_TEST_EXPECT_EQ_INT(mr_xtrace_clear(), 0);
    if (running) {
        mr_xtrace_start();
    }

    /* Skip 10-byte sync */
    MR_TEST_ASSERT_EQ_INT(size > MR_SYSVIEW_SYNC_LEN, MR_TRUE);
    pos = MR_SYSVIEW_SYNC_LEN;

    /* Skip TRACE_START (ID 10 + delta) */
    n = test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_ASSERT_EQ_UINT(evtid, MR_SYSVIEW_ID_START);
    pos += n;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* Skip INIT (ID 24 + ext_len + payload + delta) */
    n = test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_ASSERT_EQ_UINT(evtid, MR_SYSVIEW_ID_INIT);
    pos += n;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &ext_len);
    pos += ext_len;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* Skip SYSDESC (ID 14 + str_len + str + delta) */
    n = test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_ASSERT_EQ_UINT(evtid, MR_SYSVIEW_ID_SYSDESC);
    pos += n;
    str_len = buf[pos++];
    pos += str_len;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 1. TASK_INFO (ID 9) */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_TASK_INFO);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &val);
    MR_TEST_EXPECT_EQ_UINT(val, 0x1234U);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &prio);
    MR_TEST_EXPECT_EQ_UINT(prio, 3U);
    str_len = buf[pos++];
    MR_TEST_EXPECT_EQ_UINT(str_len, sizeof(task_name) - 1U);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(&buf[pos], task_name, str_len), 0);
    pos += str_len;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 2. TASK_START_EXEC (ID 4) */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_TASK_START_EXEC);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &val);
    MR_TEST_EXPECT_EQ_UINT(val, 0x1234U);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 3. ISR_ENTER (ID 2) */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_ISR_ENTER);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &val);
    MR_TEST_EXPECT_EQ_UINT(val, 7U);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 4. ISR_EXIT (ID 3) */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_ISR_EXIT);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 5. IDLE (ID 17) */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_IDLE);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 6. TRACE_STOP (ID 11) */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_STOP);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    MR_TEST_ASSERT_EQ_UINT(pos, size);
}

MR_TEST(xtrace_sysview, task_info_bounds_and_ram_base) {
    static const char long_name[]
        = "0123456789abcdef0123456789abcdef_extra";
    mr_xtrace_sysinfo_t sysinfo = {
        .ram_base = (mr_uintptr_t)0x20000000U,
    };
    mr_xtrace_task_info_t null_name_info = {
        .id = (mr_uintptr_t)0x20000100U,
        .name = MR_NULL,
        .prio = 1U,
    };
    mr_xtrace_task_info_t long_name_info = {
        .id = (mr_uintptr_t)0x20000200U,
        .name = long_name,
        .prio = 2U,
    };
    mr_uint8_t buf[256];
    mr_uint32_t evtid, val, prio, delta, ext_len;
    mr_size_t size, pos, n, str_len;
    mr_bool_t running;

    running = mr_xtrace_is_running();
    /* Detach background output adapter and configure RAM base */
    mr_xtrace_output_unregister();
    mr_xtrace_stop();
    mr_xtrace_sysinfo_set(&sysinfo);
    MR_TEST_ASSERT_EQ_INT(mr_xtrace_clear(), 0);
    mr_xtrace_start();

    /* Emit task info with NULL name, >32-byte name, and shrunk switch ID */
    mr_xtrace_task_info(&null_name_info);
    mr_xtrace_task_info(&long_name_info);
    mr_xtrace_task_switch(long_name_info.id);

    mr_xtrace_stop();
    size = mr_xtrace_read(buf, sizeof(buf));
    MR_TEST_EXPECT_EQ_INT(mr_xtrace_clear(), 0);
    if (running) {
        mr_xtrace_start();
    }

    /* Skip sync, TRACE_START, INIT, and SYSDESC */
    MR_TEST_ASSERT_EQ_INT(size > MR_SYSVIEW_SYNC_LEN, MR_TRUE);
    pos = MR_SYSVIEW_SYNC_LEN;
    n = test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_ASSERT_EQ_UINT(evtid, MR_SYSVIEW_ID_START);
    pos += n;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);
    n = test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_ASSERT_EQ_UINT(evtid, MR_SYSVIEW_ID_INIT);
    pos += n;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &ext_len);
    pos += ext_len;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);
    n = test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_ASSERT_EQ_UINT(evtid, MR_SYSVIEW_ID_SYSDESC);
    pos += n;
    str_len = buf[pos++];
    pos += str_len;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 1. NULL name task_info with shrunk ID */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_TASK_INFO);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &val);
    MR_TEST_EXPECT_EQ_UINT(val, 0x100U);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &prio);
    MR_TEST_EXPECT_EQ_UINT(prio, 1U);
    str_len = buf[pos++];
    MR_TEST_EXPECT_EQ_UINT(str_len, 0U);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 2. Truncated 32-byte name task_info with shrunk ID */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_TASK_INFO);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &val);
    MR_TEST_EXPECT_EQ_UINT(val, 0x200U);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &prio);
    MR_TEST_EXPECT_EQ_UINT(prio, 2U);
    str_len = buf[pos++];
    MR_TEST_EXPECT_EQ_UINT(str_len, 32U);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(&buf[pos], long_name, 32U), 0);
    pos += str_len;
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 3. task_switch with shrunk ID */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_TASK_START_EXEC);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &val);
    MR_TEST_EXPECT_EQ_UINT(val, 0x200U);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    /* 4. TRACE_STOP */
    pos += test_sv_decode_u32(&buf[pos], size - pos, &evtid);
    MR_TEST_EXPECT_EQ_UINT(evtid, MR_SYSVIEW_ID_STOP);
    pos += test_sv_decode_u32(&buf[pos], size - pos, &delta);

    MR_TEST_ASSERT_EQ_UINT(pos, size);
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_MODULE_XTRACE_PROTO_SYSVIEW) */
