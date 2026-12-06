/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#include <mrX/kernel/mr_clock.h>
#include <mrX/port/mr_port_irq.h>

static volatile mr_tick_t hook_ret;

MR_TEST(clock, increase) {
    mr_tick_t base;

    /* Check tick of clock */
    base = mr_clock_tick();
    mr_clock_increase(1);
    MR_TEST_ASSERT_NEAR(mr_clock_tick(), base, 5);
}

static void test_clock_reset(void) {
    hook_ret = 0;
}

static mr_tick_t clock_test_hook(void) {
    return hook_ret;
}

MR_TEST(clock, tickless) {
    mr_tick_t less;
    mr_err_t ret;

    /* Reset test state */
    test_clock_reset();

    /* Add clock hook */
    ret = mr_clock_hook_add(clock_test_hook);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check tickless interval */
    hook_ret = 3;
    less = mr_clock_tickless();
    MR_TEST_ASSERT_EQ_INT(less, 3);

    hook_ret = 7;
    less = mr_clock_tickless();
    MR_TEST_ASSERT_EQ_INT(less, 7);
}

MR_TEST(clock, tick_convert) {
    /* Check tick conversion */
    MR_TEST_ASSERT_EQ_INT(
        MR_TICK_MSEC(1),
        (mr_tick_t)(((mr_uint64_t)1 * MR_CFG_TICK_PER_SECOND) / 1000ULL));
    MR_TEST_ASSERT_EQ_INT(MR_TICK_MSEC(1000), MR_CFG_TICK_PER_SECOND);
    MR_TEST_ASSERT_EQ_INT(
        MR_TICK_USEC(1),
        (mr_tick_t)(((mr_uint64_t)1 * MR_CFG_TICK_PER_SECOND) / 1000000ULL));
    MR_TEST_ASSERT_EQ_INT(MR_TICK_USEC(1000000), MR_CFG_TICK_PER_SECOND);
}

MR_TEST(clock, uptime) {
    mr_uptime_t uptime;
    mr_uptime_t base;

    /* Check uptime of clock */
    base = mr_clock_uptime();
    mr_clock_increase(MR_CFG_TICK_PER_SECOND);
    uptime = mr_clock_uptime();

    /* Check clock uptime */
    MR_TEST_ASSERT_EQ_UINT(uptime - base, 1000);
}

MR_TEST(clock, busy_wait) {
    /* Wait for clock interval */
    mr_clock_busy_wait(0);
    mr_clock_busy_wait(1);
}

MR_TEST(clock, increase_zero) {
    mr_tick_t base, tick;
    int mask;

    /* Prevent the platform tick from advancing between samples. */
    mask = mr_port_irq_disable();
    base = mr_clock_tick();
    mr_clock_increase(0);
    tick = mr_clock_tick();
    mr_port_irq_enable(mask);

    /* Check zero tick increase */
    MR_TEST_ASSERT_EQ_UINT(tick, base);
}

#if defined(MR_USE_CLOCK_HIRES)
MR_TEST(clock, hires_tick_set_get) {
    mr_hires_tick_t before;
    mr_hires_tick_t after;

    /* Check high resolution tick */
    before = mr_clock_hires_tick();
    mr_clock_hires_tick_set(before);
    after = mr_clock_hires_tick();

    /* Restoring the current tick must not move time backwards or jump */
    MR_TEST_ASSERT_GE_UINT(after, before);
    MR_TEST_ASSERT_LT_UINT(after - before, MR_CFG_HIRES_TICK_PER_SECOND);
}

MR_TEST(clock, hires_tick2timestamp_frequency) {
    mr_hires_timestamp_t timestamp;

    /* Check high resolution */
    timestamp = mr_hires_tick2timestamp(MR_CFG_HIRES_TICK_PER_SECOND, 0);

    MR_TEST_ASSERT_EQ_INT(timestamp.year, 1970);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.millisecond, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.microsecond, 0);
}

MR_TEST(clock, hires_tick2timestamp) {
    const mr_hires_tick_t test_tick = 1725580800000000ULL;
    mr_hires_timestamp_t timestamp;
    const mr_uint8_t time_zone = 8;

    /* Check high resolution */
    timestamp = mr_hires_tick2timestamp(test_tick, time_zone);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 2024);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 9);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 6);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 8);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 0);
}

MR_TEST(clock, hires_tick2timestamp_subsecond) {
    const mr_hires_tick_t test_tick = 1234567ULL;
    mr_hires_timestamp_t timestamp;

    /* Check high resolution */
    timestamp = mr_hires_tick2timestamp(test_tick, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 1970);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.millisecond, 234);
    MR_TEST_ASSERT_EQ_INT(timestamp.microsecond, 567);
}

