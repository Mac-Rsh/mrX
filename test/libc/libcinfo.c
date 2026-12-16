/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-08-30        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)

#include <mrX/libc/mr_assert.h>
#include <mrX/libc/mr_types.h>

/* Compile-time static assert checks, a false expression fails the build */
MR_STATIC_ASSERT(sizeof(int) == 4);
MR_STATIC_ASSERT(sizeof(mr_intptr_t) == sizeof(void *));
MR_STATIC_ASSERT(sizeof(mr_uintptr_t) == sizeof(void *));

#if defined(MR_USE_ASSERT)
MR_TEST(libcinfo, assert_success_path) {
    volatile int evaluations = 0;
    MR_ASSERT(++evaluations == 1);
    MR_TEST_EXPECT_EQ_INT(evaluations, 1);
}

#endif /* defined(MR_USE_ASSERT) */

#if defined(MR_USE_ERRNO) || defined(MR_USE_ERRNO_STD)
#include <mrX/libc/mr_errno.h>

static const int errno_codes[]
    = {MR_EPERM,     MR_ENOENT,    MR_EIO,          MR_ENODEV,  MR_EAGAIN,
       MR_ENOMEM,    MR_EBUSY,     MR_EEXIST,       MR_EINVAL,  MR_ENOSYS,
       MR_ETIMEDOUT, MR_ECANCELED, MR_EBADF,        MR_ENOTDIR, MR_EISDIR,
       MR_ENOTEMPTY, MR_EMFILE,    MR_ENAMETOOLONG, MR_EXDEV,   MR_ERANGE,
       MR_ELOOP,     MR_ESPIPE};

MR_TEST(libcinfo, errno_codes_unique) {
    mr_size_t i;
    mr_size_t j;

    /* Public APIs negate these codes to signal failure. */
    for (i = 0; i < MR_ARRAY_SIZE(errno_codes); i++) {
        MR_TEST_EXPECT_GT_INT(errno_codes[i], 0);
        for (j = i + 1; j < MR_ARRAY_SIZE(errno_codes); j++) {
            MR_TEST_EXPECT_NE_INT(errno_codes[i], errno_codes[j]);
        }
    }
}

#if defined(MR_USE_ERRNO)
MR_TEST(libcinfo, errno_values) {
    MR_TEST_EXPECT_EQ_INT(MR_EINVAL, 22);
    MR_TEST_EXPECT_EQ_INT(MR_ERANGE, 34);
}
#endif /* defined(MR_USE_ERRNO) */

#endif /* defined(MR_USE_ERRNO) || defined(MR_USE_ERRNO_STD) */

MR_TEST(libcinfo, types_fixed_sizes) {
    /* Check signed type sizes */
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_int8_t), 1);
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_int16_t), 2);
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_int32_t), 4);
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_int64_t), 8);
    /* Check unsigned type sizes */
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_uint8_t), 1);
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_uint16_t), 2);
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_uint32_t), 4);
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_uint64_t), 8);
}

MR_TEST(libcinfo, types_size_ssize) {
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_size_t), sizeof(void *));
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_ssize_t), sizeof(mr_size_t));
    MR_TEST_ASSERT_EQ_UINT((mr_size_t)MR_SIZE_MAX, (mr_size_t)-1);
}

MR_TEST(libcinfo, types_pointer_float_sizes) {
    /* Check pointer and float sizes */
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_ptr_t), sizeof(void *));
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_f32_t), 4);
    MR_TEST_ASSERT_EQ_UINT(sizeof(mr_f64_t), 8);
}

MR_TEST(libcinfo, types_limits_fixed) {
    /* Check fixed-width type limits */
    MR_TEST_ASSERT_EQ_INT(MR_INT8_MIN, -128);
    MR_TEST_ASSERT_EQ_INT(MR_INT8_MAX, 127);
    MR_TEST_ASSERT_EQ_INT(MR_INT16_MIN, -32768);
    MR_TEST_ASSERT_EQ_INT(MR_INT16_MAX, 32767);
    MR_TEST_ASSERT_EQ_INT(MR_INT32_MIN, (-2147483647 - 1));
    MR_TEST_ASSERT_EQ_INT(MR_INT32_MAX, 2147483647);
    MR_TEST_ASSERT_EQ_UINT(MR_UINT8_MAX, 255U);
    MR_TEST_ASSERT_EQ_UINT(MR_UINT16_MAX, 65535U);
    MR_TEST_ASSERT_EQ_UINT(MR_UINT32_MAX, 4294967295U);
    MR_TEST_EXPECT_EQ_INT(MR_INT64_MAX, 9223372036854775807LL);
    MR_TEST_EXPECT_EQ_INT(MR_INT64_MIN, (-9223372036854775807LL - 1));
    MR_TEST_EXPECT_EQ_UINT(MR_UINT64_MAX, 18446744073709551615ULL);
}

MR_TEST(libcinfo, types_ssize_limits) {
    /* Check signed size limits */
    MR_TEST_ASSERT_EQ_INT((mr_int64_t)MR_SSIZE_MAX,
                          (mr_int64_t)((mr_size_t)MR_SIZE_MAX >> 1));
    MR_TEST_ASSERT_EQ_INT((mr_int64_t)MR_SSIZE_MIN, -MR_SSIZE_MAX - 1);
}

MR_TEST(libcinfo, types_bool_values) {
    /* Check boolean values */
    MR_TEST_ASSERT_EQ_INT((int)MR_FALSE, 0);
    MR_TEST_ASSERT_EQ_INT((int)MR_TRUE, 1);
}

MR_TEST(libcinfo, types_unsigned_wrap) {
    /* Check unsigned wraparound */
    MR_TEST_ASSERT_EQ_UINT((mr_uint8_t)(MR_UINT8_MAX + 1), 0);
    MR_TEST_ASSERT_EQ_UINT((mr_uint16_t)(MR_UINT16_MAX + 1), 0);
    MR_TEST_ASSERT_EQ_UINT((mr_uint32_t)((mr_uint32_t)MR_UINT32_MAX + 1U), 0);
    MR_TEST_ASSERT_EQ_UINT((mr_uint64_t)(MR_UINT64_MAX + 1ULL), 0);
}
#endif /* defined(MR_USE_TEST) */
