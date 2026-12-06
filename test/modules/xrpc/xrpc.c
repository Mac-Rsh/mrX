/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_MODULE_XRPC)
#include <mrX/modules/xrpc/mr_xrpc.h>
#include <mrX/libc/mr_malloc.h>
#include <mrX/libc/mr_errno.h>
#include <mrX/libc/mr_string.h>

#define TEST_XRPC_OUTPUT_SIZE           (4096U)
#define TEST_XRPC_PACKET_SIZE           (384U)
#define TEST_XRPC_FRAME_SIZE            ((mr_uint32_t)sizeof(mr_xrpc_frame_t))
#define TEST_XRPC_CHECKSUM_SIZE         (2U)

typedef struct test_xrpc_io {
    mr_uint8_t output[TEST_XRPC_OUTPUT_SIZE];
    mr_uint32_t size;
    mr_uint32_t limit;
    mr_err_t send_error;
    mr_uint32_t error_after;
    mr_xrpc_t *submit_rpc;
    mr_xrpc_session_t *submit_on_error;
    mr_err_t submit_result;
    mr_err_t flush_result;
    mr_uint32_t send_calls;
    mr_uint32_t flush_calls;
    mr_bool_t blocked;
} test_xrpc_io_t;

typedef struct test_xrpc_packet {
    mr_uint8_t data[TEST_XRPC_PACKET_SIZE];
    mr_uint32_t size;
} test_xrpc_packet_t;

typedef struct test_xrpc_owner {
    mr_xrpc_session_t session;
    mr_uint8_t req_buf[sizeof(mr_xrpc_idl_request_t)];
    mr_uint8_t resp_buf[sizeof(mr_xrpc_idl_response_t)];
    mr_err_t result;
    mr_uint32_t complete_count;
    mr_uint32_t release_count;
    mr_uint32_t entry_calls_at_complete;
    mr_bool_t cancel_on_complete;
    mr_err_t cancel_result;
    mr_uint32_t release_count_after_cancel;
} test_xrpc_owner_t;

typedef enum test_xrpc_mode {
    TEST_XRPC_MODE_NORMAL,
    TEST_XRPC_MODE_ERROR,
    TEST_XRPC_MODE_HOLD,
    TEST_XRPC_MODE_DIRECT_REPLY,
    TEST_XRPC_MODE_EMPTY_STREAM,
    TEST_XRPC_MODE_MIX_BAD_TITLE,
    TEST_XRPC_MODE_MIX_BAD_NOTE,
    TEST_XRPC_MODE_MIX_BAD_BLOB,
    TEST_XRPC_MODE_NEST_BAD_NAME,
    TEST_XRPC_MODE_TABLE_BAD_KEY0,
    TEST_XRPC_MODE_TABLE_BAD_KEY1,
} test_xrpc_mode_t;

static test_xrpc_mode_t test_xrpc_mode;
static mr_xrpc_session_t *test_xrpc_held[MR_CFG_MODULE_XRPC_SESSION_NUM + 1U];
static mr_uint32_t test_xrpc_held_count;
static mr_uint32_t test_xrpc_entry_calls;
static __mr_xrpc_request_lab_mix_t test_xrpc_last_mix;
static __mr_xrpc_request_lab_nest_t test_xrpc_last_nest;
static __mr_xrpc_request_lab_table_t test_xrpc_last_table;
static __mr_xrpc_request_lab_log_t test_xrpc_last_log;

static void test_xrpc_owner_complete(mr_xrpc_session_t *session,
                                     mr_err_t result, void *owner) {
    test_xrpc_owner_t *ctx;

    ctx = owner;

    ctx->result = result;
    ctx->complete_count++;
    ctx->entry_calls_at_complete = test_xrpc_entry_calls;
    if (ctx->cancel_on_complete) {
        ctx->cancel_result = mr_xrpc_session_cancel(session);
        ctx->release_count_after_cancel = ctx->release_count;
    }
}

static void test_xrpc_owner_release(mr_xrpc_session_t *session, void *owner) {
    test_xrpc_owner_t *ctx;

    ctx = owner;

    MR_IGNORE(session);
    ctx->release_count++;
}

static const mr_xrpc_session_ops_t test_xrpc_external_ops = {
    .complete = test_xrpc_owner_complete,
    .release = test_xrpc_owner_release,
};

typedef struct test_xrpc_dynamic_owner {
    mr_xrpc_session_t *session;
    mr_uint8_t req_buf[sizeof(mr_xrpc_idl_request_t)];
    mr_uint8_t resp_buf[sizeof(mr_xrpc_idl_response_t)];
    mr_err_t result;
    mr_uint32_t complete_count;
    mr_uint32_t release_count;
    mr_bool_t callback_failed;
    mr_bool_t consume_on_complete;
    mr_err_t consume_result;
} test_xrpc_dynamic_owner_t;

static void test_xrpc_dynamic_complete(mr_xrpc_session_t *session,
                                       mr_err_t result, void *owner) {
    test_xrpc_dynamic_owner_t *ctx;

    ctx = owner;

    if (ctx->session != session) {
        ctx->callback_failed = MR_TRUE;
    }
    ctx->result = result;
    ctx->complete_count++;
    if (ctx->consume_on_complete) {
        ctx->consume_result = mr_xrpc_session_consume(session);
        if (ctx->release_count != 0U) {
            ctx->callback_failed = MR_TRUE;
        }
    }
}

static void test_xrpc_dynamic_release(mr_xrpc_session_t *session, void *owner) {
    test_xrpc_dynamic_owner_t *ctx;

    ctx = owner;

    if (ctx->session != session) {
        ctx->callback_failed = MR_TRUE;
    }
    ctx->session = MR_NULL;
    ctx->release_count++;
    mr_free(session);
}

static const mr_xrpc_session_ops_t test_xrpc_dynamic_ops = {
    .complete = test_xrpc_dynamic_complete,
    .release = test_xrpc_dynamic_release,
};

static mr_err_t test_xrpc_dynamic_submit(mr_xrpc_t *xrpc,
                                         test_xrpc_dynamic_owner_t *owner,
                                         mr_uint16_t method, const void *data,
                                         mr_uint32_t size) {
    mr_err_t ret;

    owner->session = mr_malloc(sizeof(*owner->session));
    if (!owner->session) {
        return -MR_ENOMEM;
    }
    mr_memset(owner->session, 0, sizeof(*owner->session));
    mr_xrpc_session_init(owner->session, &test_xrpc_dynamic_ops, owner);
    if (size != 0U) {
        mr_memcpy(owner->req_buf, data, size);
    }
    mr_xrpc_session_set_request(owner->session, MR_XRPC_MSG_REQUEST, 1U, method,
                                owner->req_buf, size, sizeof(owner->req_buf));
    mr_xrpc_session_set_response(owner->session, owner->resp_buf,
                                 sizeof(owner->resp_buf));
    ret = mr_xrpc_submit(xrpc, owner->session);
    if (ret < 0) {
        mr_free(owner->session);
        owner->session = MR_NULL;
    }
    return ret;
}

#if defined(MR_USE_MODULE_XRPC_HOOK)
static void test_xrpc_dynamic_wakeup(mr_xrpc_t *xrpc, mr_xrpc_event_t event,
                                     void *param) {
    if (event == MR_XRPC_EVENT_EXECUTE) {
        *(mr_err_t *)param = mr_xrpc_execute(xrpc);
    }
}
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

static mr_uint16_t test_xrpc_fletcher16(const void *data, mr_uint32_t size) {
    mr_uint32_t sum1, sum2, n, x;
    const mr_uint8_t *bytes;

    /* Calculate Fletcher-16 */
    bytes = data;
    sum1 = 0U;
    sum2 = 0U;
    while (size != 0U) {
        n = size;
        if (n > 32U) {
            n = 32U;
        }
        size -= n;
        while (n != 0U) {
            sum1 += *bytes++;
            sum2 += sum1;
            n--;
        }
        x = (sum1 & 0xffU) + (sum1 >> 8);
        x = (x & 0xffU) + (x >> 8);
        if (x >= 255U) {
            x -= 255U;
        }
        sum1 = x;
        x = (sum2 & 0xffU) + (sum2 >> 8);
        x = (x & 0xffU) + (x >> 8);
        if (x >= 255U) {
            x -= 255U;
        }
        sum2 = x;
    }
    return (mr_uint16_t)((sum2 << 8) | sum1);
}

static mr_ssize_t test_xrpc_send(void *priv, const void *buf,
                                 mr_uint32_t size) {
    test_xrpc_io_t *io;
    mr_uint32_t count;

    io = priv;

    io->send_calls++;
    if ((io->send_error != 0)
        && ((io->error_after == 0U) || (io->size >= io->error_after))) {
        if (io->submit_on_error) {
            io->submit_result
                = mr_xrpc_submit(io->submit_rpc, io->submit_on_error);
            io->submit_on_error = MR_NULL;
        }
        return io->send_error;
    }
    if (io->blocked) {
        return 0;
    }
    count = size;
    if ((io->limit != 0U) && (count > io->limit)) {
        count = io->limit;
    }
    if ((io->send_error != 0) && (io->error_after != 0U)) {
        count = MR_MIN(count, io->error_after - io->size);
    }
    if ((io->size + count) > sizeof(io->output)) {
        return -MR_ENOMEM;
    }
    mr_memcpy(&io->output[io->size], buf, count);
    io->size += count;
    return (mr_ssize_t)count;
}

static mr_err_t test_xrpc_transport_flush(void *priv) {
    test_xrpc_io_t *io;

    io = priv;

    io->flush_calls++;
    return io->flush_result;
}

static const mr_xrpc_ops_t test_xrpc_ops = {
    .send = test_xrpc_send,
    .flush = test_xrpc_transport_flush,
};

