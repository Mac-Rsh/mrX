/* SPDX-License-Identifier: Apache-2.0 */
#include <mrX/libc/mr_malloc.h>

extern void __real_mr_port_irq_enable(int mask);
static _Thread_local mr_bool_t reading;
static mr_size_t peak;

/* The allocator updates used_bytes under the port lock. Sample before release
 * so a transient allocation inside realloc is visible too. The lazy snapshot
 * itself takes the same nested lock, hence the per-thread recursion guard. */
void __wrap_mr_port_irq_enable(int mask) {
    if (!reading) {
        reading = MR_TRUE;
        mr_size_t used = mr_heap_information(MR_TRUE).used_bytes;
        if (used > peak) {
            peak = used;
        }
        reading = MR_FALSE;
    }
    __real_mr_port_irq_enable(mask);
}

mr_size_t benchmark_heap_peak(void) {
    return peak;
}