MR_TEST(clock, hires_tick2timestamp_leap_year) {
    const mr_hires_tick_t test_tick = 1709164800000000ULL;
    mr_hires_timestamp_t timestamp;

    /* Check high resolution */
    timestamp = mr_hires_tick2timestamp(test_tick, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 2024);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 2);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 29);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 0);
}

MR_TEST(clock, hires_tick2timestamp_negative_timezone) {
    const mr_hires_tick_t test_tick = 1725580800000000ULL;
    mr_hires_timestamp_t timestamp;

    /* Check high resolution */
    timestamp = mr_hires_tick2timestamp(test_tick, -5);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 2024);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 9);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 5);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 19);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 0);
}

MR_TEST(clock, hires_tick2timestamp_timezone_limit) {
    mr_hires_timestamp_t timestamp;

    /* Check high resolution */
    timestamp = mr_hires_tick2timestamp(0, 13);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 1970);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 12);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 0);

    timestamp = mr_hires_tick2timestamp(0, -13);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 1970);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 0);
}

#endif /* defined(MR_USE_CLOCK_HIRES) */

static mr_tick_t deep_clock_hook(void) {
    /* A constant positive tickless constraint */
    return 7;
}

MR_TEST(clock, deep_tick_convert_usec_rounding) {
    /* Check microsecond rounding */
    MR_TEST_ASSERT_EQ_UINT(MR_TICK_USEC(0), 0);
    MR_TEST_ASSERT_EQ_UINT(MR_TICK_USEC(1), 0);
    MR_TEST_ASSERT_EQ_UINT(
        MR_TICK_USEC(999),
        (mr_tick_t)(((mr_uint64_t)999 * MR_CFG_TICK_PER_SECOND) / 1000000ULL));
    MR_TEST_ASSERT_EQ_UINT(MR_TICK_USEC(1000), 1);
    MR_TEST_ASSERT_EQ_UINT(
        MR_TICK_USEC(1500),
        (mr_tick_t)(((mr_uint64_t)1500 * MR_CFG_TICK_PER_SECOND) / 1000000ULL));
    MR_TEST_ASSERT_EQ_UINT(
        MR_TICK_USEC(1999),
        (mr_tick_t)(((mr_uint64_t)1999 * MR_CFG_TICK_PER_SECOND) / 1000000ULL));
    MR_TEST_ASSERT_EQ_UINT(MR_TICK_USEC(2000), 2);
}

MR_TEST(clock, deep_tick_convert_msec_formula) {
    /* Check millisecond conversion */
    MR_TEST_ASSERT_EQ_UINT(MR_TICK_MSEC(0), 0);
    MR_TEST_ASSERT_EQ_UINT(
        MR_TICK_MSEC(1),
        (mr_tick_t)(((mr_uint64_t)1 * MR_CFG_TICK_PER_SECOND) / 1000ULL));
    MR_TEST_ASSERT_EQ_UINT(
        MR_TICK_MSEC(999),
        (mr_tick_t)(((mr_uint64_t)999 * MR_CFG_TICK_PER_SECOND) / 1000ULL));
    MR_TEST_ASSERT_EQ_UINT(
        MR_TICK_MSEC(1500),
        (mr_tick_t)(((mr_uint64_t)1500 * MR_CFG_TICK_PER_SECOND) / 1000ULL));
    MR_TEST_ASSERT_EQ_UINT(MR_TICK_MSEC(MR_CFG_TICK_PER_SECOND),
                           MR_CFG_TICK_PER_SECOND);
}

MR_TEST(clock, deep_uptime_small_increase) {
    mr_uptime_t base, now;
    mr_uint64_t diff;

    /* Check uptime of clock */
    base = mr_clock_uptime();
    mr_clock_increase(5);
    now = mr_clock_uptime();
    diff = now - base;

    /* Background ticks may only add time, never remove it */
    MR_TEST_EXPECT_GE_UINT(diff, 5);
    MR_TEST_EXPECT_LE_UINT(diff, 5 + 1000);
}

MR_TEST(clock, deep_hires_timestamp_epoch) {
    mr_hires_timestamp_t timestamp;

    /* Check high resolution */
    timestamp = mr_hires_tick2timestamp(0, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 1970);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.millisecond, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.microsecond, 0);
}

MR_TEST(clock, deep_hires_timestamp_leap_century) {
    mr_hires_timestamp_t timestamp;

    /* 951782400 seconds since epoch is 2000-02-29 00:00:00 UTC */
    timestamp = mr_hires_tick2timestamp(951782400000000ULL, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 2000);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 2);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 29);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 0);

    /* One day later is 2000-03-01 */
    timestamp = mr_hires_tick2timestamp(951868800000000ULL, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 2000);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 3);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 1);
}

MR_TEST(clock, deep_hires_timestamp_nonleap_century) {
    mr_hires_timestamp_t timestamp;

    /* 4107542400 seconds since epoch is 2100-03-01 00:00:00 UTC */
    timestamp = mr_hires_tick2timestamp(4107542400000000ULL, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 2100);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 3);
    /* Potential bug: a %4 only leap check would report 2100-02-29 */
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 1);
}

