/* SPDX-License-Identifier: Apache-2.0 */
#include "benchmark.h"
#include <mrX/kernel/mr_fifo.h>

static mr_bool_t transfer(const mr_benchmark_t *bench, unsigned size,
                          const char *metric) {
    mr_fifo_t fifo;
    mr_uint8_t buf[256], data[256] = {0};
    mr_uint32_t i, j, start, elapsed, moved;

    if (!mr_fifo_init(&fifo, buf, sizeof(buf), 1)) {
        return MR_FALSE;
    }
    for (i = 0; i < bench->samples; i++) {
        moved = 0;
        start = bench->now();
        for (j = 0; j < 32; j++) {
            moved += mr_fifo_write(&fifo, data, size);
            moved += mr_fifo_read(&fifo, data, size);
        }
        elapsed = bench->now() - start;
        if (moved != 64 * size) {
            return MR_FALSE;
        }
        bench->emit(metric, elapsed, 32, size);
    }
    return MR_TRUE;
}

mr_bool_t bench_fifo(const mr_benchmark_t *bench) {
    return transfer(bench, 1, "fifo.roundtrip.1")
           && transfer(bench, 64, "fifo.roundtrip.64")
           && transfer(bench, 127, "fifo.roundtrip.127")
           && transfer(bench, 256, "fifo.roundtrip.256");
}