static const mr_xrpc_ops_t test_xrpc_ops_no_flush = {
    .send = test_xrpc_send,
    .flush = MR_NULL,
};

static void test_xrpc_io_reset(test_xrpc_io_t *io) {
    mr_memset(io, 0, sizeof(*io));
}

static void test_xrpc_entries_reset(void) {
    test_xrpc_mode = TEST_XRPC_MODE_NORMAL;
    test_xrpc_held_count = 0U;
    test_xrpc_entry_calls = 0U;
    mr_memset(test_xrpc_held, 0, sizeof(test_xrpc_held));
    mr_memset(&test_xrpc_last_mix, 0, sizeof(test_xrpc_last_mix));
    mr_memset(&test_xrpc_last_nest, 0, sizeof(test_xrpc_last_nest));
    mr_memset(&test_xrpc_last_table, 0, sizeof(test_xrpc_last_table));
    mr_memset(&test_xrpc_last_log, 0, sizeof(test_xrpc_last_log));
}

static void test_xrpc_packet_set_subscribe(test_xrpc_packet_t *packet,
                                           mr_uint32_t subscribe) {
    mr_xrpc_frame_t frame;

    mr_memcpy(&frame, packet->data, sizeof(frame));
    frame.value.subscribe = subscribe;
    frame.hdr_checksum = 0U;
    frame.hdr_checksum = test_xrpc_fletcher16(&frame, sizeof(frame));
    mr_memcpy(packet->data, &frame, sizeof(frame));
}

static void test_xrpc_output_reset(test_xrpc_io_t *io) {
    io->size = 0U;
    io->send_calls = 0U;
    io->flush_calls = 0U;
}

static mr_uint32_t test_xrpc_packet_build(
    test_xrpc_packet_t *packet, mr_xrpc_msg_type_t type, mr_uint16_t flags,
    mr_uint32_t session, mr_uint16_t service, mr_uint16_t method,
    const void *payload, mr_uint32_t payload_size) {
    mr_xrpc_frame_t frame;
    mr_uint16_t checksum;

    mr_memset(&frame, 0, sizeof(frame));
    frame.header[0] = 'M';
    frame.header[1] = 'R';
    frame.version = 1U;
    frame.type = (mr_uint8_t)type;
    frame.flags = flags;
    frame.session = session;
    frame.service = service;
    frame.method = method;
    frame.payload_size = payload_size;
    frame.hdr_checksum = test_xrpc_fletcher16(&frame, sizeof(frame));

    mr_memcpy(packet->data, &frame, sizeof(frame));
    if (payload_size != 0U) {
        mr_memcpy(packet->data + sizeof(frame), payload, payload_size);
    }
    packet->size = sizeof(frame) + payload_size;
    if (flags & MR_XRPC_FRAME_FLAG_CHECKSUM) {
        checksum = test_xrpc_fletcher16(payload, payload_size);
        mr_memcpy(packet->data + packet->size, &checksum, sizeof(checksum));
        packet->size += sizeof(checksum);
    }
    return packet->size;
}

static mr_err_t test_xrpc_exchange(mr_xrpc_t *xrpc, test_xrpc_io_t *io,
                                   mr_xrpc_msg_type_t type, mr_uint16_t flags,
                                   mr_uint32_t session, mr_uint16_t service,
                                   mr_uint16_t method, const void *payload,
                                   mr_uint32_t payload_size) {
    test_xrpc_packet_t packet;
    mr_ssize_t ret;

    test_xrpc_output_reset(io);
    test_xrpc_packet_build(&packet, type, flags, session, service, method,
                           payload, payload_size);
    ret = mr_xrpc_input(xrpc, packet.data, packet.size);
    if (ret != (mr_ssize_t)packet.size) {
        return (ret < 0) ? (mr_err_t)ret : -MR_EIO;
    }
    return mr_xrpc_execute(xrpc);
}

static mr_bool_t test_xrpc_response_read(const test_xrpc_io_t *io,
                                         mr_xrpc_frame_t *response,
                                         const mr_uint8_t **payload) {
    mr_uint16_t actual_crc, checksum;
    mr_xrpc_frame_t frame;
    mr_uint32_t total;

    if (io->size < sizeof(frame)) {
        return MR_FALSE;
    }
    mr_memcpy(&frame, io->output, sizeof(frame));
    actual_crc = frame.hdr_checksum;
    frame.hdr_checksum = 0U;
    if (test_xrpc_fletcher16(&frame, sizeof(frame)) != actual_crc) {
        return MR_FALSE;
    }
    total = sizeof(frame) + frame.payload_size;
    if (frame.flags & MR_XRPC_FRAME_FLAG_CHECKSUM) {
        total += TEST_XRPC_CHECKSUM_SIZE;
    }
    if (io->size != total) {
        return MR_FALSE;
    }
    if (frame.flags & MR_XRPC_FRAME_FLAG_CHECKSUM) {
        mr_memcpy(&checksum, io->output + sizeof(frame) + frame.payload_size,
                  sizeof(checksum));
        if (checksum
            != test_xrpc_fletcher16(io->output + sizeof(frame),
                                    frame.payload_size)) {
            return MR_FALSE;
        }
    }
    frame.hdr_checksum = actual_crc;
    *response = frame;
    *payload = io->output + sizeof(frame);
    return MR_TRUE;
}

static mr_bool_t test_xrpc_result_is(const test_xrpc_io_t *io,
                                     mr_uint32_t session, mr_err_t result) {
    const mr_uint8_t *payload;
    mr_xrpc_frame_t response;

    if (!test_xrpc_response_read(io, &response, &payload)) {
        return MR_FALSE;
    }
    MR_IGNORE(payload);
    return (response.header[0] == 'M') && (response.header[1] == 'R')
        && (response.version == 1U) && (response.type == MR_XRPC_MSG_RESPONSE)
        && (response.session == session) && (response.value.result == result);
}

static mr_uint32_t test_xrpc_mix_payload(mr_uint8_t *payload) {
    const char title[] = "mix";
    const char note[] = "note";
    const mr_uint8_t blob[] = {1U, 2U, 3U};
    mr_uint32_t count;
    mr_uint32_t off;

    count = 0x12345678U;
    off = 0U;

    payload[off++] = 3U;
    mr_memcpy(payload + off, title, 3U);
    off += 3U;
    mr_memcpy(payload + off, &count, sizeof(count));
    off += sizeof(count);
    payload[off++] = 4U;
    mr_memcpy(payload + off, note, 4U);
    off += 4U;
    payload[off++] = 3U;
    mr_memcpy(payload + off, blob, 3U);
    off += 3U;
    return off;
}

static mr_uint32_t test_xrpc_nest_payload(mr_uint8_t *payload) {
    const char name[] = "node";
    __mr_xrpc_idl_point_t point;
    mr_uint32_t off;
    mr_uint32_t id;

    point = (__mr_xrpc_idl_point_t){.x = -7, .y = 12};
    id = 42U;
    off = 0U;

    mr_memcpy(payload + off, &id, sizeof(id));
    off += sizeof(id);
    payload[off++] = 4U;
    mr_memcpy(payload + off, name, 4U);
    off += 4U;
    mr_memcpy(payload + off, &point, sizeof(point));
    off += sizeof(point);
    payload[off++] = 1U;
    payload[off++] = 2U;
    payload[off++] = 3U;
    payload[off++] = 4U;
    payload[off++] = MR_XRPC_IDL_STATUS_BUSY;
    return off;
}

static mr_uint32_t test_xrpc_table_payload(mr_uint8_t *payload) {
    mr_uint32_t second;
    mr_uint32_t first;
    mr_uint32_t off;

    first = 11U;
    second = 22U;
    off = 0U;

    payload[off++] = 1U;
    payload[off++] = 'a';
    mr_memcpy(payload + off, &first, sizeof(first));
    off += sizeof(first);
    payload[off++] = 2U;
    payload[off++] = 'b';
    payload[off++] = 'b';
    mr_memcpy(payload + off, &second, sizeof(second));
    off += sizeof(second);
    return off;
}

MR_XRPC(lab, mix) {
    test_xrpc_entry_calls++;
    test_xrpc_last_mix = *request;
    if (test_xrpc_mode == TEST_XRPC_MODE_HOLD) {
        test_xrpc_held[test_xrpc_held_count++] = session;
        return mr_xrpc_session_hold(session);
    }
    if (test_xrpc_mode == TEST_XRPC_MODE_DIRECT_REPLY) {
        return mr_xrpc_session_reply(session, 23);
    }
    if (test_xrpc_mode == TEST_XRPC_MODE_ERROR) {
        return -MR_EIO;
    }
    response->title.size = 2U;
    mr_memcpy(response->title.data, "ok", 2U);
    response->count = request->count + 1U;
    response->note.size = 3U;
    mr_memcpy(response->note.data, "ack", 3U);
    response->blob.size = 2U;
    response->blob.data[0] = 0xa5U;
    response->blob.data[1] = 0x5aU;
    if (test_xrpc_mode == TEST_XRPC_MODE_MIX_BAD_TITLE) {
        response->title.size = 17U;
    } else if (test_xrpc_mode == TEST_XRPC_MODE_MIX_BAD_NOTE) {
        response->note.size = 33U;
    } else if (test_xrpc_mode == TEST_XRPC_MODE_MIX_BAD_BLOB) {
        response->blob.size = 41U;
    }
    return 7;
}

