/* SPDX-License-Identifier: Apache-2.0 */
#include <mrX.h>
#include "benchmark.h"
#include <stdio.h>
#include <windows.h>
#include <x86intrin.h>

/* Win64 TSC ticks are elapsed reference time, not core cycles. */
static mr_uint32_t now(void) {
    mr_uint32_t t;
    _mm_lfence();
    t = (mr_uint32_t)__rdtsc();
    _mm_lfence();
    return t;
}

static FILE *output;
/* Provided only by the separately linked IRQ profiling pass. */
extern void benchmark_irq_start(mr_uint32_t (*clock)(void)) __attribute__((weak));
extern mr_uint32_t benchmark_irq_max(void) __attribute__((weak));
extern mr_size_t benchmark_heap_peak(void) __attribute__((weak));

static void emit(const char *metric, mr_uint32_t ticks, mr_uint32_t operations,
                 mr_uint32_t bytes) {
    if (output && !benchmark_irq_start && !benchmark_heap_peak) {
        fprintf(output, "%s,%u,%u,%u\n", metric, ticks, operations, bytes);
    }
}

static void gauge(const char *metric, mr_size_t value) {
    fprintf(output, "%s,%llu,0,0\n", metric, (unsigned long long)value);
}

int main(int argc, char **argv) {
    const char *suite = argc > 1 ? argv[1] : NULL;
    mr_benchmark_t bench = {now, emit, 32, NULL};
    LARGE_INTEGER freq, before, after;
    unsigned long long start, end;
    mr_uint32_t a, elapsed, overhead = ~0U;
    mr_err_t ret;
    mr_bool_t ok;
    mr_heap_info_t initial;

    mr_user_init();
    if (benchmark_heap_peak) {
        initial = mr_heap_information(MR_TRUE);
    }
    /* This process owns the entire simulated filesystem. */
    if (!suite || !mr_strcmp(suite, "vfs")) {
        ret = mr_fs_umount("/");
        if ((ret && ret != -MR_ENOENT)
            || mr_fs_mount_root(MR_NULL, "ramfs", 0, MR_NULL)) {
            fputs("Cannot mount benchmark RAMFS\n", stderr);
            return 1;
        }
    }
    if (!mr_benchmark_run(&bench, suite)) {
        fputs("Benchmark warmup failed or no matching cases\n", stderr);
        return 1;
    }
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&before);
    start = __rdtsc();
    /* Calibrate under load: waking an idle core biases short operations. */
    do {
        a = bench.now();
        elapsed = bench.now() - a;
        if (elapsed < overhead) {
            overhead = elapsed;
        }
        QueryPerformanceCounter(&after);
    } while (after.QuadPart - before.QuadPart < freq.QuadPart / 10);
    end = __rdtsc();
    output = fopen(benchmark_heap_peak ? "heap.csv" :
                   benchmark_irq_start ? "irq.csv" : "samples.csv", "w");
    if (!output) {
        return 1;
    }
    fprintf(output, "tsc_hz,%.0f,0,0\n",
            (double)(end - start) * freq.QuadPart / (after.QuadPart - before.QuadPart));
    gauge("overhead_ticks", overhead);
    gauge("sizeof.object", sizeof(mr_object_t));
    gauge("sizeof.timer", sizeof(mr_timer_t));
    gauge("sizeof.work", sizeof(mr_work_t));
    gauge("sizeof.workqueue", sizeof(mr_workqueue_t));
    bench.samples = 1000;
    gauge("samples", bench.samples);
    bench.gauge = gauge;
    if (benchmark_irq_start) {
        benchmark_irq_start(now);
    }
    ok = mr_benchmark_run(&bench, suite);
    if (benchmark_irq_start) {
        gauge("irq.max_masked_ticks", benchmark_irq_max());
    }
    if (benchmark_heap_peak) {
        gauge("heap.reserved_bytes", MR_CFG_HEAP_SIZE);
        gauge("heap.used_after_init_bytes", initial.used_bytes);
        gauge("heap.peak_bytes", benchmark_heap_peak());
    }
    if (ferror(output)) {
        ok = MR_FALSE;
    }
    return fclose(output) == 0 && ok ? 0 : 1;
}
