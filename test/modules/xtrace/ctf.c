/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_MODULE_XTRACE_PROTO_CTF)
#include <mrX/libc/mr_string.h>
#include <mrX/modules/xtrace/proto/mr_xtrace_ctf.h>

static mr_bool_t test_ctf_contains(const char *text, const char *needle) {
    mr_size_t size;
    mr_size_t len;
    mr_size_t i;

    len = mr_strlen(needle);
    size = mr_strlen(text);

    for (i = 0; (i + len) <= size; i++) {
        if (mr_memcmp(text + i, needle, len) == 0) {
            return MR_TRUE;
        }
    }
    return MR_FALSE;
}

MR_TEST(xtrace_ctf, metadata_schema) {
    static char metadata[4096];
    mr_ssize_t len;
    char small[8];

    /* Check XTrace CTF metadata */
    MR_TEST_EXPECT_EQ_INT(mr_xtrace_ctf_metadata(MR_NULL, 0), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(mr_xtrace_ctf_metadata(small, sizeof(small)),
                          -MR_ENOMEM);
    len = mr_xtrace_ctf_metadata(metadata, sizeof(metadata));
    MR_TEST_ASSERT_EQ_INT(len > 0, MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(len, mr_strlen(metadata));
    MR_TEST_EXPECT_EQ_INT(test_ctf_contains(metadata, "/* CTF 1.8 */"),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ctf_contains(metadata, "name = trace_counter;"),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ctf_contains(metadata, "uint32_t packet_size;"),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ctf_contains(metadata, "uintptr_t args[argc];"),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ctf_contains(metadata, "name = task_info;"),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ctf_contains(metadata, "name = task_switch;"),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ctf_contains(metadata, "name = isr_enter;"),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ctf_contains(metadata, "name = isr_exit;"),
                          MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_ctf_contains(metadata, "name = idle;"), MR_TRUE);
}

MR_TEST(xtrace_ctf, packet_rollover_and_stop_flush) {
    static const char tag[] = "test";
    static const char name[] = "sample";
    static const mr_uintptr_t args[] = {0x12345678U, 7U};
    static mr_uint8_t first[MR_CFG_XTRACE_CTF_PACKET_SIZE];
    mr_uint8_t last[sizeof(mr_ctf_packet_prefix_t) + sizeof(mr_ctf_event_hdr_t)
                    + sizeof(tag) + sizeof(name) + 1U + sizeof(args)];
    const mr_size_t record_size = sizeof(last) - sizeof(mr_ctf_packet_prefix_t);
    const mr_size_t count
        = (sizeof(first) - sizeof(mr_ctf_packet_prefix_t)) / record_size;
    mr_ctf_packet_prefix_t prefix, tail;
    mr_size_t i, first_size, last_size;
    mr_xtrace_sysinfo_t info;
    mr_ctf_event_hdr_t hdr;
    mr_trace_event_t event;
    const mr_uint8_t *p;
    mr_bool_t running;

    /* Init trace event */
    event = (mr_trace_event_t){
        .type = MR_TRACE_TYPE_COUNTER,
        .tag = tag,
        .name = name,
        .args = args,
        .argc = MR_ARRAY_SIZE(args),
    };
    running = mr_xtrace_is_running();

    /* Drain any earlier trace before capturing an isolated stream. */
    mr_xtrace_stop();
    MR_TEST_ASSERT_EQ_INT(mr_xtrace_clear(), 0);
    mr_xtrace_sysinfo_get(&info);
    mr_xtrace_start();

    /* Descending timestamps exercise the packet's min/max tracking. */
    for (i = 0; i < count; i++) {
        event.timestamp = 100U + count - i;
        mr_xtrace_emit(&event);
    }
    MR_TEST_EXPECT_EQ_UINT(mr_xtrace_pending(), 0U);
    event.timestamp = 200U;
    mr_xtrace_emit(&event);
    first_size = mr_xtrace_read(first, sizeof(first));
    MR_TEST_EXPECT_EQ_UINT(mr_xtrace_pending(), 0U);

    /* Stop must commit the final partial packet without an explicit flush. */
    mr_xtrace_stop();
    last_size = mr_xtrace_read(last, sizeof(last));
    MR_TEST_EXPECT_EQ_UINT(mr_xtrace_pending(), 0U);
    MR_TEST_EXPECT_EQ_INT(mr_xtrace_clear(), 0);
    if (running) {
        mr_xtrace_start();
    }

    /* Copy test data */
    MR_TEST_ASSERT_EQ_UINT(first_size, sizeof(prefix) + count * record_size);
    MR_TEST_ASSERT_EQ_UINT(last_size, sizeof(last));
    mr_memcpy(&prefix, first, sizeof(prefix));
    mr_memcpy(&tail, last, sizeof(tail));
    MR_TEST_EXPECT_EQ_UINT(prefix.hdr.magic, 0xc1fc1fc1U);
    MR_TEST_EXPECT_EQ_UINT(prefix.hdr.stream_id, 0U);
    MR_TEST_EXPECT_EQ_UINT(prefix.ctx.content_size, first_size * 8U);
    MR_TEST_EXPECT_EQ_UINT(prefix.ctx.packet_size, first_size * 8U);
    MR_TEST_EXPECT_EQ_UINT(prefix.ctx.timestamp_begin, 101U);
    MR_TEST_EXPECT_EQ_UINT(prefix.ctx.timestamp_end, 100U + count);
    MR_TEST_EXPECT_EQ_UINT(prefix.ctx.ts_freq, info.ts_freq);
    MR_TEST_EXPECT_EQ_UINT(prefix.ctx.ptr_bits, sizeof(mr_uintptr_t) * 8U);
    MR_TEST_EXPECT_EQ_UINT(tail.hdr.magic, prefix.hdr.magic);
    MR_TEST_EXPECT_EQ_UINT(tail.hdr.stream_id, prefix.hdr.stream_id);
    MR_TEST_EXPECT_EQ_UINT(tail.ctx.seq, (mr_uint32_t)(prefix.ctx.seq + 1U));
    MR_TEST_EXPECT_EQ_UINT(tail.ctx.content_size, last_size * 8U);
    MR_TEST_EXPECT_EQ_UINT(tail.ctx.packet_size, last_size * 8U);
    MR_TEST_EXPECT_EQ_UINT(tail.ctx.timestamp_begin, 200U);
    MR_TEST_EXPECT_EQ_UINT(tail.ctx.timestamp_end, 200U);

    /* Check trace packet rollover */
    for (i = 0; i <= count; i++) {
        p = (i == count) ? last + sizeof(tail)
                         : first + sizeof(prefix) + i * record_size;
        mr_memcpy(&hdr, p, sizeof(hdr));
        MR_TEST_EXPECT_EQ_UINT(hdr.id, 3U);
        MR_TEST_EXPECT_EQ_UINT(hdr.timestamp,
                               (i == count) ? 200U : 100U + count - i);
        p += sizeof(hdr);
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(p, tag, sizeof(tag)), 0);
        p += sizeof(tag);
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(p, name, sizeof(name)), 0);
        p += sizeof(name);
        MR_TEST_EXPECT_EQ_UINT(*p++, MR_ARRAY_SIZE(args));
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(p, args, sizeof(args)), 0);
    }
}

