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

static mr_tick_t clock_test_hook(void) {
    return hook_ret;
}

MR_TEST(clock, tickless) {
    static mr_bool_t registered;
    mr_tick_t baseline;

    /* Hooks cannot be removed. Leave this one inactive between runs. */
    baseline = mr_clock_tickless();
    if (!registered) {
        MR_TEST_ASSERT_EQ_INT(mr_clock_hook_add(clock_test_hook), 0);
        registered = MR_TRUE;
    }
    hook_ret = 3;
    MR_TEST_EXPECT_EQ_UINT(mr_clock_tickless(), MR_MIN(baseline, 3U));
    hook_ret = 7;
    MR_TEST_EXPECT_EQ_UINT(mr_clock_tickless(), MR_MIN(baseline, 7U));
    hook_ret = 0;
    MR_TEST_EXPECT_EQ_UINT(mr_clock_tickless(), baseline);
}

MR_TEST(clock, tick_convert) {
    static const mr_uint32_t values[]
        = {0, 1, 999, 1000, 1500, 1999, 2000, 1000000, MR_UINT32_MAX};
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(values); i++) {
        mr_uint64_t scaled = (mr_uint64_t)values[i] * MR_CFG_TICK_PER_SECOND;
        MR_TEST_EXPECT_EQ_UINT(MR_TICK_USEC(values[i]),
                               (mr_tick_t)(scaled / 1000000U));
        MR_TEST_EXPECT_EQ_UINT(MR_TICK_MSEC(values[i]),
                               (mr_tick_t)(scaled / 1000U));
    }
    MR_TEST_EXPECT_EQ_UINT(MR_MSEC_TICK(MR_CFG_TICK_PER_SECOND), 1000);
    MR_TEST_EXPECT_EQ_UINT(MR_USEC_TICK(MR_CFG_TICK_PER_SECOND), 1000000);
    MR_TEST_EXPECT_EQ_UINT(MR_MSEC_TICK(MR_TICK_MAX),
                           MR_TICK_MAX * 1000ULL / MR_CFG_TICK_PER_SECOND);
    MR_TEST_EXPECT_EQ_UINT(MR_USEC_TICK(MR_TICK_MAX),
                           MR_TICK_MAX * 1000000ULL / MR_CFG_TICK_PER_SECOND);
}

MR_TEST(clock, increase) {
    static const mr_tick_t increments[] = {0, 1, 5, MR_CFG_TICK_PER_SECOND};
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(increments); i++) {
        mr_tick_t before, after;
        mr_uptime_t elapsed;
        int mask = mr_port_irq_disable();
        before = mr_clock_tick();
        elapsed = mr_clock_uptime();
        mr_clock_increase(increments[i]);
        after = mr_clock_tick();
        elapsed = mr_clock_uptime() - elapsed;
        mr_port_irq_enable(mask);

        MR_TEST_EXPECT_EQ_UINT(after - before, increments[i]);
        /* Millisecond snapshots may straddle a fractional tick. */
        MR_TEST_EXPECT_GE_UINT(elapsed, MR_MSEC_TICK(increments[i]));
        MR_TEST_EXPECT_LE_UINT(
            elapsed, (increments[i] * 1000ULL + MR_CFG_TICK_PER_SECOND - 1U)
                         / MR_CFG_TICK_PER_SECOND);
    }
}

MR_TEST(clock, deep_tick_wraparound_uptime) {
    mr_tick_t before, after;
    mr_uptime_t elapsed;
    int mask = mr_port_irq_disable();

    /* Start above zero so a maximum increment always crosses the boundary. */
    if (mr_clock_tick() == 0) {
        mr_clock_increase(1);
    }
    before = mr_clock_tick();
    elapsed = mr_clock_uptime();
    mr_clock_increase(MR_TICK_MAX);
    after = mr_clock_tick();
    elapsed = mr_clock_uptime() - elapsed;
    mr_port_irq_enable(mask);

    MR_TEST_EXPECT_EQ_UINT(after, before - 1U);
    MR_TEST_EXPECT_GE_UINT(elapsed, MR_MSEC_TICK(MR_TICK_MAX));
    MR_TEST_EXPECT_LE_UINT(elapsed,
                           (MR_TICK_MAX * 1000ULL + MR_CFG_TICK_PER_SECOND - 1U)
                               / MR_CFG_TICK_PER_SECOND);
}

