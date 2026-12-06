/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/kernel/mr_log.h>
#if defined(MR_USE_LOG)
#include <mrX/kernel/mr_printf.h>
#include <mrX/kernel/mr_clock.h>
#include <mrX/libc/mr_atomic.h>

/* Log level mask */
static mr_atomic_t __log_level = MR_ATOMIC_INIT((mr_atomic_t)0xffffffffU);
#if defined(MR_USE_LOG_HOOK)
/* Log hook */
static const mr_log_hook_t *__log_hook = MR_NULL;
#endif /* defined(MR_USE_LOG_HOOK) */

#if defined(MR_USE_CLOCK_HIRES)
static void log_timestamp_print(void) {
    mr_hires_timestamp_t ts;
    mr_hires_tick_t tick;

    /* Get high resolution tick */
    tick = mr_clock_hires_tick();

    /* Get high resolution timestamp */
#if !defined(MR_CFG_LOG_TIME_ZONE)
#define MR_CFG_LOG_TIME_ZONE            (8)
#endif /* !defined(MR_CFG_LOG_TIME_ZONE) */
    ts = mr_hires_tick2timestamp(tick, MR_CFG_LOG_TIME_ZONE);

    /* Print timestamp */
    mr_printf("[%04d-%02d-%02d-%02d:%02d:%02d:%03d:%03d]", ts.year, ts.month,
              ts.day, ts.hour, ts.minute, ts.second, ts.millisecond,
              ts.microsecond);
}
#else
static void log_timestamp_print(void) {
    mr_uint32_t millisecond;
    mr_uptime_t uptime;
    mr_uint64_t second;

    /* Get clock uptime */
    uptime = mr_clock_uptime();

    /* Microsecond ~ second */
    millisecond = (mr_uint32_t)(uptime % 1000);
    second = (mr_uint64_t)uptime / 1000;

    /* Print timestamp */
    mr_printf("[%9llu.%03u]", second, millisecond);
}
#endif /* defined(MR_USE_CLOCK_HIRES) */

void mr_log(mr_uint32_t level, const char *fmt, ...) {
#if defined(MR_USE_LOG_HOOK)
    const mr_log_hook_t *hook;
    const char *prefix;
#endif /* defined(MR_USE_LOG_HOOK) */
    mr_va_list args;

    /* Check parameter */
    if ((level >= 32U) || (!fmt) || (fmt[0] == '\0')) {
        return;
    }

    /* Check whether log level is enabled */
    if (!((1U << level) & (mr_uint32_t)mr_atomic_load(&__log_level))) {
        /* Output is disabled */
        return;
    }

#if defined(MR_USE_LOG_HOOK)
    /* Lock log output */
    hook = __log_hook;
    if (hook && hook->lock) {
        hook->lock(hook->param);
    }
#endif /* defined(MR_USE_LOG_HOOK) */

    /* Print timestamp */
    log_timestamp_print();

#if defined(MR_USE_LOG_HOOK)
    /* Print log prefix */
    if (hook && hook->prefix) {
        prefix = hook->prefix(hook->param);
        if (prefix && (prefix[0] != '\0')) {
            mr_printf(" [%s]", prefix);
        }
    }
#endif /* defined(MR_USE_LOG_HOOK) */

    /* Printf */
    mr_va_start(args, fmt);
    mr_vprintf(fmt, args);
    mr_va_end(args);

#if defined(MR_USE_LOG_HOOK)
    /* Unlock log output */
    if (hook && hook->unlock) {
        hook->unlock(hook->param);
    }
#endif /* defined(MR_USE_LOG_HOOK) */
}

void mr_log_mask_set(mr_uint32_t mask) {
    /* Set log level mask */
    mr_atomic_store(&__log_level, (mr_atomic_t)mask);
}

mr_uint32_t mr_log_mask(void) {
    /* Get log level mask */
    return (mr_uint32_t)mr_atomic_load(&__log_level);
}

#if defined(MR_USE_LOG_HOOK)
void mr_log_hook_set(const mr_log_hook_t *hook) {
    /* Set log hook */
    __log_hook = hook;
}
#endif /* defined(MR_USE_LOG_HOOK) */
#endif /* defined(MR_USE_LOG) */
