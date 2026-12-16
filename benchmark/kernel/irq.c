/* SPDX-License-Identifier: Apache-2.0 */
#include "benchmark.h"
#include <mrX/port/mr_port_irq.h>

mr_bool_t bench_irq(const mr_benchmark_t *bench) {
    mr_uint32_t i, start, elapsed;
    int mask;

    for (i = 0; i < bench->samples; i++) {
        start = bench->now();
        mask = mr_port_irq_disable();
        mr_port_irq_enable(mask);
        elapsed = bench->now() - start;
        bench->emit("irq.disable_restore", elapsed, 1, 0);
    }
    return MR_TRUE;
}
