/* SPDX-License-Identifier: Apache-2.0 */
#include "benchmark.h"
#include <mrX/kernel/mr_slab.h>

mr_bool_t bench_slab(const mr_benchmark_t *bench) {
    mr_atomic_t map[MR_SLAB_MAP_SIZE(16) / sizeof(mr_atomic_t)];
    mr_uint32_t storage[16][8];
    mr_slab_t slab;
    mr_uint32_t i, j, a, b, c;
    void *ptr[16];

    if (mr_slab_init(&slab, map, sizeof(map), storage, sizeof(storage[0]), 16) != 16) {
        return MR_FALSE;
    }
    for (i = 0; i < bench->samples; i++) {
        a = bench->now();
        for (j = 0; j < 16; j++) {
            ptr[j] = mr_slab_alloc(&slab);
        }
        b = bench->now();
        for (j = 0; j < 16; j++) {
            if (!ptr[j]) {
                return MR_FALSE;
            }
            mr_slab_free(&slab, ptr[j]);
        }
        c = bench->now();
        bench->emit("slab.alloc.32", b - a, 16, 0);
        bench->emit("slab.free.32", c - b, 16, 0);
    }
    return MR_TRUE;
}