MR_TEST(clock, deep_hires_timestamp_year_rollover) {
    mr_hires_timestamp_t timestamp;

    /* The last microsecond of 1970 */
    timestamp = mr_hires_tick2timestamp(31535999999999ULL, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 1970);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 12);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 31);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 23);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 59);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 59);
    MR_TEST_ASSERT_EQ_INT(timestamp.millisecond, 999);
    MR_TEST_ASSERT_EQ_INT(timestamp.microsecond, 999);

    /* The first microsecond of 1971 */
    timestamp = mr_hires_tick2timestamp(31536000000000ULL, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 1971);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 0);
}

MR_TEST(clock, deep_hires_timestamp_subsecond_edges) {
    mr_hires_timestamp_t timestamp;

    /* Check high resolution */
    timestamp = mr_hires_tick2timestamp(1999999ULL, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.millisecond, 999);
    MR_TEST_ASSERT_EQ_INT(timestamp.microsecond, 999);

    timestamp = mr_hires_tick2timestamp(2000000ULL, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.second, 2);
    MR_TEST_ASSERT_EQ_INT(timestamp.millisecond, 0);
    MR_TEST_ASSERT_EQ_INT(timestamp.microsecond, 0);
}

MR_TEST(clock, deep_hires_timestamp_timezone_positive) {
    mr_hires_timestamp_t timestamp;

    /* One hour UTC with UTC +12 is 13:00 the same day */
    timestamp = mr_hires_tick2timestamp(3600000000ULL, 12);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 1970);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 1);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 13);

    /* Out of range zones clamp to +12 and give the same result */
    timestamp = mr_hires_tick2timestamp(3600000000ULL, 24);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 13);
}

MR_TEST(clock, deep_hires_timestamp_timezone_negative) {
    mr_hires_timestamp_t timestamp;

    /* One hour UTC with UTC -2 falls below the supported epoch */
    timestamp = mr_hires_tick2timestamp(3600000000ULL, -2);
    MR_TEST_EXPECT_EQ_INT(timestamp.year, 1970);
    MR_TEST_EXPECT_EQ_INT(timestamp.month, 1);
    MR_TEST_EXPECT_EQ_INT(timestamp.day, 1);
    MR_TEST_EXPECT_EQ_INT(timestamp.hour, 0);
}

MR_TEST(clock, deep_hires_timestamp_timezone_day_shift) {
    mr_hires_timestamp_t timestamp;

    /* 2024-09-06 00:00 UTC with UTC -8 is 2024-09-05 16:00 */
    timestamp = mr_hires_tick2timestamp(1725580800000000ULL, -8);
    MR_TEST_ASSERT_EQ_INT(timestamp.year, 2024);
    MR_TEST_ASSERT_EQ_INT(timestamp.month, 9);
    MR_TEST_ASSERT_EQ_INT(timestamp.day, 5);
    MR_TEST_ASSERT_EQ_INT(timestamp.hour, 16);
    MR_TEST_ASSERT_EQ_INT(timestamp.minute, 0);
}

MR_TEST(clock, deep_hook_capacity) {
    mr_err_t ret;

    /* Add clock hook */
    ret = mr_clock_hook_add(deep_clock_hook);
    if (ret == 0) {
        /* A registered hook must bound the reported tickless value */
        MR_TEST_EXPECT_LE_UINT(mr_clock_tickless(), 7);
    } else {
        /* With MR_CFG_CLOCK_HOOK_SIZE 2 the kernel timer and earlier
           tests already occupy every slot */
        MR_TEST_EXPECT_EQ_INT(ret, -MR_ENOMEM);
    }
}

MR_TEST(clock, deep_tick_wraparound_uptime) {
    mr_tick_t t_before, delta, t_after;
    mr_uptime_t up_before, up_after;
    mr_uint64_t diff;

    /* Check tick of clock */
    t_before = mr_clock_tick();
    up_before = mr_clock_uptime();

    /* Advance exactly ten ticks past the 32-bit wrap boundary */
    delta = (mr_tick_t)(0U - t_before) + 10U;
    mr_clock_increase(delta);

    /* Check tick of clock */
    t_after = mr_clock_tick();
    up_after = mr_clock_uptime();
    diff = up_after - up_before;

    /* The tick counter must have wrapped into a small value */
    MR_TEST_EXPECT_LT_UINT(t_after, 1000);
    /* Uptime must keep counting milliseconds across the wrap */
    MR_TEST_EXPECT_GE_UINT(diff, (mr_uint64_t)delta);
    MR_TEST_EXPECT_LE_UINT(diff, (mr_uint64_t)delta + 5000U);
}
#endif /* defined(MR_USE_TEST) */
