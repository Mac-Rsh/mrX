/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX.h>
#include <stdio.h>
#include <stdlib.h>

static volatile int _irq_nest = 0;
static volatile mr_uint64_t _hires_tick = 0;

int mr_port_irq_disable(void) {
    return _irq_nest++;
}

void mr_port_irq_enable(int mask) {
    _irq_nest = mask;
}

int mr_port_output(const char *buf, mr_size_t size) {
    return (int)fwrite(buf, 1U, (size_t)size, stdout);
}

void mr_port_assert(const char *file, int line, const char *expr) {
    fprintf(stderr, "[consumer] ASSERT failed at %s:%d (%s)\n", file, line,
            expr);
    abort();
}

void mr_port_clock_hires_tick_set(mr_uint64_t tick) {
    _hires_tick = tick;
}

mr_uint64_t mr_port_clock_hires_tick(void) {
    return ++_hires_tick;
}

void mr_port_clock_busy_wait(mr_uint32_t us) {
    MR_IGNORE(us);
}