MR_XRPC(lab, nest) {
    test_xrpc_entry_calls++;
    test_xrpc_last_nest = *request;
    if (test_xrpc_mode == TEST_XRPC_MODE_HOLD) {
        test_xrpc_held[test_xrpc_held_count++] = session;
        return mr_xrpc_session_hold(session);
    }
    if (test_xrpc_mode == TEST_XRPC_MODE_ERROR) {
        return -MR_EIO;
    }
    response->item = request->item;
    if (test_xrpc_mode == TEST_XRPC_MODE_NEST_BAD_NAME) {
        response->item.name.size = 25U;
    }
    return 8;
}

MR_XRPC(lab, table) {
    test_xrpc_entry_calls++;
    test_xrpc_last_table = *request;
    if (test_xrpc_mode == TEST_XRPC_MODE_HOLD) {
        test_xrpc_held[test_xrpc_held_count++] = session;
        return mr_xrpc_session_hold(session);
    }
    if (test_xrpc_mode == TEST_XRPC_MODE_ERROR) {
        return -MR_EIO;
    }
    response->rows[0] = request->rows[0];
    response->rows[1] = request->rows[1];
    if (test_xrpc_mode == TEST_XRPC_MODE_TABLE_BAD_KEY0) {
        response->rows[0].key.size = 13U;
    } else if (test_xrpc_mode == TEST_XRPC_MODE_TABLE_BAD_KEY1) {
        response->rows[1].key.size = 13U;
    }
    return 9;
}

MR_XRPC(lab, ping) {
    mr_err_t ret;

    test_xrpc_entry_calls++;
    if (test_xrpc_mode == TEST_XRPC_MODE_HOLD) {
        ret = mr_xrpc_session_hold(session);
        if (ret == 0) {
            test_xrpc_held[test_xrpc_held_count++] = session;
        }
        return ret;
    }
    if (test_xrpc_mode == TEST_XRPC_MODE_DIRECT_REPLY) {
        return mr_xrpc_session_reply(session, 23);
    }
    if (test_xrpc_mode == TEST_XRPC_MODE_EMPTY_STREAM) {
        return 0;
    }
    return (test_xrpc_mode == TEST_XRPC_MODE_ERROR) ? -MR_EIO : 10;
}

MR_XRPC(lab, log) {
    test_xrpc_entry_calls++;
    test_xrpc_last_log = *request;
    if (test_xrpc_mode == TEST_XRPC_MODE_HOLD) {
        test_xrpc_held[test_xrpc_held_count++] = session;
        return mr_xrpc_session_hold(session);
    }
    return 0;
}

MR_XRPC(lab, vm_echo) {
    test_xrpc_entry_calls++;
    response->code = request->code ^ 0x55aa55aaU;
    return 11;
}

MR_XRPC(lab, host_only) {
    test_xrpc_entry_calls++;
    response->val = request->val + 100U;
    return 12;
}

MR_TEST(xrpc, lifecycle_and_input) {
    mr_uint8_t input[MR_CFG_MODULE_XRPC_FIFO_SIZE];
    mr_xrpc_t *dynamic;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, &test_xrpc_ops);
    MR_TEST_EXPECT_EQ_PTR(xrpc.priv, &io);
    MR_TEST_EXPECT_EQ_INT(xrpc.recv.state, MR_XRPC_RECV_STATE_SYNC);
    MR_TEST_EXPECT_EQ_PTR(xrpc.recv.session, MR_NULL);
    MR_TEST_EXPECT_EQ_PTR(xrpc.send.session, MR_NULL);

    /* Feed RPC input */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_input(&xrpc, MR_NULL, 0U), 0);
    mr_memset(input, 0x5a, sizeof(input));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, input, sizeof(input)),
                          sizeof(input));
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_input(&xrpc, input, 1U), -MR_EAGAIN);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, MR_NULL);
    MR_TEST_EXPECT_EQ_PTR(xrpc.priv, MR_NULL);

    /* Create XRPC */
    dynamic = mr_xrpc_create(&test_xrpc_ops, &io);
    MR_TEST_ASSERT_NE_PTR(dynamic, MR_NULL);
    MR_TEST_EXPECT_EQ_PTR(mr_xrpc_get(dynamic), dynamic);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_put(dynamic), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(dynamic), 0);
}

