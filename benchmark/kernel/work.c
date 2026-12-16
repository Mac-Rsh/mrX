/* SPDX-License-Identifier: Apache-2.0 */
#include "benchmark.h"
#if defined(MR_USE_WORK)
#include <mrX/kernel/mr_work.h>

struct dispatch {
    const mr_benchmark_t *bench;
    mr_uint32_t entered;
    mr_bool_t ran;
};

static void on_work(mr_work_t *work, void *param) {
    struct dispatch *ctx = param;
    ctx->entered = ctx->bench->now();
    ctx->ran = MR_TRUE;
    MR_IGNORE(work);
}

mr_bool_t bench_work(const mr_benchmark_t *bench) {
    struct dispatch ctx = {.bench = bench};
    mr_workqueue_t queue;
    mr_work_t work;
    mr_uint32_t i, a, b, c;
    mr_bool_t ok = MR_FALSE;

    if (mr_workqueue_init(&queue)) {
        return MR_FALSE;
    }
    if (mr_work_init(&work, on_work, &ctx)) {
        mr_workqueue_del(&queue);
        return MR_FALSE;
    }
    if (mr_work_bind(&work, &queue)) {
        goto out;
    }
    for (i = 0; i < bench->samples; i++) {
        ctx.ran = MR_FALSE;
        a = bench->now();
        if (mr_work_schedule(&work)) {
            goto out;
        }
        b = bench->now();
        if (mr_workqueue_execute(&queue)) {
            goto out;
        }
        c = bench->now();
        if (!ctx.ran) {
            goto out;
        }
        bench->emit("work.schedule", b - a, 1, 0);
        bench->emit("work.submit_to_entry", ctx.entered - a, 1, 0);
        bench->emit("work.execute", c - b, 1, 0);
    }
    ok = MR_TRUE;
out:
    mr_work_del(&work);
    mr_workqueue_del(&queue);
    return ok;
}
#endif
