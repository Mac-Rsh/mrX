/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_LOG)
/* Define the tag before including the log header so that the level macros
 * expand into real mr_log calls in this translation unit
 */
#ifndef MR_LOG_TAG
#define MR_LOG_TAG                      "log_deep"
#endif /* !defined(MR_LOG_TAG) */
#include <mrX/kernel/mr_log.h>

MR_TEST(log, mask_default) {
    /* Check log mask */
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), 0xffffffffU);
}

MR_TEST(log, mask_set_get) {
    /* Set log mask */
    mr_log_mask_set(0U);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0U);

    mr_log_mask_set(0x00000001U);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0x00000001U);

    mr_log_mask_set(0x0000001fU);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0x0000001fU);

    mr_log_mask_set(0xffffffffU);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), 0xffffffffU);
}

MR_TEST(log, mask_filter) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0U);
    mr_log(MR_LOG_LEVEL_ERR, "level_disabled %d", 1);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0U);

    mr_log_mask_set(MR_LOG_MASK(MR_LOG_LEVEL_ERR));
    mr_log(MR_LOG_LEVEL_ERR, "level_enabled %d\n", 1);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), MR_LOG_MASK(MR_LOG_LEVEL_ERR));

    mr_log_mask_set(0xffffffffU);
    mr_log(MR_LOG_LEVEL_WRN, "all_enabled %s\n", "test");
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0xffffffffU);

    mr_log_mask_set(MR_LOG_MASK(MR_LOG_LEVEL_INF)
                    | MR_LOG_MASK(MR_LOG_LEVEL_DBG));
    mr_log(MR_LOG_LEVEL_TRC, "trc_disabled");
    mr_log(MR_LOG_LEVEL_INF, "inf_enabled %x\n", 0x1234);
    mr_log(MR_LOG_LEVEL_DBG, "dbg_enabled %u\n", 42U);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), MR_LOG_MASK(MR_LOG_LEVEL_INF)
                                              | MR_LOG_MASK(MR_LOG_LEVEL_DBG));

    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, all_levels) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0xffffffffU);
    mr_log(MR_LOG_LEVEL_ERR, "err %d", 1);
    mr_log(MR_LOG_LEVEL_WRN, "wrn %s", "w");
    mr_log(MR_LOG_LEVEL_INF, "inf %u", 2U);
    mr_log(MR_LOG_LEVEL_DBG, "dbg %x", 0xab);
    mr_log(MR_LOG_LEVEL_TRC, "trc");
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, mask_bits_roundtrip) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0x00000001U);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0x00000001U);

    mr_log_mask_set(0x00000010U);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0x00000010U);

    mr_log_mask_set(0x00008000U);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0x00008000U);

    mr_log_mask_set(0x40000000U);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0x40000000U);

    mr_log_mask_set(0x80000000U);
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0x80000000U);

    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, mask_macro_values) {
    /* Check mask macro values */
    MR_TEST_ASSERT_EQ_UINT(MR_LOG_MASK(MR_LOG_LEVEL_ERR), 0x00000001U);
    MR_TEST_ASSERT_EQ_UINT(MR_LOG_MASK(MR_LOG_LEVEL_WRN), 0x00000002U);
    MR_TEST_ASSERT_EQ_UINT(MR_LOG_MASK(MR_LOG_LEVEL_INF), 0x00000004U);
    MR_TEST_ASSERT_EQ_UINT(MR_LOG_MASK(MR_LOG_LEVEL_DBG), 0x00000008U);
    MR_TEST_ASSERT_EQ_UINT(MR_LOG_MASK(MR_LOG_LEVEL_TRC), 0x00000010U);
    MR_TEST_ASSERT_EQ_UINT(MR_LOG_MASK(31), 0x80000000U);
}

