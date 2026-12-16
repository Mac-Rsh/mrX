/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#ifndef MR_TEST_FS_EXPECT_H
#define MR_TEST_FS_EXPECT_H

#include <mrX/test/mr_test.h>

/* Evaluate operations once and report the failing step at the call site. */
#define FS_EXPECT_EQ_INT(_name, _actual, _expected)                            \
    fs_expect_int(__test_status, __FILE__, __LINE__, _name, _actual, _expected)
#define FS_EXPECT_EQ_SIZE(_name, _actual, _expected)                           \
    fs_expect_size(__test_status, __FILE__, __LINE__, _name, _actual, _expected)

MR_INLINE void fs_expect_int(volatile mr_uint32_t *__test_status,
                             const char *file, int line, const char *name,
                             mr_int64_t actual, mr_int64_t expected) {
    if (actual != expected) {
        mr_printf("%s:%d: %s\n", file, line, name);
        MR_TEST_EXPECT_EQ_INT(actual, expected);
    }
}

MR_INLINE void fs_expect_size(volatile mr_uint32_t *__test_status,
                              const char *file, int line, const char *name,
                              mr_size_t actual, mr_size_t expected) {
    if (actual != expected) {
        mr_printf("%s:%d: %s\n", file, line, name);
        MR_TEST_EXPECT_EQ_UINT(actual, expected);
    }
}

#endif /* MR_TEST_FS_EXPECT_H */