MR_TEST(xtrace_ctf, task_and_isr_events) {
    static const char task_name[] = "worker";
    mr_xtrace_task_info_t info = {
        .id = (mr_uintptr_t)0x20001000U,
        .name = task_name,
        .prio = 5U,
    };
    mr_uint8_t buf[MR_CFG_XTRACE_CTF_PACKET_SIZE];
    mr_ctf_packet_prefix_t prefix;
    mr_ctf_event_hdr_t hdr;
    mr_uintptr_t tid;
    mr_uint32_t prio, irqn;
    mr_size_t size;
    const mr_uint8_t *p;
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
    mr_xtrace_isr_enter(16U);
    mr_xtrace_isr_exit();
    mr_xtrace_idle();

    mr_xtrace_stop();
    size = mr_xtrace_read(buf, sizeof(buf));
    MR_TEST_EXPECT_EQ_INT(mr_xtrace_clear(), 0);
    if (running) {
        mr_xtrace_start();
    }

    MR_TEST_ASSERT_EQ_INT(size > sizeof(prefix), MR_TRUE);
    mr_memcpy(&prefix, buf, sizeof(prefix));
    MR_TEST_EXPECT_EQ_UINT(prefix.hdr.magic, MR_CTF_MAGIC);
    p = buf + sizeof(prefix);

    /* 1. task_info */
    mr_memcpy(&hdr, p, sizeof(hdr));
    MR_TEST_EXPECT_EQ_UINT(hdr.id, MR_CTF_EVENT_TASK_INFO);
    p += sizeof(hdr);
    mr_memcpy(&tid, p, sizeof(tid));
    MR_TEST_EXPECT_EQ_UINT(tid, info.id);
    p += sizeof(tid);
    mr_memcpy(&prio, p, sizeof(prio));
    MR_TEST_EXPECT_EQ_UINT(prio, 5U);
    p += sizeof(prio);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(p, task_name, sizeof(task_name)), 0);
    p += sizeof(task_name);

    /* 2. task_switch */
    mr_memcpy(&hdr, p, sizeof(hdr));
    MR_TEST_EXPECT_EQ_UINT(hdr.id, MR_CTF_EVENT_TASK_SWITCH);
    p += sizeof(hdr);
    mr_memcpy(&tid, p, sizeof(tid));
    MR_TEST_EXPECT_EQ_UINT(tid, info.id);
    p += sizeof(tid);

    /* 3. isr_enter */
    mr_memcpy(&hdr, p, sizeof(hdr));
    MR_TEST_EXPECT_EQ_UINT(hdr.id, MR_CTF_EVENT_ISR_ENTER);
    p += sizeof(hdr);
    mr_memcpy(&irqn, p, sizeof(irqn));
    MR_TEST_EXPECT_EQ_UINT(irqn, 16U);
    p += sizeof(irqn);

    /* 4. isr_exit */
    mr_memcpy(&hdr, p, sizeof(hdr));
    MR_TEST_EXPECT_EQ_UINT(hdr.id, MR_CTF_EVENT_ISR_EXIT);
    p += sizeof(hdr);

    /* 5. idle */
    mr_memcpy(&hdr, p, sizeof(hdr));
    MR_TEST_EXPECT_EQ_UINT(hdr.id, MR_CTF_EVENT_IDLE);
    p += sizeof(hdr);

    MR_TEST_ASSERT_EQ_UINT((mr_size_t)(p - buf), size);
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_MODULE_XTRACE_PROTO_CTF) */
