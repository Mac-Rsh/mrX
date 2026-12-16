/* SPDX-License-Identifier: Apache-2.0 */
#include <mrX/libc/mr_types.h>

extern int __real_mr_port_irq_disable(void);
extern void __real_mr_port_irq_enable(int mask);

/* The Windows port returns the previous nesting depth. Only observe the
 * outermost lock on the benchmark thread, excluding lock acquisition. */
static _Thread_local mr_uint32_t (*counter)(void);
static _Thread_local mr_uint32_t start, maximum;

void benchmark_irq_start(mr_uint32_t (*clock)(void)) {
    maximum = 0;
    counter = clock;
}

mr_uint32_t benchmark_irq_max(void) {
    counter = MR_NULL;
    return maximum;
}

int __wrap_mr_port_irq_disable(void) {
    int mask = __real_mr_port_irq_disable();
    if (counter && mask == 0) {
        start = counter();
    }
    return mask;
}

void __wrap_mr_port_irq_enable(int mask) {
    if (counter && mask == 0) {
        mr_uint32_t elapsed = counter() - start;
        if (elapsed > maximum) {
            maximum = elapsed;
        }
    }
    __real_mr_port_irq_enable(mask);
}
