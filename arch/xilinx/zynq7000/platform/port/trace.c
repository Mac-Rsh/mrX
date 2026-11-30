/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX/port/mr_port_trace.h>
#if defined(MR_USE_TRACE)
#include <mrX/libc/mr_compiler.h>
#if defined(MR_USE_MODULE_XTRACE)
#include <mrX/modules/xtrace/mr_xtrace.h>
#endif /* defined(MR_USE_MODULE_XTRACE) */

void mr_port_trace(mr_uint64_t timestamp, mr_uint32_t type, const char *tag,
                   const char *name, const mr_uintptr_t *args, mr_size_t argc) {
#if defined(MR_USE_MODULE_XTRACE)
    mr_trace_event_t event;

    /* Build trace event */
    event.timestamp = timestamp;
    event.type = type;
    event.name = name;
    event.args = args;
    event.argc = argc;
    event.tag = tag;

    /* Emit trace event to xtrace */
    mr_xtrace_emit(&event);
#else
    MR_IGNORE(timestamp);
    MR_IGNORE(type);
    MR_IGNORE(name);
    MR_IGNORE(args);
    MR_IGNORE(argc);
    MR_IGNORE(tag);
#endif /* defined(MR_USE_MODULE_XTRACE) */
}
#endif /* defined(MR_USE_TRACE) */
