/* SPDX-License-Identifier: Apache-2.0 */
#include "benchmark.h"
#include <mrX/kernel/mr_object.h>

static void release(mr_object_t *obj) {
    MR_IGNORE(obj);
}
MR_CLAZZES_DEFINE(bench_object, release, release, MR_NULL);

mr_bool_t bench_object(const mr_benchmark_t *bench) {
    mr_object_t obj;
    mr_uint32_t i, j, start, elapsed;

    if (mr_object_init(&obj, MR_CLAZZES_STATIK(bench_object))) {
        return MR_FALSE;
    }
    for (i = 0; i < bench->samples; i++) {
        start = bench->now();
        for (j = 0; j < 64; j++) {
            mr_object_put(mr_object_get(&obj));
        }
        elapsed = bench->now() - start;
        bench->emit("object.get_put", elapsed, 64, 0);
    }
    mr_object_del(&obj);
    return MR_TRUE;
}
