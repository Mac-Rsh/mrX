/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BENCHMARK_H
#define BENCHMARK_H

#include <mrX/mr_config.h>
#include <mrX/libc/mr_types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* now() is a free-running unsigned counter. A sample must span < 2^32 ticks.
 * emit() runs outside the measured region; bytes is payload per operation. */
typedef struct mr_benchmark {
    mr_uint32_t (*now)(void);
    void (*emit)(const char *metric, mr_uint32_t ticks, mr_uint32_t operations,
                 mr_uint32_t bytes);
    mr_uint32_t samples;
    void (*gauge)(const char *metric, mr_size_t value);
} mr_benchmark_t;

mr_bool_t bench_fifo(const mr_benchmark_t *bench);
mr_bool_t bench_irq(const mr_benchmark_t *bench);
mr_bool_t bench_malloc(const mr_benchmark_t *bench);
mr_bool_t bench_object(const mr_benchmark_t *bench);
mr_bool_t bench_slab(const mr_benchmark_t *bench);
mr_bool_t bench_timer(const mr_benchmark_t *bench);
mr_bool_t bench_vfs(const mr_benchmark_t *bench);
mr_bool_t bench_work(const mr_benchmark_t *bench);

/* NULL suite selects all cases; an empty selection is a failure. */
mr_bool_t mr_benchmark_run(const mr_benchmark_t *bench, const char *suite);

#ifdef __cplusplus
}
#endif
#endif
