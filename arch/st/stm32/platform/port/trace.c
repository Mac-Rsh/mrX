/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-11-25        MacRsh        First version
 */

#include <mrX/port/mr_port_trace.h>
#if defined(MR_USE_TRACE)
#include <mrX/libc/mr_compiler.h>

MR_WEAK void mr_port_trace(mr_uint64_t timestamp, mr_uint32_t type,
                           const char *tag, const char *name,
                           const mr_uintptr_t *args, mr_size_t argc) {
    MR_IGNORE(timestamp);
    MR_IGNORE(type);
    MR_IGNORE(tag);
    MR_IGNORE(name);
    MR_IGNORE(args);
    MR_IGNORE(argc);
}
#endif /* defined(MR_USE_TRACE) */
