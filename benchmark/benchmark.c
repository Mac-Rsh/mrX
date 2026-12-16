/* SPDX-License-Identifier: Apache-2.0 */
#include "benchmark.h"
#include <mrX/libc/mr_string.h>

static const struct {
    const char *suite;
    mr_bool_t (*run)(const mr_benchmark_t *);
} cases[] = {
    {"fifo", bench_fifo},
    {"irq", bench_irq},
#if defined(MR_USE_MALLOC)
    {"malloc", bench_malloc},
#endif
    {"object", bench_object},
    {"slab", bench_slab},
#if defined(MR_USE_TIMER)
    {"timer", bench_timer},
#endif
#if defined(MR_USE_FS_RAMFS)
    {"vfs", bench_vfs},
#endif
#if defined(MR_USE_WORK)
    {"work", bench_work},
#endif
};

mr_bool_t mr_benchmark_run(const mr_benchmark_t *bench, const char *suite) {
    mr_size_t i;
    mr_bool_t matched = MR_FALSE;

    if (!bench || !bench->now || !bench->emit || !bench->samples) {
        return MR_FALSE;
    }
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        if (suite && mr_strcmp(suite, cases[i].suite)) {
            continue;
        }
        if (!cases[i].run(bench)) {
            return MR_FALSE;
        }
        matched = MR_TRUE;
    }
    return matched;
}