MR_TEST(xrpc, valid_idl_roundtrip) {
    const mr_uint8_t *response_payload;
    mr_xrpc_frame_t response;
    mr_uint8_t payload[128];
    test_xrpc_io_t io;
    mr_uint32_t size;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Check valid IDL roundtrip */
    size = test_xrpc_mix_payload(payload);
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             MR_XRPC_FRAME_FLAG_CHECKSUM, 101U,
                                             1U, 0U, payload, size),
                          0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, 7);
    MR_TEST_EXPECT_EQ_UINT(response.session, 101U);
    MR_TEST_EXPECT_EQ_UINT(response.flags, MR_XRPC_FRAME_FLAG_CHECKSUM);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_mix.count, 0x12345678U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_mix.title.size, 3U);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_last_mix.title.data[2], 'x');
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_mix.note.size, 4U);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_last_mix.note.data[3], 'e');
    MR_TEST_EXPECT_EQ_UINT(response_payload[0], 2U);

    /* Build nested IDL payload */
    size = test_xrpc_nest_payload(payload);
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 102U, 1U, 1U, payload, size),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 102U, 8), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_nest.item.id, 42U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_nest.item.name.size, 4U);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_last_nest.item.name.data[3], 'e');

    /* Build table IDL payload */
    size = test_xrpc_table_payload(payload);
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 103U, 1U, 2U, payload, size),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 103U, 9), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_table.rows[0].val, 11U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_table.rows[1].val, 22U);

    /* Exchange RPC message */
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 104U, 1U, 3U, MR_NULL, 0U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 104U, 10), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 4U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, stream_resync_and_checksum_errors) {
    mr_uint8_t noise[3] = {'x', 'M', 'x'};
    test_xrpc_packet_t packet;
    mr_uint16_t bad_checksum;
    mr_xrpc_frame_t frame;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Prepare test data */
    bad_checksum = 1U;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Feed RPC input */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, noise, sizeof(noise)),
                          sizeof(noise));
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);

    /* Build test data */
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST, 0U, 201U, 1U, 3U,
                           MR_NULL, 0U);
    mr_memcpy(&frame, packet.data, sizeof(frame));
    frame.version = 2U;
    mr_memcpy(packet.data, &frame, sizeof(frame));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);

    /* Execute RPC request */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);

    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST, 0U, 202U, 1U, 3U,
                           MR_NULL, 0U);
    mr_memcpy(&frame, packet.data, sizeof(frame));
    frame.type = 0xffU;
    mr_memcpy(packet.data, &frame, sizeof(frame));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);

    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST, 0U, 203U, 1U, 3U,
                           MR_NULL, 0U);
    mr_memcpy(&frame, packet.data, sizeof(frame));
    frame.hdr_checksum ^= 1U;
    mr_memcpy(packet.data, &frame, sizeof(frame));

    /* Feed RPC input */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);

    /* Reset test state */
    test_xrpc_output_reset(&io);
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST,
                           MR_XRPC_FRAME_FLAG_CHECKSUM, 204U, 1U, 3U, MR_NULL,
                           0U);
    mr_memcpy(packet.data + TEST_XRPC_FRAME_SIZE, &bad_checksum,
              sizeof(bad_checksum));
    MR_TEST_ASSERT_EQ_INT(
        mr_xrpc_input(&xrpc, packet.data, TEST_XRPC_FRAME_SIZE),
        TEST_XRPC_FRAME_SIZE);

    /* Execute RPC request */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc,
                                        packet.data + TEST_XRPC_FRAME_SIZE,
                                        TEST_XRPC_CHECKSUM_SIZE),
                          TEST_XRPC_CHECKSUM_SIZE);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 204U, -MR_EINVAL), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 0U);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, oversized_payload_discard) {
    mr_uint8_t payload[sizeof(mr_xrpc_idl_request_t) + 1U];
    test_xrpc_packet_t packet;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(payload, 0x33, sizeof(payload));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Build test data */
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST, 0U, 301U, 1U, 0U,
                           payload, sizeof(payload));
    MR_TEST_ASSERT_EQ_INT(
        mr_xrpc_input(&xrpc, packet.data, TEST_XRPC_FRAME_SIZE),
        TEST_XRPC_FRAME_SIZE);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 301U, -MR_ENOMEM), MR_TRUE);

    /* Feed RPC input */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc,
                                        packet.data + TEST_XRPC_FRAME_SIZE,
                                        sizeof(payload)),
                          sizeof(payload));
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);

    /* Reset test state */
    test_xrpc_output_reset(&io);
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST,
                           MR_XRPC_FRAME_FLAG_CHECKSUM, 302U, 1U, 0U, payload,
                           sizeof(payload));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 302U, -MR_ENOMEM), MR_TRUE);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, send_flow_control) {
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Exchange RPC message */
    io.blocked = MR_TRUE;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 401U, 1U, 3U, MR_NULL, 0U),
                          -MR_EAGAIN);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    MR_TEST_EXPECT_NE_PTR(xrpc.send.session, MR_NULL);
    io.blocked = MR_FALSE;
    io.limit = 3U;

    /* Flush RPC output */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_flush(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 401U, 10), MR_TRUE);
    MR_TEST_EXPECT_GT_UINT(io.send_calls, 1U);
    MR_TEST_EXPECT_EQ_UINT(io.flush_calls, 2U);

    io.send_error = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 402U, 1U, 3U, MR_NULL, 0U),
                          -MR_EIO);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    io.send_error = 0;
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_flush(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 402U, 10), MR_TRUE);

    /* Reset test state */
    test_xrpc_output_reset(&io);
    io.flush_result = -MR_EIO;
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_flush(&xrpc), -MR_EIO);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);

    test_xrpc_io_reset(&io);
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops_no_flush, &io), 0);

    /* Flush RPC output */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_flush(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(io.flush_calls, 0U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, session_hold_reply_drop_and_pool) {
    test_xrpc_packet_t packet;
    mr_uint32_t max_hold;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;
    mr_uint32_t i;

    max_hold = MR_CFG_MODULE_XRPC_SESSION_NUM - 1U;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Register a subscription first to verify UNSUBSCRIBE is never blocked by HOLD */
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_SUBSCRIBE, 0U, 580U, 1U, 3U,
                           MR_NULL, 0U);
    test_xrpc_packet_set_subscribe(&packet, 50U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 580U, 0), MR_TRUE);
    test_xrpc_output_reset(&io);

    /* Exchange RPC message */
    test_xrpc_mode = TEST_XRPC_MODE_HOLD;
    for (i = 0U; i < max_hold; i++) {
        MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io,
                                                 MR_XRPC_MSG_REQUEST, 0U,
                                                 500U + i, 1U, 3U, MR_NULL, 0U),
                              0);
        MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    }
    MR_TEST_ASSERT_EQ_UINT(test_xrpc_held_count, max_hold);
    if (max_hold > 0U) {
        MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_hold(test_xrpc_held[0]),
                              -MR_EPERM);
    }

    /* Next remote HOLD must be rejected with -MR_EBUSY so 1 slot stays free */
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 599U, 1U, 3U, MR_NULL, 0U),
                          0);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_held_count, max_hold);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 599U, -MR_EBUSY), MR_TRUE);

    /* UNSUBSCRIBE must still succeed while remote HOLD slots are saturated */
    test_xrpc_output_reset(&io);
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_UNSUBSCRIBE, 0U, 580U, 1U, 3U,
                           MR_NULL, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 580U, 0), MR_TRUE);

    /* A single slot cannot be held, but can still serve synchronous calls. */
    if (max_hold == 0U) {
        test_xrpc_mode = TEST_XRPC_MODE_NORMAL;
        MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io,
                                                 MR_XRPC_MSG_REQUEST, 0U, 600U,
                                                 1U, 3U, MR_NULL, 0U),
                              0);
        MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 600U, 10), MR_TRUE);
        MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
        return;
    }

    /* Reply to held session, then hold another and drop it */
    test_xrpc_output_reset(&io);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_reply(test_xrpc_held[0], 77), 0);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_reply(test_xrpc_held[0], 77),
                          -MR_EPERM);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_flush(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 500U, 77), MR_TRUE);

    /* Reset test state */
    test_xrpc_output_reset(&io);
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 600U, 1U, 3U, MR_NULL, 0U),
                          0);
    MR_TEST_ASSERT_EQ_UINT(test_xrpc_held_count, max_hold + 1U);
    for (i = 1U; i <= max_hold; i++) {
        MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_drop(test_xrpc_held[i]), 0);
    }

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, reply_and_hold_rejections) {
    mr_xrpc_session_t *session;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    session = &xrpc.sessions[0];
    session->xrpc = &xrpc;
    session->request.type = MR_XRPC_MSG_REQUEST;
    session->state = MR_XRPC_SESSION_STATE_FREE;
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_reply(session, 0), -MR_EPERM);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_hold(session), -MR_EPERM);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_drop(session), -MR_EPERM);
    session->request.type = MR_XRPC_MSG_ONEWAY;
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_reply(session, 0), -MR_EPERM);
    session->xrpc = MR_NULL;
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, mix_idl_error_matrix) {
    const mr_uint32_t truncated[] = {0U, 1U, 5U, 6U};
    mr_uint8_t payload[128];
    mr_uint32_t valid_size;
    mr_uint8_t valid[128];
    mr_uint32_t count;
    test_xrpc_io_t io;
    mr_uint32_t off;
    mr_xrpc_t xrpc;
    mr_uint32_t i;

    /* Prepare test data */
    count = 1U;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    valid_size = test_xrpc_mix_payload(valid);

    /* Check mix IDL error matrix */
    for (i = 0U; i < MR_ARRAY_SIZE(truncated); i++) {
        MR_TEST_ASSERT_EQ_INT(
            test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST, 0U, 600U + i,
                               1U, 0U, valid, truncated[i]),
            0);
        MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 600U + i, -MR_EINVAL),
                              MR_TRUE);
    }

    /* Exchange RPC message */
    payload[0] = 17U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 610U, 1U, 0U, payload, 1U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 610U, -MR_EINVAL), MR_TRUE);

    /* Copy test data */
    off = 0U;
    payload[off++] = 0U;
    mr_memcpy(payload + off, &count, sizeof(count));
    off += sizeof(count);
    payload[off++] = 33U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 611U, 1U, 0U, payload, off),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 611U, -MR_EINVAL), MR_TRUE);
    payload[off - 1U] = 2U;
    payload[off++] = 'x';
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 612U, 1U, 0U, payload, off),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 612U, -MR_EINVAL), MR_TRUE);

    /* Exchange RPC message */
    payload[off - 2U] = 1U;
    payload[off - 1U] = 'x';
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 613U, 1U, 0U, payload, off),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 613U, -MR_EINVAL), MR_TRUE);
    payload[off++] = 41U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 614U, 1U, 0U, payload, off),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 614U, -MR_EINVAL), MR_TRUE);
    payload[off - 1U] = 2U;
    payload[off++] = 1U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 615U, 1U, 0U, payload, off),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 615U, -MR_EINVAL), MR_TRUE);

    /* Copy test data */
    mr_memcpy(payload, valid, valid_size);
    payload[valid_size] = 0U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 616U, 1U, 0U, payload,
                                             valid_size + 1U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 616U, -MR_EINVAL), MR_TRUE);

    /* Exchange RPC message */
    test_xrpc_mode = TEST_XRPC_MODE_ERROR;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 620U, 1U, 0U, valid,
                                             valid_size),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 620U, -MR_EIO), MR_TRUE);
    for (i = TEST_XRPC_MODE_MIX_BAD_TITLE; i <= TEST_XRPC_MODE_MIX_BAD_BLOB;
         i++) {
        test_xrpc_mode = (test_xrpc_mode_t)i;
        MR_TEST_ASSERT_EQ_INT(
            test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST, 0U, 621U + i,
                               1U, 0U, valid, valid_size),
            0);
        MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 621U + i, -MR_EINVAL),
                              MR_TRUE);
    }
    test_xrpc_mode = TEST_XRPC_MODE_DIRECT_REPLY;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 630U, 1U, 0U, valid,
                                             valid_size),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 630U, 23), MR_TRUE);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, nest_idl_error_matrix) {
    const mr_uint32_t truncated[] = {0U, 4U, 5U, 9U, 13U, 17U};
    mr_uint32_t valid_size;
    mr_uint8_t payload[64];
    mr_uint8_t valid[64];
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;
    mr_uint32_t i;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    valid_size = test_xrpc_nest_payload(valid);

    /* Check nest IDL error matrix */
    for (i = 0U; i < MR_ARRAY_SIZE(truncated); i++) {
        MR_TEST_ASSERT_EQ_INT(
            test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST, 0U, 700U + i,
                               1U, 1U, valid, truncated[i]),
            0);
        MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 700U + i, -MR_EINVAL),
                              MR_TRUE);
    }
    mr_memcpy(payload, valid, valid_size);
    payload[4] = 25U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 710U, 1U, 1U, payload, 5U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 710U, -MR_EINVAL), MR_TRUE);
    mr_memcpy(payload, valid, valid_size);
    payload[valid_size] = 0U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 711U, 1U, 1U, payload,
                                             valid_size + 1U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 711U, -MR_EINVAL), MR_TRUE);

    /* Exchange RPC message */
    test_xrpc_mode = TEST_XRPC_MODE_ERROR;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 712U, 1U, 1U, valid,
                                             valid_size),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 712U, -MR_EIO), MR_TRUE);
    test_xrpc_mode = TEST_XRPC_MODE_NEST_BAD_NAME;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 713U, 1U, 1U, valid,
                                             valid_size),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 713U, -MR_EINVAL), MR_TRUE);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, table_idl_error_matrix) {
    const mr_uint32_t truncated[] = {0U, 1U, 2U, 6U, 7U, 9U};
    mr_uint32_t valid_size;
    mr_uint8_t payload[64];
    mr_uint8_t valid[64];
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;
    mr_uint32_t i;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    valid_size = test_xrpc_table_payload(valid);

    /* Check table IDL error matrix */
    for (i = 0U; i < MR_ARRAY_SIZE(truncated); i++) {
        MR_TEST_ASSERT_EQ_INT(
            test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST, 0U, 800U + i,
                               1U, 2U, valid, truncated[i]),
            0);
        MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 800U + i, -MR_EINVAL),
                              MR_TRUE);
    }
    payload[0] = 13U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 810U, 1U, 2U, payload, 1U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 810U, -MR_EINVAL), MR_TRUE);
    mr_memcpy(payload, valid, valid_size);
    payload[6] = 13U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 811U, 1U, 2U, payload, 7U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 811U, -MR_EINVAL), MR_TRUE);
    mr_memcpy(payload, valid, valid_size);
    payload[valid_size] = 0U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 812U, 1U, 2U, payload,
                                             valid_size + 1U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 812U, -MR_EINVAL), MR_TRUE);

    /* Exchange RPC message */
    test_xrpc_mode = TEST_XRPC_MODE_ERROR;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 813U, 1U, 2U, valid,
                                             valid_size),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 813U, -MR_EIO), MR_TRUE);
    test_xrpc_mode = TEST_XRPC_MODE_TABLE_BAD_KEY0;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 814U, 1U, 2U, valid,
                                             valid_size),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 814U, -MR_EINVAL), MR_TRUE);
    test_xrpc_mode = TEST_XRPC_MODE_TABLE_BAD_KEY1;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 815U, 1U, 2U, valid,
                                             valid_size),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 815U, -MR_EINVAL), MR_TRUE);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