MR_TEST(log, level_upper_boundary) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0xffffffffU);

    /* Level 31 is the last valid level and must pass the range check */
    mr_log(31U, "level_31_valid");
    /* Levels at and above 32 must be silently rejected */
    mr_log(32U, "level_32_invalid");
    mr_log(63U, "level_63_invalid");
    mr_log(0xffffffffU, "level_max_invalid");

    /* Set log mask */
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0xffffffffU);
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, null_fmt_all_levels) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0xffffffffU);
    mr_log(MR_LOG_LEVEL_ERR, MR_NULL);
    mr_log(MR_LOG_LEVEL_WRN, MR_NULL);
    mr_log(MR_LOG_LEVEL_INF, MR_NULL);
    mr_log(MR_LOG_LEVEL_DBG, MR_NULL);
    mr_log(MR_LOG_LEVEL_TRC, MR_NULL);
    mr_log(31U, MR_NULL);

    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0xffffffffU);
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, empty_fmt_all_levels) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0xffffffffU);
    mr_log(MR_LOG_LEVEL_ERR, "");
    mr_log(MR_LOG_LEVEL_WRN, "");
    mr_log(MR_LOG_LEVEL_INF, "");
    mr_log(MR_LOG_LEVEL_DBG, "");
    mr_log(MR_LOG_LEVEL_TRC, "");
    mr_log(31U, "");

    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0xffffffffU);
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, macros_no_args) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0xffffffffU);
    /* Empty variable argument list must compile with the GNU comma swap */
    MR_LOG_ERR("no_args_err");
    MR_LOG_WRN("no_args_wrn");
    MR_LOG_INF("no_args_inf");
    MR_LOG_DBG("no_args_dbg");
    MR_LOG_TRC("no_args_trc");

    /* Set log mask */
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0xffffffffU);
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, macros_with_args) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0xffffffffU);
    MR_LOG_ERR("err %d %s", -1, "e");
    MR_LOG_WRN("wrn %u %c", 1U, 'w');
    MR_LOG_INF("inf %x %p", 0xbeef, (void *)&saved);
    MR_LOG_DBG("dbg %lld %llu", 9223372036854775807LL, 18446744073709551615ULL);
    MR_LOG_TRC("trc %08d %s", -42, "pad");

    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0xffffffffU);
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, macros_long_message) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0xffffffffU);
    /* Messages far beyond the 64 byte printf buffer must be truncated
     * internally without overflowing or crashing
     */
    MR_LOG_INF("this_is_a_long_log_message_designed_to_exceed_the_sixty_four_"
               "byte_internal_printf_buffer_limit_for_truncation");
    MR_LOG_DBG("long_with_args %d %s %d %s %d %s %d %s %d %s", 1, "aa", 2, "bb",
               3, "cc", 4, "dd", 5, "ee");

    /* Set log mask */
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0xffffffffU);
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, macros_filter_err_only) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(MR_LOG_MASK(MR_LOG_LEVEL_ERR));
    /* Disabled levels must not emit anything, enabled ones must not
     * disturb the mask
     */
    MR_LOG_TRC("filtered_out");
    MR_LOG_DBG("filtered_out");
    MR_LOG_INF("filtered_out");
    MR_LOG_WRN("filtered_out");
    MR_LOG_ERR("filtered_in %d", 1);

    /* Set log mask */
    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), MR_LOG_MASK(MR_LOG_LEVEL_ERR));
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, macros_filter_trc_only) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(MR_LOG_MASK(MR_LOG_LEVEL_TRC));
    MR_LOG_ERR("filtered_out");
    MR_LOG_WRN("filtered_out");
    MR_LOG_INF("filtered_out");
    MR_LOG_DBG("filtered_out");
    MR_LOG_TRC("filtered_in %s", "trc");

    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), MR_LOG_MASK(MR_LOG_LEVEL_TRC));
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, direct_filter_boundary) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(MR_LOG_MASK(MR_LOG_LEVEL_TRC)
                    | MR_LOG_MASK(MR_LOG_LEVEL_DBG));
    mr_log(MR_LOG_LEVEL_ERR, "blocked_err");
    mr_log(MR_LOG_LEVEL_WRN, "blocked_wrn");
    mr_log(MR_LOG_LEVEL_INF, "blocked_inf");
    mr_log(MR_LOG_LEVEL_DBG, "allowed_dbg %d", 1);
    mr_log(MR_LOG_LEVEL_TRC, "allowed_trc %s", "t");

    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), MR_LOG_MASK(MR_LOG_LEVEL_TRC)
                                              | MR_LOG_MASK(MR_LOG_LEVEL_DBG));
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, interleave_with_printf) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0xffffffffU);
    /* Logging between printfs must leave the printf path intact, exact
     * return values prove the static format buffer is not corrupted
     */
    MR_TEST_ASSERT_EQ_INT(mr_printf("before %d|", 1), 9);
    MR_LOG_INF("between %d", 2);
    MR_TEST_ASSERT_EQ_INT(mr_printf("after %d|", 3), 8);

    /* Set log mask */
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

MR_TEST(log, many_args_and_percent) {
    mr_uint32_t saved;

    /* Check log mask */
    saved = mr_log_mask();

    /* Set log mask */
    mr_log_mask_set(0xffffffffU);
    MR_LOG_DBG("many %d %d %d %d %d %d %d %d", 1, 2, 3, 4, 5, 6, 7, 8);
    MR_LOG_WRN("percent %% %x %s", 0xff, "tail");
    MR_LOG_ERR("no_newline_at_all");

    MR_TEST_EXPECT_EQ_UINT(mr_log_mask(), 0xffffffffU);
    mr_log_mask_set(saved);
    MR_TEST_ASSERT_EQ_UINT(mr_log_mask(), saved);
}

#if defined(MR_USE_LOG_HOOK)
typedef struct log_hook_probe {
    const char *prefix;
    mr_uint32_t lock_count;
    mr_uint32_t prefix_count;
    mr_uint32_t unlock_count;
    mr_uint32_t order_ok;
    int locked;
} log_hook_probe_t;

