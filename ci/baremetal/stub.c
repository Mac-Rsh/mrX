/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX.h>
#include <mrX/port/mr_port_cache.h>
#include <mrX/test/mr_test.h>
#include <stdarg.h>

static volatile int _irq_nest = 0;
static volatile mr_uint64_t _hires_tick = 0;

int mr_port_irq_disable(void) {
    return _irq_nest++;
}

void mr_port_irq_enable(int mask) {
    _irq_nest = mask;
}

int mr_port_output(const char *buf, mr_size_t size) {
    MR_IGNORE(buf);
    return (int)size;
}

void mr_port_assert(const char *file, int line, const char *expr) {
    MR_IGNORE(file);
    MR_IGNORE(line);
    MR_IGNORE(expr);
    for (;;) {
    }
}

void mr_port_clock_hires_tick_set(mr_uint64_t tick) {
    _hires_tick = tick;
}

mr_uint64_t mr_port_clock_hires_tick(void) {
    return _hires_tick;
}

void mr_port_clock_busy_wait(mr_uint32_t us) {
    MR_IGNORE(us);
}

void mr_port_trace(mr_uint64_t timestamp, mr_uint32_t type,
                   const char *tag, const char *name,
                   const mr_uintptr_t *args, mr_size_t argc) {
    MR_IGNORE(timestamp);
    MR_IGNORE(type);
    MR_IGNORE(tag);
    MR_IGNORE(name);
    MR_IGNORE(args);
    MR_IGNORE(argc);
}

#if defined(MR_USE_DCACHE)
mr_err_t mr_port_dcache_enable(void) {
    return 0;
}
mr_err_t mr_port_dcache_disable(void) {
    return 0;
}
mr_size_t mr_port_dcache_line_size(void) { return 0; }
mr_err_t mr_port_dcache_clean(const void *addr, mr_size_t size) {
    MR_IGNORE(addr);
    MR_IGNORE(size);
    return 0;
}
mr_err_t mr_port_dcache_invalidate(const void *addr, mr_size_t size) {
    MR_IGNORE(addr);
    MR_IGNORE(size);
    return 0;
}
mr_err_t mr_port_dcache_clean_invalidate(const void *addr, mr_size_t size) {
    MR_IGNORE(addr);
    MR_IGNORE(size);
    return 0;
}
mr_err_t mr_port_dcache_clean_all(void) {
    return 0;
}
mr_err_t mr_port_dcache_invalidate_all(void) {
    return 0;
}
mr_err_t mr_port_dcache_clean_invalidate_all(void) {
    return 0;
}
#endif /* defined(MR_USE_DCACHE) */

#if defined(MR_USE_ICACHE)
mr_err_t mr_port_icache_enable(void) {
    return 0;
}
mr_err_t mr_port_icache_disable(void) {
    return 0;
}
mr_size_t mr_port_icache_line_size(void) { return 0; }
mr_err_t mr_port_icache_invalidate(const void *addr, mr_size_t size) {
    MR_IGNORE(addr);
    MR_IGNORE(size);
    return 0;
}
mr_err_t mr_port_icache_invalidate_all(void) {
    return 0;
}
#endif /* defined(MR_USE_ICACHE) */

/* Freestanding compiler-emitted libc primitives */
void *memcpy(void *dst, const void *src, mr_size_t n) {
    mr_uint8_t *d = (mr_uint8_t *)dst;
    const mr_uint8_t *s = (const mr_uint8_t *)src;
    while (n--) {
        *d++ = *s++;
    }
    return dst;
}

void *memmove(void *dst, const void *src, mr_size_t n) {
    mr_uint8_t *d = (mr_uint8_t *)dst;
    const mr_uint8_t *s = (const mr_uint8_t *)src;
    if (d < s) {
        while (n--) {
            *d++ = *s++;
        }
    } else if (d > s) {
        d += n;
        s += n;
        while (n--) {
            *--d = *--s;
        }
    }
    return dst;
}

void *memset(void *dst, int c, mr_size_t n) {
    mr_uint8_t *d = (mr_uint8_t *)dst;
    while (n--) {
        *d++ = (mr_uint8_t)c;
    }
    return dst;
}

int memcmp(const void *s1, const void *s2, mr_size_t n) {
    const mr_uint8_t *a = (const mr_uint8_t *)s1;
    const mr_uint8_t *b = (const mr_uint8_t *)s2;
    while (n--) {
        if (*a != *b) {
            return (int)*a - (int)*b;
        }
        a++;
        b++;
    }
    return 0;
}

/* Link-time stubs for host libc symbols referenced by sscanf/xboot tests */
int setjmp(void *env) {
    MR_IGNORE(env);
    return 0;
}

void longjmp(void *env, int val) {
    MR_IGNORE(env);
    MR_IGNORE(val);
    for (;;) {
    }
}

int vsscanf(const char *str, const char *fmt, va_list ap) {
    MR_IGNORE(str);
    MR_IGNORE(fmt);
    MR_IGNORE(ap);
    return 0;
}

int sscanf(const char *str, const char *fmt, ...) {
    MR_IGNORE(str);
    MR_IGNORE(fmt);
    return 0;
}

int snprintf(char *buf, mr_size_t size, const char *fmt, ...) {
    MR_IGNORE(buf);
    MR_IGNORE(size);
    MR_IGNORE(fmt);
    return 0;
}

void mr_ci_entry(void) {
    mr_user_init();
#if defined(MR_USE_TEST)
    (void)mr_test_run();
#endif /* defined(MR_USE_TEST) */
    for (;;) {
    }
}