static mr_uint32_t test_xrpc_subscribe_packet_build(test_xrpc_packet_t *packet,
                                                    mr_xrpc_msg_type_t type,
                                                    mr_uint32_t session,
                                                    mr_uint32_t subscribe) {
    mr_uint32_t size;

    size = test_xrpc_packet_build(packet, type, 0U, session, 1U, 3U, MR_NULL,
                                  0U);
    test_xrpc_packet_set_subscribe(packet, subscribe);
    return size;
}

MR_TEST(xrpc, subscribe_poll_and_unsubscribe) {
    const mr_uint8_t *response_payload;
    test_xrpc_packet_t packet;
    mr_xrpc_frame_t response;
    mr_uint8_t payload[4];
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Check continuous subscription */
    test_xrpc_subscribe_packet_build(&packet, MR_XRPC_MSG_SUBSCRIBE, 1100U,
                                     50U | MR_XRPC_SUBSCRIBE_CONTINUOUS);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.type, MR_XRPC_MSG_RESPONSE);
    MR_TEST_EXPECT_EQ_UINT(response.session, 1100U);
    MR_TEST_EXPECT_EQ_INT(response.value.result, 0);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 0U);

    /* Poll subscription */
    test_xrpc_output_reset(&io);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_poll(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.type, MR_XRPC_MSG_STREAM);
    MR_TEST_EXPECT_EQ_UINT(response.session, 1100U);
    MR_TEST_EXPECT_EQ_INT(response.value.result, 10);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 1U);

    /* Check repeated poll */
    test_xrpc_output_reset(&io);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_poll(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.type, MR_XRPC_MSG_STREAM);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 2U);

    /* Check duplicate subscription */
    test_xrpc_output_reset(&io);
    test_xrpc_subscribe_packet_build(&packet, MR_XRPC_MSG_SUBSCRIBE, 1100U,
                                     50U | MR_XRPC_SUBSCRIBE_CONTINUOUS);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.type, MR_XRPC_MSG_RESPONSE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, -MR_EEXIST);

    /* Check zero period */
    test_xrpc_output_reset(&io);
    test_xrpc_subscribe_packet_build(&packet, MR_XRPC_MSG_SUBSCRIBE, 1101U, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, -MR_EINVAL);

    /* Check subscription remains active */
    test_xrpc_output_reset(&io);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_poll(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.type, MR_XRPC_MSG_STREAM);
    MR_TEST_EXPECT_EQ_UINT(response.session, 1100U);

    /* Cancel the continuous subscription */
    test_xrpc_output_reset(&io);
    test_xrpc_subscribe_packet_build(&packet, MR_XRPC_MSG_UNSUBSCRIBE, 1100U,
                                     0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, 0);
    test_xrpc_output_reset(&io);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_poll(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);

    /* Check unknown cancellation */
    test_xrpc_output_reset(&io);
    test_xrpc_subscribe_packet_build(&packet, MR_XRPC_MSG_UNSUBSCRIBE, 1100U,
                                     0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, -MR_ENOENT);

    /* Check cancellation payload */
    test_xrpc_output_reset(&io);
    payload[0] = 0U;
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_UNSUBSCRIBE, 0U, 1102U, 1U, 3U,
                           payload, 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, -MR_EINVAL);

    /* Check periodic wait */
    test_xrpc_output_reset(&io);
    test_xrpc_subscribe_packet_build(&packet, MR_XRPC_MSG_SUBSCRIBE, 1200U,
                                     50U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, 0);
    test_xrpc_output_reset(&io);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_poll(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 3U);

    /* Check slot recycle */
    test_xrpc_subscribe_packet_build(&packet, MR_XRPC_MSG_UNSUBSCRIBE, 1200U,
                                     0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, 0);
    test_xrpc_output_reset(&io);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_poll(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);

    /* Check slot reuse */
    test_xrpc_output_reset(&io);
    test_xrpc_subscribe_packet_build(&packet, MR_XRPC_MSG_SUBSCRIBE, 1200U,
                                     50U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, 0);
    test_xrpc_subscribe_packet_build(&packet, MR_XRPC_MSG_UNSUBSCRIBE, 1200U,
                                     0U);

    /* Feed RPC input */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, ping_log_and_unknown_types) {
    const mr_uint32_t bad_log_sizes[] = {0U, 1U, 3U};
    mr_uint8_t payload[64];
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;
    mr_uint32_t i;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Exchange RPC message */
    payload[0] = 0U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 900U, 1U, 3U, payload, 1U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 900U, -MR_EINVAL), MR_TRUE);
    test_xrpc_mode = TEST_XRPC_MODE_ERROR;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 901U, 1U, 3U, MR_NULL, 0U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 901U, -MR_EIO), MR_TRUE);
    test_xrpc_mode = TEST_XRPC_MODE_DIRECT_REPLY;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 902U, 1U, 3U, MR_NULL, 0U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 902U, 23), MR_TRUE);

    /* Copy test data */
    test_xrpc_mode = TEST_XRPC_MODE_NORMAL;
    payload[0] = 3U;
    mr_memcpy(payload + 1U, "log", 3U);
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_ONEWAY, 0U,
                                             903U, 1U, 4U, payload, 4U),
                          0);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_log.msg.size, 3U);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_last_log.msg.data[2], 'g');

    /* Check ping log and unknown types */
    for (i = 0U; i < MR_ARRAY_SIZE(bad_log_sizes); i++) {
        payload[0] = (i == 1U) ? 49U : 1U;
        if (i == 2U) {
            payload[1] = 'x';
            payload[2] = 'y';
        }
        MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_ONEWAY,
                                                 0U, 910U + i, 1U, 4U, payload,
                                                 bad_log_sizes[i]),
                              0);
        MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    }

    /* Exchange RPC message */
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 920U, 99U, 99U, MR_NULL, 0U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 920U, -MR_ENOSYS), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_ONEWAY, 0U,
                                             921U, 99U, 99U, MR_NULL, 0U),
                          0);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_RESPONSE,
                                             0U, 922U, 1U, 3U, MR_NULL, 0U),
                          0);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, delete_with_held_session) {
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    test_xrpc_mode = TEST_XRPC_MODE_HOLD;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 1001U, 1U, 3U, MR_NULL, 0U),
                          0);
    if (MR_CFG_MODULE_XRPC_SESSION_NUM == 1U) {
        MR_TEST_EXPECT_EQ_UINT(test_xrpc_held_count, 0U);
        MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1001U, -MR_EBUSY),
                              MR_TRUE);
        MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
        MR_TEST_EXPECT_EQ_PTR(xrpc.ops, MR_NULL);
        return;
    }
    MR_TEST_ASSERT_EQ_UINT(test_xrpc_held_count, 1U);

    /* Check held session lifetime */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, &test_xrpc_ops);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_drop(test_xrpc_held[0]), 0);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, MR_NULL);
}

MR_TEST(xrpc, external_session_delivery) {
    test_xrpc_owner_t owner;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&owner, 0, sizeof(owner));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, MR_NULL, MR_NULL), 0);

    /* Check local request result */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.session.request.type = MR_XRPC_MSG_REQUEST;
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 0U);
    MR_TEST_EXPECT_EQ_INT(owner.result, 10);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);

    /* Check oneway release */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.session.request.type = MR_XRPC_MSG_ONEWAY;
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 2U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 2U);
    MR_TEST_EXPECT_EQ_INT(owner.result, 10);

    /* Check continuous repoll */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.session.request.type = MR_XRPC_MSG_SUBSCRIBE;
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;
    owner.session.request.value.subscribe = 1U | MR_XRPC_SUBSCRIBE_CONTINUOUS;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 3U);
    MR_TEST_EXPECT_EQ_INT(owner.result, 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_poll(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 4U);
    MR_TEST_EXPECT_EQ_INT(owner.result, 10);

    /* Cancel RPC session */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_cancel(&owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 3U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, external_cancel_during_complete) {
    test_xrpc_owner_t owner;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&owner, 0, sizeof(owner));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, MR_NULL, MR_NULL), 0);

    /* Check callback cancellation */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.cancel_on_complete = MR_TRUE;
    owner.session.request.type = MR_XRPC_MSG_REQUEST;
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_INT(owner.cancel_result, 0);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count_after_cancel, 0U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, MR_NULL);
}