#if defined(MR_USE_CLOCK_HIRES)
MR_TEST(clock, busy_wait) {
    mr_hires_tick_t before = mr_clock_hires_tick();
    mr_hires_tick_t after;

    mr_clock_busy_wait(0);
    mr_clock_busy_wait(2000);
    after = mr_clock_hires_tick();
    MR_TEST_EXPECT_GE_UINT(after, before);
    MR_TEST_EXPECT_GE_UINT(after - before,
                           MR_CFG_HIRES_TICK_PER_SECOND / 1000U);
}

MR_TEST(clock, hires_tick_set_get) {
    mr_hires_tick_t before = mr_clock_hires_tick();
    mr_hires_tick_t after;

    mr_clock_hires_tick_set(before);
    after = mr_clock_hires_tick();
    MR_TEST_ASSERT_GE_UINT(after, before);
    MR_TEST_ASSERT_LT_UINT(after - before, MR_CFG_HIRES_TICK_PER_SECOND);
}

MR_TEST(clock, hires_tick2timestamp) {
    static const struct {
        mr_uint64_t seconds;
        int zone;
        int year, month, day, hour, minute, second;
    } cases[] = {
        {          0,   0, 1970,  1,  1,  0,  0,  0},
        {          1,   0, 1970,  1,  1,  0,  0,  1},
        {   31535999,   0, 1970, 12, 31, 23, 59, 59},
        {   31536000,   0, 1971,  1,  1,  0,  0,  0},
        {  951782400,   0, 2000,  2, 29,  0,  0,  0},
        {  951868800,   0, 2000,  3,  1,  0,  0,  0},
        { 1709164800,   0, 2024,  2, 29,  0,  0,  0},
        {4107542399U,   0, 2100,  2, 28, 23, 59, 59},
        {4107542400U,   0, 2100,  3,  1,  0,  0,  0},
        /* Clamp the zone independently of the lower bound at the epoch. */
        {          0,  13, 1970,  1,  1, 12,  0,  0},
        {       3600,  -2, 1970,  1,  1,  0,  0,  0},
        {       3600,  12, 1970,  1,  1, 13,  0,  0},
        {      86400, -13, 1970,  1,  1, 12,  0,  0},
        {   31535999,   1, 1971,  1,  1,  0, 59, 59},
        { 1725580800,   8, 2024,  9,  6,  8,  0,  0},
        { 1725580800,  -5, 2024,  9,  5, 19,  0,  0},
    };
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
        mr_hires_timestamp_t t = mr_hires_tick2timestamp(
            cases[i].seconds * MR_CFG_HIRES_TICK_PER_SECOND, cases[i].zone);
        MR_TEST_EXPECT_EQ_INT(t.year, cases[i].year);
        MR_TEST_EXPECT_EQ_INT(t.month, cases[i].month);
        MR_TEST_EXPECT_EQ_INT(t.day, cases[i].day);
        MR_TEST_EXPECT_EQ_INT(t.hour, cases[i].hour);
        MR_TEST_EXPECT_EQ_INT(t.minute, cases[i].minute);
        MR_TEST_EXPECT_EQ_INT(t.second, cases[i].second);
        MR_TEST_EXPECT_EQ_INT(t.millisecond, 0);
        MR_TEST_EXPECT_EQ_INT(t.microsecond, 0);
        if (*__test_status != __MR_TEST_MAGIC_PASS) {
            mr_printf("UTC seconds=%llu, zone=%d\n",
                      (unsigned long long)cases[i].seconds, cases[i].zone);
            return;
        }
    }
}

MR_TEST(clock, hires_tick2timestamp_subsecond) {
    const mr_hires_tick_t hz = MR_CFG_HIRES_TICK_PER_SECOND;
    const mr_hires_tick_t ticks[]
        = {hz, hz + hz * 234567 / 1000000, 2 * hz - 1, 2 * hz};
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(ticks); i++) {
        mr_hires_timestamp_t t = mr_hires_tick2timestamp(ticks[i], 0);
        mr_uint64_t us = ticks[i] * 1000000 / hz;
        MR_TEST_EXPECT_EQ_UINT(t.second, us / 1000000);
        MR_TEST_EXPECT_EQ_UINT(t.millisecond, us / 1000 % 1000);
        MR_TEST_EXPECT_EQ_UINT(t.microsecond, us % 1000);
    }
}
#endif /* defined(MR_USE_CLOCK_HIRES) */
#endif /* defined(MR_USE_TEST) */
