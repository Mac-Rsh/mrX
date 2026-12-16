/* SPDX-License-Identifier: Apache-2.0 */
#include "benchmark.h"
#if defined(MR_USE_TIMER)
#include <mrX/kernel/mr_timer.h>

static void noop(mr_timer_t *timer, void *param) {
    MR_IGNORE(timer);
    MR_IGNORE(param);
}

/* Keep the background population alive across samples, outside timed regions. */
static mr_bool_t measure(const mr_benchmark_t *bench, unsigned count,
                         const char *first, const char *last, const char *stop) {
    static mr_timer_t timers[64];
    mr_timer_t probe;
    unsigned initialized = 0;
    mr_uint32_t i, a, b, c;
    mr_err_t start_ret, stop_ret;
    mr_bool_t ok = MR_FALSE;

    if (mr_timer_init(&probe, noop, MR_NULL, 100000)) {
        return MR_FALSE;
    }
    while (initialized < count) {
        mr_timer_t *timer = &timers[initialized];
        if (mr_timer_init(timer, noop, MR_NULL, 200000 + initialized)) {
            goto out;
        }
        initialized++;
        if (mr_timer_start(timer)) {
            goto out;
        }
    }
    for (i = 0; i < bench->samples; i++) {
        a = bench->now();
        start_ret = mr_timer_start(&probe);
        b = bench->now();
        stop_ret = mr_timer_stop(&probe);
        c = bench->now();
        if (start_ret || stop_ret) {
            goto out;
        }
        bench->emit(first, b - a, 1, 0);
        bench->emit(stop, c - b, 1, 0);
        if (count) {
            mr_timer_tick_set(&probe, 300000);
            a = bench->now();
            start_ret = mr_timer_start(&probe);
            b = bench->now();
            if (start_ret || mr_timer_stop(&probe)) {
                goto out;
            }
            bench->emit(last, b - a, 1, 0);
            mr_timer_tick_set(&probe, 100000);
        }
    }
    ok = MR_TRUE;
out:
    while (initialized) {
        mr_timer_del(&timers[--initialized]);
    }
    mr_timer_del(&probe);
    return ok;
}

#define MEASURE(n) measure(bench, n, "timer.start_first." #n, \
                           "timer.start_last." #n, "timer.stop." #n)
mr_bool_t bench_timer(const mr_benchmark_t *bench) {
    return MEASURE(0) && MEASURE(1) && MEASURE(16) && MEASURE(64);
}
#endif