MR_TEST(xrpc, external_empty_stream) {
    test_xrpc_owner_t owner;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&owner, 0, sizeof(owner));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, MR_NULL, MR_NULL), 0);

    /* Enable first stream */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.session.request.type = MR_XRPC_MSG_SUBSCRIBE;
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;
    owner.session.request.value.subscribe = 1U | MR_XRPC_SUBSCRIBE_CONTINUOUS;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);

    /* Check empty stream wait */
    test_xrpc_mode = TEST_XRPC_MODE_EMPTY_STREAM;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_poll(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 1U);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 0U);
    MR_TEST_EXPECT_EQ_INT(owner.session.state, MR_XRPC_SESSION_STATE_PENDING);
    MR_TEST_ASSERT_NE_PTR(owner.session.sub, MR_NULL);
    MR_TEST_EXPECT_EQ_INT(owner.session.sub->state, MR_XRPC_SUB_STATE_WAITING);
    MR_TEST_EXPECT_EQ_INT(owner.session.request.type, MR_XRPC_MSG_STREAM);
    MR_TEST_EXPECT_EQ_INT(owner.session.result, 0);
    MR_TEST_EXPECT_EQ_UINT(owner.session.response.size, 0U);

    /* Check waiting cancellation */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_cancel(&owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, external_compact_codec) {
    test_xrpc_owner_t owner;
    mr_uint8_t *payload;
    mr_uint32_t count;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&owner, 0, sizeof(owner));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, MR_NULL, MR_NULL), 0);

    /* Check compact codec */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    payload = owner.req_buf;
    mr_xrpc_session_set_request(&owner.session, MR_XRPC_MSG_REQUEST, 1U, 0U,
                                owner.req_buf, test_xrpc_mix_payload(payload),
                                sizeof(owner.req_buf));
    mr_xrpc_session_set_response(&owner.session, owner.resp_buf,
                                 sizeof(owner.resp_buf));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);

    /* Execute RPC request */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_mix.title.size, 3U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_mix.count, 0x12345678U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_mix.blob.size, 3U);
    MR_TEST_EXPECT_EQ_INT(owner.result, 7);
    MR_TEST_EXPECT_EQ_UINT(owner.session.response.size, 14U);
    payload = (mr_uint8_t *)owner.session.response.payload;
    MR_TEST_EXPECT_EQ_UINT(payload[0], 2U);
    MR_TEST_EXPECT_EQ_UINT(payload[1], 'o');
    MR_TEST_EXPECT_EQ_UINT(payload[2], 'k');
    mr_memcpy(&count, payload + 3U, sizeof(count));
    MR_TEST_EXPECT_EQ_UINT(count, 0x12345679U);
    MR_TEST_EXPECT_EQ_UINT(payload[7], 3U);
    MR_TEST_EXPECT_EQ_UINT(payload[8], 'a');
    MR_TEST_EXPECT_EQ_UINT(payload[11], 2U);
    MR_TEST_EXPECT_EQ_UINT(payload[13], 0x5aU);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);

    /* Check invalid compact request */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    mr_xrpc_session_set_request(&owner.session, MR_XRPC_MSG_REQUEST, 1U, 0U,
                                owner.req_buf, 1U, sizeof(owner.req_buf));
    mr_xrpc_session_set_response(&owner.session, owner.resp_buf,
                                 sizeof(owner.resp_buf));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 1U);
    MR_TEST_EXPECT_EQ_INT(owner.result, -MR_EINVAL);
    MR_TEST_EXPECT_EQ_UINT(owner.session.response.size, 0U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 2U);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, dynamic_session_compact_codec) {
    mr_uint8_t payload[128], compact[14];
    const mr_uint8_t *response_payload;
    test_xrpc_dynamic_owner_t owner;
    mr_xrpc_frame_t response;
    mr_uint32_t size, count;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Init test data */
    owner = (test_xrpc_dynamic_owner_t){0};
    xrpc = (mr_xrpc_t){0};

#if defined(MR_USE_MALLOC)
    mr_size_t used_before;
#endif /* defined(MR_USE_MALLOC) */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    used_before = mr_heap_information(MR_FALSE).used_bytes;
#endif /* defined(MR_USE_MALLOC) */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Check dynamic compact codec */
    size = test_xrpc_mix_payload(payload);
    io.send_error = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             MR_XRPC_FRAME_FLAG_CHECKSUM, 1303U,
                                             1U, 0U, payload, size),
                          -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_dynamic_submit(&xrpc, &owner, 0U, payload, size), 0);
    /* Check input ownership */
    mr_memset(payload, 0, sizeof(payload));
    MR_TEST_EXPECT_EQ_INT(owner.session->state, MR_XRPC_SESSION_STATE_PENDING);
    MR_TEST_EXPECT_EQ_PTR(owner.session->ops, &test_xrpc_dynamic_ops);
    MR_TEST_EXPECT_EQ_PTR(owner.session->owner, &owner);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), -MR_EIO);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 0U);
    MR_TEST_EXPECT_EQ_INT(owner.result, 7);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_mix.title.size, 3U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_mix.count, 0x12345678U);
    MR_TEST_ASSERT_EQ_INT(owner.session->state, MR_XRPC_SESSION_STATE_READY);
    MR_TEST_EXPECT_EQ_INT(owner.session->result, 7);
    MR_TEST_ASSERT_EQ_UINT(owner.session->response.size, sizeof(compact));
    mr_memcpy(compact, owner.session->response.payload, sizeof(compact));
    mr_memcpy(&count, compact + 3U, sizeof(count));
    MR_TEST_EXPECT_EQ_UINT(count, 0x12345679U);
    MR_TEST_EXPECT_EQ_UINT(compact[0], 2U);
    MR_TEST_EXPECT_EQ_UINT(compact[13], 0x5aU);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_consume(owner.session), 0);
    MR_TEST_EXPECT_EQ_PTR(owner.session, MR_NULL);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);

    /* Check dynamic session compact codec */
    MR_TEST_EXPECT_EQ_INT(owner.callback_failed, MR_FALSE);

    /* Check remote recovery */
    io.send_error = 0;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_flush(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(response.value.result, 7);
    MR_TEST_ASSERT_EQ_UINT(response.payload_size, sizeof(compact));
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(response_payload, compact, sizeof(compact)),
                          0);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 2U);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    MR_TEST_EXPECT_EQ_UINT(mr_heap_information(MR_FALSE).used_bytes,
                           used_before);
#endif /* defined(MR_USE_MALLOC) */
}

MR_TEST(xrpc, dynamic_session_lifecycle) {
    test_xrpc_dynamic_owner_t owner, rejected;
    mr_xrpc_session_t *held;
    mr_xrpc_t xrpc;
    mr_uint32_t i;
#if defined(MR_USE_MALLOC)
    mr_size_t used_before;
#endif /* defined(MR_USE_MALLOC) */

    /* Init test state */
    owner = (test_xrpc_dynamic_owner_t){0};
    rejected = (test_xrpc_dynamic_owner_t){0};
    xrpc = (mr_xrpc_t){0};
    test_xrpc_entries_reset();
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    used_before = mr_heap_information(MR_FALSE).used_bytes;
#endif /* defined(MR_USE_MALLOC) */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, MR_NULL, MR_NULL), 0);

    /* Check dynamic cancellation */
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_dynamic_submit(&xrpc, &owner, 3U, MR_NULL, 0U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_cancel(owner.session), 0);
    MR_TEST_EXPECT_EQ_PTR(owner.session, MR_NULL);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 0U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);

    /* Check immediate consume */
    for (i = 0U; i < 16U; i++) {
        mr_memset(&owner, 0, sizeof(owner));
        owner.consume_on_complete = MR_TRUE;
        MR_TEST_ASSERT_EQ_INT(
            test_xrpc_dynamic_submit(&xrpc, &owner, 3U, MR_NULL, 0U), 0);
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
        MR_TEST_EXPECT_EQ_PTR(owner.session, MR_NULL);
        MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
        MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);
        MR_TEST_EXPECT_EQ_INT(owner.result, 10);
        MR_TEST_EXPECT_EQ_INT(owner.consume_result, 0);
        MR_TEST_EXPECT_EQ_INT(owner.callback_failed, MR_FALSE);
    }

#if defined(MR_USE_MODULE_XRPC_HOOK)
    /* Init test data */
    {
        mr_err_t execute_result = -MR_EIO;
        const mr_xrpc_hook_t hook = {
            .wakeup = test_xrpc_dynamic_wakeup,
            .param = &execute_result,
        };
        static const mr_xrpc_hook_t idle_hook = {0};

        mr_memset(&owner, 0, sizeof(owner));
        owner.consume_on_complete = MR_TRUE;
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_hook_set(&xrpc, &hook), 0);
        /* Session may be freed by submit */
        MR_TEST_ASSERT_EQ_INT(
            test_xrpc_dynamic_submit(&xrpc, &owner, 3U, MR_NULL, 0U), 0);
        MR_TEST_EXPECT_EQ_INT(execute_result, 0);
        MR_TEST_EXPECT_EQ_PTR(owner.session, MR_NULL);
        MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
        MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);
        MR_TEST_EXPECT_EQ_INT(owner.consume_result, 0);
        MR_TEST_EXPECT_EQ_INT(owner.callback_failed, MR_FALSE);
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_hook_set(&xrpc, &idle_hook), 0);
    }
