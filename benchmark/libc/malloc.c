/* SPDX-License-Identifier: Apache-2.0 */
#include "benchmark.h"
#if defined(MR_USE_MALLOC)
#include <mrX/libc/mr_malloc.h>

mr_bool_t bench_malloc(const mr_benchmark_t *bench) {
    void *blocks[64] = {0};
    mr_heap_info_t info;
    mr_uint32_t i, a, b, c;
    mr_bool_t ok = MR_FALSE;
    void *ptr;

    /* Leave alternating holes smaller than the probe allocation. */
    for (i = 0; i < 64; i++) {
        blocks[i] = mr_malloc(32 + (i % 4) * 16);
        if (!blocks[i]) {
            goto out;
        }
    }
    for (i = 0; i < 64; i += 2) {
        mr_free(blocks[i]);
        blocks[i] = MR_NULL;
    }
    info = mr_heap_information(MR_FALSE);
    if (bench->gauge) {
        bench->gauge("malloc.free_bytes", info.free_bytes);
        bench->gauge("malloc.largest_free_bytes", info.max_free_bytes);
        bench->gauge("malloc.fragmentation_permille", info.frag_ratio);
    }
    for (i = 0; i < bench->samples; i++) {
        a = bench->now();
        ptr = mr_malloc(128);
        b = bench->now();
        if (!ptr) {
            goto out;
        }
        mr_free(ptr);
        c = bench->now();
        bench->emit("malloc.alloc.128", b - a, 1, 0);
        bench->emit("malloc.free.128", c - b, 1, 0);
    }
    ok = MR_TRUE;
out:
    for (i = 0; i < 64; i++) {
        if (blocks[i]) {
            mr_free(blocks[i]);
        }
    }
    return ok;
}
#endif