static void log_hook_probe_lock(void *param) {
    log_hook_probe_t *probe = (log_hook_probe_t *)param;

    probe->lock_count++;
    probe->locked = 1;
}

static const char *log_hook_probe_prefix(void *param) {
    log_hook_probe_t *probe = (log_hook_probe_t *)param;

    probe->prefix_count++;
    if (probe->locked) {
        probe->order_ok++;
    }
    return probe->prefix;
}

static void log_hook_probe_unlock(void *param) {
    log_hook_probe_t *probe = (log_hook_probe_t *)param;

    probe->unlock_count++;
    probe->locked = 0;
}

MR_TEST(log, hook_prefix_and_lock) {
    log_hook_probe_t probe = {
        .prefix = "worker",
        .lock_count = 0U,
        .prefix_count = 0U,
        .unlock_count = 0U,
        .order_ok = 0U,
        .locked = 0,
    };
    const mr_log_hook_t hook = {
        .prefix = log_hook_probe_prefix,
        .lock = log_hook_probe_lock,
        .unlock = log_hook_probe_unlock,
        .param = &probe,
    };
    mr_uint32_t saved;

    saved = mr_log_mask();
    mr_log_mask_set(0xffffffffU);
    mr_log_hook_set(&hook);

    MR_LOG_INF("hooked_msg %d", 1);
    probe.prefix = "ISR";
    MR_LOG_WRN("isr_msg");

    mr_log_hook_set(MR_NULL);
    mr_log_mask_set(saved);

    MR_TEST_EXPECT_EQ_UINT(probe.lock_count, 2U);
    MR_TEST_EXPECT_EQ_UINT(probe.prefix_count, 2U);
    MR_TEST_EXPECT_EQ_UINT(probe.unlock_count, 2U);
    MR_TEST_EXPECT_EQ_UINT(probe.order_ok, 2U);
    MR_TEST_ASSERT_EQ_INT(probe.locked, 0);
}

MR_TEST(log, hook_skip_filtered_and_invalid) {
    log_hook_probe_t probe = {
        .prefix = "main",
        .lock_count = 0U,
        .prefix_count = 0U,
        .unlock_count = 0U,
        .order_ok = 0U,
        .locked = 0,
    };
    const mr_log_hook_t hook = {
        .prefix = log_hook_probe_prefix,
        .lock = log_hook_probe_lock,
        .unlock = log_hook_probe_unlock,
        .param = &probe,
    };
    mr_uint32_t saved;

    saved = mr_log_mask();
    mr_log_mask_set(MR_LOG_MASK(MR_LOG_LEVEL_ERR));
    mr_log_hook_set(&hook);

    /* Filtered level and invalid inputs must not invoke any hook */
    MR_LOG_INF("filtered_out");
    mr_log(32U, "invalid_level");
    mr_log(MR_LOG_LEVEL_ERR, MR_NULL);
    mr_log(MR_LOG_LEVEL_ERR, "");

    mr_log_hook_set(MR_NULL);
    mr_log_mask_set(saved);

    MR_TEST_EXPECT_EQ_UINT(probe.lock_count, 0U);
    MR_TEST_EXPECT_EQ_UINT(probe.prefix_count, 0U);
    MR_TEST_ASSERT_EQ_UINT(probe.unlock_count, 0U);
}

MR_TEST(log, hook_partial_and_clear) {
    log_hook_probe_t probe = {
        .prefix = MR_NULL,
        .lock_count = 0U,
        .prefix_count = 0U,
        .unlock_count = 0U,
        .order_ok = 0U,
        .locked = 0,
    };
    const mr_log_hook_t hook = {
        .prefix = log_hook_probe_prefix,
        .lock = MR_NULL,
        .unlock = MR_NULL,
        .param = &probe,
    };
    mr_uint32_t saved;

    saved = mr_log_mask();
    mr_log_mask_set(0xffffffffU);
    mr_log_hook_set(&hook);

    /* MR_NULL and empty prefix strings must be ignored safely */
    MR_LOG_INF("null_prefix");
    probe.prefix = "";
    MR_LOG_INF("empty_prefix");

    /* Clearing hook must stop invoking callbacks */
    mr_log_hook_set(MR_NULL);
    MR_LOG_INF("after_clear");

    mr_log_mask_set(saved);

    MR_TEST_EXPECT_EQ_UINT(probe.prefix_count, 2U);
    MR_TEST_EXPECT_EQ_UINT(probe.lock_count, 0U);
    MR_TEST_ASSERT_EQ_UINT(probe.unlock_count, 0U);
}
#endif /* defined(MR_USE_LOG_HOOK) */
#endif /* defined(MR_USE_LOG) */
#endif /* defined(MR_USE_TEST) */