#endif /* defined(MR_USE_MODULE_XRPC_HOOK) */

    /* Check held allocation */
    mr_memset(&owner, 0, sizeof(owner));
    test_xrpc_mode = TEST_XRPC_MODE_HOLD;
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_dynamic_submit(&xrpc, &owner, 3U, MR_NULL, 0U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_UINT(test_xrpc_held_count, 1U);
    MR_TEST_ASSERT_EQ_PTR(test_xrpc_held[0], owner.session);

    /* Cancel RPC session */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_cancel(owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 0U);
    held = test_xrpc_held[0];
    test_xrpc_held[0] = MR_NULL;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_drop(held), 0);
    MR_TEST_EXPECT_EQ_PTR(owner.session, MR_NULL);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 0U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);
    MR_TEST_EXPECT_EQ_INT(owner.callback_failed, MR_FALSE);

    /* Check ready-session lifetime */
    mr_memset(&owner, 0, sizeof(owner));
    test_xrpc_mode = TEST_XRPC_MODE_NORMAL;
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_dynamic_submit(&xrpc, &owner, 3U, MR_NULL, 0U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_del(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(
        test_xrpc_dynamic_submit(&xrpc, &rejected, 3U, MR_NULL, 0U),
        -MR_ENOENT);
    MR_TEST_EXPECT_EQ_PTR(rejected.session, MR_NULL);
    MR_TEST_EXPECT_EQ_UINT(rejected.complete_count, 0U);
    MR_TEST_EXPECT_EQ_UINT(rejected.release_count, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_consume(owner.session), 0);
    MR_TEST_EXPECT_EQ_PTR(owner.session, MR_NULL);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    MR_TEST_EXPECT_EQ_UINT(mr_heap_information(MR_FALSE).used_bytes,
                           used_before);
#endif /* defined(MR_USE_MALLOC) */
}

MR_TEST(xrpc, local_dispatch_with_failed_transport) {
    test_xrpc_owner_t owners[2];
    mr_uint32_t calls, i;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(owners, 0, sizeof(owners));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Queue pending remote response */
    io.send_error = -MR_EIO;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             MR_XRPC_FRAME_FLAG_CHECKSUM, 1301U,
                                             1U, 3U, MR_NULL, 0U),
                          -MR_EIO);
    MR_TEST_ASSERT_NE_PTR(xrpc.send.session, MR_NULL);
    calls = io.send_calls;
    for (i = 0U; i < MR_ARRAY_SIZE(owners); i++) {
        mr_xrpc_session_init(&owners[i].session, &test_xrpc_external_ops,
                             &owners[i]);
        owners[i].session.request.type = MR_XRPC_MSG_REQUEST;
        owners[i].session.request.service = 1U;
        owners[i].session.request.method = 3U;
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owners[i].session), 0);
    }

    /* Check local dispatch */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), -MR_EIO);
    MR_TEST_EXPECT_EQ_UINT(io.send_calls, calls + 1U);
    MR_TEST_EXPECT_EQ_UINT(io.flush_calls, 0U);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 3U);
    for (i = 0U; i < MR_ARRAY_SIZE(owners); i++) {
        MR_TEST_EXPECT_EQ_UINT(owners[i].complete_count, 1U);
        MR_TEST_EXPECT_EQ_UINT(owners[i].release_count, 0U);
        MR_TEST_EXPECT_EQ_INT(owners[i].result, 10);
        MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_consume(&owners[i].session), 0);
        MR_TEST_EXPECT_EQ_UINT(owners[i].release_count, 1U);
    }

    /* Check send recovery */
    io.send_error = 0;
    io.limit = 3U;
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_flush(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1301U, 10), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 3U);
    MR_TEST_EXPECT_EQ_PTR(xrpc.send.session, MR_NULL);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, local_dispatch_after_partial_send_failure) {
    const mr_uint8_t *response_payload;
    test_xrpc_packet_t packet;
    mr_xrpc_frame_t response;
    mr_uint8_t payload[128];
    mr_uint32_t count, size;
    test_xrpc_owner_t owner;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&owner, 0, sizeof(owner));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Submit local during send failure */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.session.request.type = MR_XRPC_MSG_REQUEST;
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;
    io.submit_rpc = &xrpc;
    io.submit_on_error = &owner.session;

    /* Fail after response header */
    size = test_xrpc_mix_payload(payload);
    io.limit = 3U;
    io.error_after = TEST_XRPC_FRAME_SIZE + 5U;
    io.send_error = -MR_EIO;
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST,
                           MR_XRPC_FRAME_FLAG_CHECKSUM, 1302U, 1U, 0U, payload,
                           size);

    /* Feed RPC input */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), -MR_EIO);
    MR_TEST_ASSERT_NE_PTR(xrpc.send.session, MR_NULL);
    MR_TEST_EXPECT_EQ_UINT(xrpc.send.xfer.off, io.error_after);
    MR_TEST_EXPECT_EQ_UINT(xrpc.send.session->request.size, size);
    MR_TEST_EXPECT_EQ_UINT(xrpc.send.xfer.size,
                           TEST_XRPC_FRAME_SIZE + 14U + 2U);
    MR_TEST_EXPECT_EQ_UINT(io.size, io.error_after);

    /* The newly queued local request is deferred to the next batch and still
     * runs despite the ongoing transport failure. */
    MR_TEST_EXPECT_EQ_INT(io.submit_result, 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 0U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), -MR_EIO);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_INT(owner.result, 10);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);

    /* Resume partial response */
    io.send_error = 0;
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &response, &response_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(response.session, 1302U);
    MR_TEST_EXPECT_EQ_INT(response.value.result, 7);
    MR_TEST_EXPECT_EQ_UINT(response.payload_size, 14U);
    MR_TEST_EXPECT_EQ_UINT(response_payload[0], 2U);
    mr_memcpy(&count, response_payload + 3U, sizeof(count));
    MR_TEST_EXPECT_EQ_UINT(count, 0x12345679U);
    MR_TEST_EXPECT_EQ_UINT(response_payload[12], 0xa5U);
    MR_TEST_EXPECT_EQ_UINT(response_payload[13], 0x5aU);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 2U);
    MR_TEST_EXPECT_EQ_PTR(xrpc.send.session, MR_NULL);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, mixed_session_priority) {
    test_xrpc_packet_t packet;
    test_xrpc_owner_t owner;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&owner, 0, sizeof(owner));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Queue remote request */
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST, 0U, 1101U, 1U, 3U,
                           MR_NULL, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.session.request.type = MR_XRPC_MSG_REQUEST;
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);

    /* Check dispatch order */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_UINT(owner.entry_calls_at_complete, 1U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 2U);
    MR_TEST_EXPECT_EQ_INT(owner.result, 10);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1101U, 10), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, external_session_delete) {
    test_xrpc_owner_t ready_owner;
    test_xrpc_owner_t owner;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&ready_owner, 0, sizeof(ready_owner));
    mr_memset(&owner, 0, sizeof(owner));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Check delete pending session */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.session.request.type = MR_XRPC_MSG_REQUEST;
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 0U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, MR_NULL);

    /* Check ready result lifetime */
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    mr_xrpc_session_init(&ready_owner.session, &test_xrpc_external_ops,
                         &ready_owner);
    ready_owner.session.request.type = MR_XRPC_MSG_REQUEST;
    ready_owner.session.request.service = 1U;
    ready_owner.session.request.method = 3U;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &ready_owner.session), 0);

    /* Execute RPC request */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(ready_owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, &test_xrpc_ops);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_cancel(&ready_owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(ready_owner.release_count, 1U);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, MR_NULL);

    /* Check held xrpc lifetime */
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    test_xrpc_mode = TEST_XRPC_MODE_HOLD;
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.session.request.type = MR_XRPC_MSG_REQUEST;
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);

    /* Execute RPC request */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_ASSERT_EQ_UINT(test_xrpc_held_count, 1U);
    MR_TEST_EXPECT_EQ_PTR(test_xrpc_held[0], &owner.session);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, &test_xrpc_ops);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_session_drop(&owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 0U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 2U);
    MR_TEST_EXPECT_EQ_PTR(xrpc.ops, MR_NULL);
}

MR_TEST(xrpc, frame_header_rejections_and_resync) {
    const mr_uint8_t invalid_types[] = {
        MR_XRPC_MSG_RESPONSE,
        MR_XRPC_MSG_STREAM,
        0xffU,
    };
    test_xrpc_packet_t packet;
    mr_xrpc_frame_t frame;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;
    mr_uint32_t i;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Check invalid version */
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST, 0U, 1500U, 1U, 3U,
                           MR_NULL, 0U);
    mr_memcpy(&frame, packet.data, sizeof(frame));
    frame.version = 2U;
    frame.hdr_checksum = 0U;
    frame.hdr_checksum = test_xrpc_fletcher16(&frame, sizeof(frame));
    mr_memcpy(packet.data, &frame, sizeof(frame));

    /* Feed RPC input */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 0U);

    /* Reject inbound response types */
    for (i = 0U; i < MR_ARRAY_SIZE(invalid_types); i++) {
        test_xrpc_packet_build(&packet, (mr_xrpc_msg_type_t)invalid_types[i],
                               0U, 1501U + i, 1U, 3U, MR_NULL, 0U);
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                              packet.size);
        MR_TEST_EXPECT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
        MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
        MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 0U);
    }

    /* Check parser resync */
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 1510U, 1U, 3U, MR_NULL, 0U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1510U, 10), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, framed_request_byte_by_byte) {
    test_xrpc_packet_t packet;
    mr_uint8_t payload[128];
    mr_uint32_t size, i;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Reset test state */
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    mr_memset(&xrpc, 0, sizeof(xrpc));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Check fragmented input */
    size = test_xrpc_mix_payload(payload);
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_REQUEST,
                           MR_XRPC_FRAME_FLAG_CHECKSUM, 1520U, 1U, 0U, payload,
                           size);
    for (i = 0U; i < packet.size; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, &packet.data[i], 1U), 1);
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
        if ((i + 1U) < packet.size) {
            MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
        }
    }
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1520U, 7), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_last_mix.count, 0x12345678U);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 1U);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, external_submit_validation) {
    test_xrpc_owner_t owner;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&owner, 0, sizeof(owner));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, MR_NULL, MR_NULL), 0);
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    owner.session.request.service = 1U;
    owner.session.request.method = 3U;

    /* Check rejected ownership */
    owner.session.request.type = MR_XRPC_MSG_RESPONSE;
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_PTR(owner.session.xrpc, MR_NULL);
    owner.session.request.type = MR_XRPC_MSG_REQUEST;
    owner.session.request.payload = owner.req_buf;
    owner.session.request.capacity = 4U;
    owner.session.request.size = 5U;
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_PTR(owner.session.xrpc, MR_NULL);

    /* Check duplicate submit */
    owner.session.request.size = 0U;
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_INT(owner.result, 10);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, visibility_local_and_remote) {
    const mr_uint8_t *resp_payload;
    mr_uint32_t req_val, resp_val;
    mr_xrpc_frame_t resp_frame;
    test_xrpc_owner_t owner;
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&owner, 0, sizeof(owner));
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Check remote access rejection */
    req_val = 0x11223344U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 1600U, 1U, 5U, &req_val,
                                             sizeof(req_val)),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1600U, -MR_ENOSYS), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 0U);
    MR_TEST_EXPECT_EQ_UINT(xrpc.pool.used, 0U);

    /* Check local access */
    resp_val = 0U;
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    mr_xrpc_session_set_request(&owner.session, MR_XRPC_MSG_REQUEST, 1U, 5U,
                                &req_val, sizeof(req_val), sizeof(req_val));
    mr_xrpc_session_set_response(&owner.session, &resp_val, sizeof(resp_val));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(owner.result, 11);
    MR_TEST_EXPECT_EQ_UINT(owner.session.response.size, sizeof(resp_val));
    MR_TEST_EXPECT_EQ_UINT(resp_val, 0x11223344U ^ 0x55aa55aaU);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);

    /* Check remote access */
    req_val = 42U;
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 1601U, 1U, 6U, &req_val,
                                             sizeof(req_val)),
                          0);
    MR_TEST_ASSERT_EQ_INT(
        test_xrpc_response_read(&io, &resp_frame, &resp_payload), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(resp_frame.value.result, 12);
    MR_TEST_ASSERT_EQ_UINT(resp_frame.payload_size, sizeof(resp_val));
    mr_memcpy(&resp_val, resp_payload, sizeof(resp_val));
    MR_TEST_EXPECT_EQ_UINT(resp_val, 142U);

    /* Check local access rejection */
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    mr_xrpc_session_set_request(&owner.session, MR_XRPC_MSG_REQUEST, 1U, 6U,
                                &req_val, sizeof(req_val), sizeof(req_val));
    mr_xrpc_session_set_response(&owner.session, &resp_val, sizeof(resp_val));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(owner.result, -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_session_consume(&owner.session), 0);

    /* Check access mask */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_access_set(&xrpc, MR_XRPC_CALL_LOCAL), 0);
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_REQUEST,
                                             0U, 1602U, 1U, 3U, MR_NULL, 0U),
                          0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1602U, -MR_ENOSYS), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(xrpc.pool.used, 0U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, static_pool_and_independent_subs) {
    test_xrpc_packet_t packet;
    mr_uint8_t payload[128];
    test_xrpc_io_t io;
    mr_uint32_t size;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    MR_TEST_EXPECT_EQ_UINT(xrpc.pool.used, 0U);

    /* Check subscription pool use */
    size = test_xrpc_mix_payload(payload);
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_SUBSCRIBE, 0U, 1700U, 1U, 0U,
                           payload, size);
    test_xrpc_packet_set_subscribe(&packet, 50U | MR_XRPC_SUBSCRIBE_CONTINUOUS);

    /* Reset test state */
    test_xrpc_output_reset(&io);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1700U, 0), MR_TRUE);
    /* Check waiting pool use */
    MR_TEST_EXPECT_GT_UINT(xrpc.pool.used, 0U);
    MR_TEST_EXPECT_LT_UINT(xrpc.pool.used, 128U);

    /* Check stream pool release */
    test_xrpc_output_reset(&io);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_poll(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 1U);
    MR_TEST_EXPECT_LT_UINT(xrpc.pool.used, 128U);

    /* Check unsubscribe cleanup */
    test_xrpc_output_reset(&io);
    test_xrpc_packet_build(&packet, MR_XRPC_MSG_UNSUBSCRIBE, 0U, 1700U, 1U, 0U,
                           MR_NULL, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, packet.data, packet.size),
                          packet.size);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1700U, 0), MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(xrpc.pool.used, 0U);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, oneway_on_response_method) {
    test_xrpc_owner_t owner;
    mr_uint8_t payload[128];
    test_xrpc_io_t io;
    mr_uint32_t size;
    mr_xrpc_t xrpc;

    /* Remote ONEWAY to method with variable response must reserve & free safely */
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);
    size = test_xrpc_mix_payload(payload);
    MR_TEST_ASSERT_EQ_INT(test_xrpc_exchange(&xrpc, &io, MR_XRPC_MSG_ONEWAY, 0U,
                                             1750U, 1U, 0U, payload, size),
                          0);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 1U);
    MR_TEST_EXPECT_EQ_UINT(io.size, 0U);
    MR_TEST_EXPECT_EQ_UINT(xrpc.pool.used, 0U);

    /* Local ONEWAY without response buffer must reject with -MR_ENOMEM */
    mr_memset(&owner, 0, sizeof(owner));
    mr_memcpy(owner.req_buf, payload, size);
    mr_xrpc_session_init(&owner.session, &test_xrpc_external_ops, &owner);
    mr_xrpc_session_set_request(&owner.session, MR_XRPC_MSG_ONEWAY, 1U, 0U,
                                owner.req_buf, size, sizeof(owner.req_buf));
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_submit(&xrpc, &owner.session), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_UINT(test_xrpc_entry_calls, 1U);
    MR_TEST_EXPECT_EQ_UINT(owner.complete_count, 1U);
    MR_TEST_EXPECT_EQ_UINT(owner.release_count, 1U);
    MR_TEST_EXPECT_EQ_INT(owner.result, -MR_ENOMEM);

    /* Delete RPC instance */
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, pool_exhaustion_does_not_block_unsubscribe) {
    test_xrpc_packet_t req_pkt, unsub_pkt;
    mr_uint8_t payload[128];
    test_xrpc_io_t io;
    mr_uint32_t size;
    mr_xrpc_t xrpc;

    /* Init test data */
    mr_memset(&xrpc, 0, sizeof(xrpc));
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Shrink pool to 128 bytes so 1 mix subscription leaves < req_size free */
    xrpc.pool.size = 128U;
    /* The first word stores the size of the initial free block. */
    mr_memcpy(xrpc.pool.buf, &xrpc.pool.size, sizeof(xrpc.pool.size));

    /* Check session pool exhaustion */
    size = test_xrpc_mix_payload(payload);
    test_xrpc_packet_build(&req_pkt, MR_XRPC_MSG_SUBSCRIBE, 0U, 1760U, 1U, 0U,
                           payload, size);
    test_xrpc_packet_set_subscribe(&req_pkt, 50U);

    /* Feed RPC input */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, req_pkt.data, req_pkt.size),
                          req_pkt.size);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1760U, 0), MR_TRUE);
    MR_TEST_EXPECT_GT_UINT(xrpc.pool.used, 0U);

    /* Queue an oversized-for-free-pool request followed by UNSUBSCRIBE */
    test_xrpc_output_reset(&io);
    test_xrpc_packet_build(&req_pkt, MR_XRPC_MSG_REQUEST, 0U, 1761U, 1U, 0U,
                           payload, size);
    test_xrpc_packet_build(&unsub_pkt, MR_XRPC_MSG_UNSUBSCRIBE, 0U, 1760U, 1U,
                           0U, MR_NULL, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, req_pkt.data, req_pkt.size),
                          req_pkt.size);

    /* Feed RPC input */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, unsub_pkt.data, unsub_pkt.size),
                          unsub_pkt.size);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);

    /* Both frames must be processed: -MR_ENOMEM then UNSUBSCRIBE succeeds */
    MR_TEST_EXPECT_EQ_UINT(io.size, sizeof(mr_xrpc_frame_t) * 2U);
    MR_TEST_EXPECT_EQ_UINT(xrpc.pool.used, 0U);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}

MR_TEST(xrpc, discard_resyncs_on_truncated_frame) {
    test_xrpc_packet_t bad_pkt, good_pkt;
    mr_uint8_t junk[64];
    test_xrpc_io_t io;
    mr_xrpc_t xrpc;
    mr_uint32_t i;

    /* Init test data */
    mr_memset(&xrpc, 0, sizeof(xrpc));
    mr_memset(junk, 0x55, sizeof(junk));
    test_xrpc_io_reset(&io);
    test_xrpc_entries_reset();
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_init(&xrpc, &test_xrpc_ops, &io), 0);

    /* Case 1: rejected frame missing 1 payload byte, followed by byte-by-byte ping */
    test_xrpc_packet_build(&bad_pkt, MR_XRPC_MSG_REQUEST, 0U, 1801U, 99U, 99U,
                           junk, sizeof(junk));
    test_xrpc_packet_build(&good_pkt, MR_XRPC_MSG_REQUEST, 0U, 1802U, 1U, 3U,
                           MR_NULL, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, bad_pkt.data, bad_pkt.size - 1U),
                          bad_pkt.size - 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1801U, -MR_ENOSYS), MR_TRUE);

    /* Reset test state */
    test_xrpc_output_reset(&io);
    for (i = 0U; i < good_pkt.size; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, &good_pkt.data[i], 1U), 1);
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    }
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1802U, 10), MR_TRUE);

    /* Case 2: rejected frame missing checksum trailer, followed by byte-by-byte ping */
    test_xrpc_output_reset(&io);
    test_xrpc_packet_build(&bad_pkt, MR_XRPC_MSG_REQUEST,
                           MR_XRPC_FRAME_FLAG_CHECKSUM, 1803U, 99U, 99U, junk,
                           16U);
    test_xrpc_packet_build(&good_pkt, MR_XRPC_MSG_REQUEST, 0U, 1804U, 1U, 3U,
                           MR_NULL, 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, bad_pkt.data, bad_pkt.size - 2U),
                          bad_pkt.size - 2U);

    /* Execute RPC request */
    MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1803U, -MR_ENOSYS), MR_TRUE);

    /* Reset test state */
    test_xrpc_output_reset(&io);
    for (i = 0U; i < good_pkt.size; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_input(&xrpc, &good_pkt.data[i], 1U), 1);
        MR_TEST_ASSERT_EQ_INT(mr_xrpc_execute(&xrpc), 0);
    }
    MR_TEST_EXPECT_EQ_INT(test_xrpc_result_is(&io, 1804U, 10), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_xrpc_del(&xrpc), 0);
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_MODULE_XRPC) */
