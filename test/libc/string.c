/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_STRING)
#include <mrX/libc/mr_string.h>
#include <mrX/libc/mr_malloc.h>
#include <mrX/libc/mr_errno.h>

static void canary_fill(void *p, mr_size_t n) {
    mr_uint8_t *d;
    mr_size_t i;

    for (d = (mr_uint8_t *)p, i = 0; i < n; ++i) {
        d[i] = (mr_uint8_t)(i & 0xFFU);
    }
}

static int canary_verify(void *p, mr_size_t n) {
    mr_uint8_t *d;
    mr_size_t i;

    for (d = (mr_uint8_t *)p, i = 0; i < n; ++i) {
        if (d[i] != (mr_uint8_t)(i & 0xFFU)) {
            return 0;
        }
    }
    return 1;
}

static void memmove_pattern_fill(mr_uint8_t *buf, mr_size_t size) {
    mr_size_t i;

    for (i = 0; i < size; i++) {
        buf[i] = (mr_uint8_t)(i * 37U + 0x80U);
    }
}

static void copy_reference(mr_uint8_t *expected, const mr_uint8_t *source,
                           mr_size_t total, mr_size_t dst_offset,
                           mr_size_t src_offset, mr_size_t size) {
    mr_size_t i;

    for (i = 0; i < total; i++) {
        expected[i] = source[i];
    }
    for (i = 0; i < size; i++) {
        expected[dst_offset + i] = source[src_offset + i];
    }
}

/* Test: memcpy correctness */
#if defined(MR_USE_MALLOC)
MR_TEST(string, memcpy_basic) {
    enum {
        SZ = 256
    };
    char *src, *dst;

    /* Allocate memory */
    src = mr_malloc(SZ);
    dst = mr_malloc(SZ);
    if ((src == MR_NULL) || (dst == MR_NULL)) {
        MR_TEST_EXPECT_NE_PTR(src, MR_NULL);
        MR_TEST_EXPECT_NE_PTR(dst, MR_NULL);
        goto _exit;
    }

    /* Check memory copy */
    canary_fill(src, SZ);
    mr_memcpy(dst, src, SZ);
    MR_TEST_EXPECT_EQ_INT(canary_verify(dst, SZ), 1);

    canary_fill(src, SZ / 3);
    mr_memcpy(dst, src, SZ / 3);
    MR_TEST_EXPECT_EQ_INT(canary_verify(dst, SZ / 3), 1);

    canary_fill(src + 1, SZ - 1);
    mr_memcpy(dst + 1, src + 1, SZ - 1);
    MR_TEST_EXPECT_EQ_INT(canary_verify(dst + 1, SZ - 1), 1);

    canary_fill(src + 1, SZ - 1);
    mr_memcpy(dst, src + 1, SZ - 1);
    MR_TEST_EXPECT_EQ_INT(canary_verify(dst, SZ - 1), 1);
_exit:
    /* Free memory */
    if (src != MR_NULL) {
        mr_free(src);
    }
    if (dst != MR_NULL) {
        mr_free(dst);
    }
}
#endif /* defined(MR_USE_MALLOC) */

/* Test: memset sets every byte to the given value */
#if defined(MR_USE_MALLOC)
MR_TEST(string, memset_basic) {
    enum {
        SZ = 137
    };
    mr_size_t i;
    char *buf;

    /* Allocate memory */
    buf = mr_malloc(SZ);
    if (buf == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(buf, MR_NULL);
        goto _exit;
    }

    /* Check memory fill */
    mr_memset(buf, 0x5A, SZ);
    for (i = 0; i < SZ; ++i) {
        MR_TEST_EXPECT_EQ_INT(buf[i], 0x5A);
    }

    mr_memset(buf + 1, 0x5A, SZ - 1);
    for (i = 1; i < SZ - 1; ++i) {
        MR_TEST_EXPECT_EQ_INT(buf[i], 0x5A);
    }
_exit:
    /* Free memory */
    if (buf != MR_NULL) {
        mr_free(buf);
    }
}
#endif /* defined(MR_USE_MALLOC) */

MR_TEST(string, memcmp_diff) {
    const char a[] = {0, 1, 2, 3, 4, 5, 6, 7};
    const char b[] = {0, 1, 2, 3, 4, 5, 6, 8};

    /* Check data contents */
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(a, a, sizeof(a)), 0);
    MR_TEST_ASSERT_NE_INT(mr_memcmp(a, b, sizeof(a)), 0);
}

MR_TEST(string, memmove_overlap_matrix) {
    /* Check overlapping moves */
    typedef struct memmove_case {
        mr_size_t dst_offset;
        mr_size_t src_offset;
        mr_size_t size;
    } memmove_case_t;
    const memmove_case_t cases[] = {
        {0, 8, 32}, {8, 0, 32},  {1, 9, 31},  {9, 1, 31},
        {1, 2, 29}, {2, 1, 29},  {5, 0, 3},   {0, 5, 3},
        {3, 3, 20}, {0, 40, 16}, {40, 0, 16}, {7, 11, 0},
    };
    union {
        mr_uintptr_t align;
        mr_uint8_t bytes[64];
    } storage;
    mr_uint8_t expected[sizeof(storage.bytes)];
    mr_size_t i, j;
    void *ret;

    for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
        memmove_pattern_fill(storage.bytes, sizeof(storage.bytes));
        copy_reference(expected, storage.bytes, sizeof(storage.bytes),
                       cases[i].dst_offset, cases[i].src_offset, cases[i].size);
        ret = mr_memmove(storage.bytes + cases[i].dst_offset,
                         storage.bytes + cases[i].src_offset, cases[i].size);
        MR_TEST_ASSERT_EQ_PTR(ret, storage.bytes + cases[i].dst_offset);
        for (j = 0; j < sizeof(storage.bytes); j++) {
            MR_TEST_ASSERT_EQ_INT(storage.bytes[j], expected[j]);
        }
    }
}

MR_TEST(string, memmove_nonoverlap_source_preserved) {
    union {
        mr_uintptr_t align;
        mr_uint8_t bytes[48];
    } source, destination;
    mr_uint8_t source_before[sizeof(source.bytes)];
    mr_uint8_t expected[sizeof(destination.bytes)];
    mr_size_t i;

    /* Check source preservation */
    memmove_pattern_fill(source.bytes, sizeof(source.bytes));
    memmove_pattern_fill(destination.bytes, sizeof(destination.bytes));
    for (i = 0; i < sizeof(source.bytes); i++) {
        source_before[i] = source.bytes[i];
        expected[i] = destination.bytes[i];
    }
    for (i = 0; i < 31; i++) {
        expected[i + 3] = source.bytes[i + 5];
    }
    MR_TEST_ASSERT_EQ_PTR(
        mr_memmove(destination.bytes + 3, source.bytes + 5, 31),
        destination.bytes + 3);
    for (i = 0; i < sizeof(source.bytes); i++) {
        MR_TEST_ASSERT_EQ_INT(source.bytes[i], source_before[i]);
        MR_TEST_ASSERT_EQ_INT(destination.bytes[i], expected[i]);
    }
}

MR_TEST(string, memmove_exhaustive_small_ranges) {
    enum {
        BUFFER_SIZE = 32
    };
    union {
        mr_uintptr_t align;
        mr_uint8_t bytes[BUFFER_SIZE];
    } storage;
    mr_uint8_t expected[BUFFER_SIZE];
    mr_size_t dst_offset, src_offset, size, max_size, i;

    /* Check small buffer moves */
    for (dst_offset = 0; dst_offset < BUFFER_SIZE; dst_offset++) {
        for (src_offset = 0; src_offset < BUFFER_SIZE; src_offset++) {
            max_size = BUFFER_SIZE - dst_offset;
            if (max_size > (BUFFER_SIZE - src_offset)) {
                max_size = BUFFER_SIZE - src_offset;
            }
            for (size = 0; size <= max_size; size++) {
                memmove_pattern_fill(storage.bytes, sizeof(storage.bytes));
                copy_reference(expected, storage.bytes, sizeof(storage.bytes),
                               dst_offset, src_offset, size);
                MR_TEST_ASSERT_EQ_PTR(mr_memmove(storage.bytes + dst_offset,
                                                 storage.bytes + src_offset,
                                                 size),
                                      storage.bytes + dst_offset);
                for (i = 0; i < sizeof(storage.bytes); i++) {
                    MR_TEST_ASSERT_EQ_INT(storage.bytes[i], expected[i]);
                }
            }
        }
    }
}

MR_TEST(string, memcpy_alignment_matrix) {
    enum {
        BUFFER_SIZE = 64,
        MAX_OFFSET = 15,
        MAX_SIZE = 32
    };
    union {
        mr_uintptr_t align;
        mr_uint8_t bytes[BUFFER_SIZE];
    } source, destination;
    mr_uint8_t expected[BUFFER_SIZE];
    mr_size_t dst_offset, src_offset, size, i;

    /* Check copy alignments */
    for (dst_offset = 0; dst_offset <= MAX_OFFSET; dst_offset++) {
        for (src_offset = 0; src_offset <= MAX_OFFSET; src_offset++) {
            for (size = 0; size <= MAX_SIZE; size++) {
                memmove_pattern_fill(source.bytes, sizeof(source.bytes));
                memmove_pattern_fill(destination.bytes,
                                     sizeof(destination.bytes));
                for (i = 0; i < sizeof(expected); i++) {
                    expected[i] = destination.bytes[i];
                }
                for (i = 0; i < size; i++) {
                    expected[dst_offset + i] = source.bytes[src_offset + i];
                }
                MR_TEST_ASSERT_EQ_PTR(mr_memcpy(destination.bytes + dst_offset,
                                                source.bytes + src_offset,
                                                size),
                                      destination.bytes + dst_offset);
                for (i = 0; i < sizeof(expected); i++) {
                    MR_TEST_ASSERT_EQ_INT(destination.bytes[i], expected[i]);
                }
            }
        }
    }
}

MR_TEST(string, memset_alignment_matrix) {
    enum {
        BUFFER_SIZE = 64,
        MAX_OFFSET = 15,
        MAX_SIZE = 32
    };
    const int values[] = {0x00, 0x01, 0x80, 0xff, 0x123};
    union {
        mr_uintptr_t align;
        mr_uint8_t bytes[BUFFER_SIZE];
    } storage;
    mr_uint8_t expected[BUFFER_SIZE];
    mr_size_t value_index, offset, size, i;

    /* Check fill alignments */
    for (value_index = 0; value_index < MR_ARRAY_SIZE(values); value_index++) {
        for (offset = 0; offset <= MAX_OFFSET; offset++) {
            for (size = 0; size <= MAX_SIZE; size++) {
                memmove_pattern_fill(storage.bytes, sizeof(storage.bytes));
                for (i = 0; i < sizeof(expected); i++) {
                    expected[i] = storage.bytes[i];
                }
                for (i = 0; i < size; i++) {
                    expected[offset + i] = (mr_uint8_t)values[value_index];
                }
                MR_TEST_ASSERT_EQ_PTR(mr_memset(storage.bytes + offset,
                                                values[value_index], size),
                                      storage.bytes + offset);
                for (i = 0; i < sizeof(expected); i++) {
                    MR_TEST_ASSERT_EQ_INT(storage.bytes[i], expected[i]);
                }
            }
        }
    }
}

/* Test: strcpy copies C-string including terminator */
#if defined(MR_USE_MALLOC)
MR_TEST(string, strcpy_basic) {
    const char src[] = "string_test";
    char *dst;

    /* Allocate memory */
    dst = mr_malloc(32);
    if (dst == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(dst, MR_NULL);
        goto _exit;
    }

    /* Check strcpy */
    mr_strcpy(dst, src);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(dst, src), 0);
    MR_TEST_EXPECT_EQ_UINT(mr_strlen(dst), mr_strlen(src));
_exit:
    /* Free memory */
    if (dst != MR_NULL) {
        mr_free(dst);
    }
}
#endif /* defined(MR_USE_MALLOC) */

MR_TEST(string, strerror_basic) {
    /* Check strerror */
    mr_strerror(0);
    mr_strerror(MR_EPERM);
    mr_strerror(MR_ENOENT);
    mr_strerror(MR_EIO);
    mr_strerror(MR_ENODEV);
    mr_strerror(MR_EAGAIN);
    mr_strerror(MR_ENOMEM);
    mr_strerror(MR_EBUSY);
    mr_strerror(MR_EEXIST);
    mr_strerror(MR_EINVAL);
    mr_strerror(MR_ENOSYS);
    mr_strerror(MR_ETIMEDOUT);
    mr_strerror(MR_ECANCELED);
    mr_strerror(-99999);
}

MR_TEST(string, strcmp_strncmp) {
    const char a[] = "abc";
    const char b[] = "abd";
    const char c[] = {'a', '\0', 'x', '\0'};
    const char d[] = {'a', '\0', 'y', '\0'};

    /* Check data contents */
    MR_TEST_ASSERT_LT_INT(mr_strcmp(a, b), 0);
    MR_TEST_ASSERT_EQ_INT(mr_strncmp(a, b, 2), 0);
    MR_TEST_ASSERT_LT_INT(mr_strncmp(a, b, 3), 0);
    MR_TEST_ASSERT_EQ_INT(mr_strncmp(c, d, 3), 0);
}

MR_TEST(string, strlen_strnlen) {
    const char s[] = "0123456789";

    /* Check strlen strnlen */
    MR_TEST_ASSERT_EQ_UINT(mr_strlen(s), 10);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(s, 5), 5);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(s, 20), 10);
}

MR_TEST(string, strchr_find) {
    const char s[] = "test_string";

    /* Check strchr find */
    MR_TEST_ASSERT_EQ_PTR(mr_strchr(s, 's'), s + 2);
    MR_TEST_ASSERT_EQ_PTR(mr_strchr(s, 't'), s);
    MR_TEST_ASSERT_EQ_PTR(mr_strchr(s, 'X'), MR_NULL);
}

MR_TEST(string, ffs32_basic) {
    /* Check ffs32 */
    MR_TEST_ASSERT_EQ_INT(mr_ffs32(0), 0);
    MR_TEST_ASSERT_EQ_INT(mr_ffs32(1), 1);
    MR_TEST_ASSERT_EQ_INT(mr_ffs32(0x80000000U), 32);
    MR_TEST_ASSERT_EQ_INT(mr_ffs32(0x00010000U), 17);
    MR_TEST_ASSERT_EQ_INT(mr_ffs32(0x000000FFU), 1);
}

MR_TEST(string, ffs64_basic) {
    /* Check ffs64 */
    MR_TEST_ASSERT_EQ_INT(mr_ffs64(0), 0);
    MR_TEST_ASSERT_EQ_INT(mr_ffs64(1ULL), 1);
    MR_TEST_ASSERT_EQ_INT(mr_ffs64(0x8000000000000000ULL), 64);
    MR_TEST_ASSERT_EQ_INT(mr_ffs64(0x0000000100000000ULL), 33);
    MR_TEST_ASSERT_EQ_INT(mr_ffs64(0x00000000000000FFULL), 1);
}

MR_TEST(string, fls32_basic) {
    /* Check fls32 */
    MR_TEST_ASSERT_EQ_INT(mr_fls32(0), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fls32(1), 1);
    MR_TEST_ASSERT_EQ_INT(mr_fls32(0x80000000U), 32);
    MR_TEST_ASSERT_EQ_INT(mr_fls32(0x00010000U), 17);
    MR_TEST_ASSERT_EQ_INT(mr_fls32(0x000000FFU), 8);
}

MR_TEST(string, fls64_basic) {
    /* Check fls64 */
    MR_TEST_ASSERT_EQ_INT(mr_fls64(0), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fls64(1ULL), 1);
    MR_TEST_ASSERT_EQ_INT(mr_fls64(0x8000000000000000ULL), 64);
    MR_TEST_ASSERT_EQ_INT(mr_fls64(0x0000000100000000ULL), 33);
    MR_TEST_ASSERT_EQ_INT(mr_fls64(0x00000000000000FFULL), 8);
}

MR_TEST(string, zero_size) {
    char src[8];
    char dst[8];

    /* Check zero size */
    canary_fill(src, sizeof(src));
    canary_fill(dst, sizeof(dst));
    MR_TEST_ASSERT_EQ_PTR(mr_memcpy(dst, src, 0), dst);
    MR_TEST_ASSERT_EQ_INT(canary_verify(dst, sizeof(dst)), 1);
    MR_TEST_ASSERT_EQ_PTR(mr_memmove(dst, src, 0), dst);
    MR_TEST_ASSERT_EQ_INT(canary_verify(dst, sizeof(dst)), 1);
    MR_TEST_ASSERT_EQ_PTR(mr_memset(dst, 0x5A, 0), dst);
    MR_TEST_ASSERT_EQ_INT(canary_verify(dst, sizeof(dst)), 1);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(src, dst, 0), 0);
    MR_TEST_ASSERT_EQ_PTR(mr_memchr(src, src[0], 0), MR_NULL);
    MR_TEST_ASSERT_EQ_PTR(mr_memccpy(dst, src, src[0], 0), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_strncmp("abc", "abd", 0), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen("abc", 0), 0);
}

#if defined(MR_USE_STRING_SAFE)
MR_TEST(string, memmove_safe_invalid_pointer) {
    char byte;

    /* Prepare test data */
    byte = 0;

    /* Check memory move */
    MR_TEST_ASSERT_EQ_PTR(mr_memmove(MR_NULL, &byte, 1), MR_NULL);
    MR_TEST_ASSERT_EQ_PTR(mr_memmove(&byte, MR_NULL, 1), MR_NULL);
}
#endif /* defined(MR_USE_STRING_SAFE) */

MR_TEST(string, memcmp_order) {
    const char a[] = {0, 1, 2, 3};
    const char b[] = {0, 1, 2, 4};

    /* Check data contents */
    MR_TEST_ASSERT_LT_INT(mr_memcmp(a, b, sizeof(a)), 0);
    MR_TEST_ASSERT_GT_INT(mr_memcmp(b, a, sizeof(a)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(a, b, 3), 0);
}

MR_TEST(string, memcmp_high_bit_order) {
    const char low[] = {0x00};
    const char high[] = {(char)0x80};

    /* Check data contents */
    MR_TEST_ASSERT_LT_INT(mr_memcmp(low, high, sizeof(low)), 0);
    MR_TEST_ASSERT_GT_INT(mr_memcmp(high, low, sizeof(low)), 0);
}

MR_TEST(string, strcmp_high_bit_order) {
    const char low[] = {0x00, '\0'};
    const char high[] = {(char)0x80, '\0'};

    /* Check data contents */
    MR_TEST_ASSERT_LT_INT(mr_strcmp(low, high), 0);
    MR_TEST_ASSERT_GT_INT(mr_strcmp(high, low), 0);
}

MR_TEST(string, strncmp_high_bit_order) {
    const char low[] = {0x01, '\0'};
    const char high[] = {(char)0x81, '\0'};

    /* Check data contents */
    MR_TEST_ASSERT_LT_INT(mr_strncmp(low, high, 1), 0);
    MR_TEST_ASSERT_GT_INT(mr_strncmp(high, low, 1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_strncmp(low, high, 0), 0);
}

MR_TEST(string, memchr_high_bit) {
    const char bytes[] = {0x01, (char)0xff, 0x02};

    /* Check memchr high bit */
    MR_TEST_ASSERT_EQ_PTR(mr_memchr(bytes, 0xff, sizeof(bytes)), bytes + 1);
    MR_TEST_ASSERT_EQ_PTR(mr_memchr(bytes, 0x80, sizeof(bytes)), MR_NULL);
}

MR_TEST(string, strchr_high_bit) {
    const char text[] = {(char)0x80, 'a', (char)0xff, '\0'};

    /* Check strchr high bit */
    MR_TEST_ASSERT_EQ_PTR(mr_strchr(text, 0x80), text);
    MR_TEST_ASSERT_EQ_PTR(mr_strchr(text, 0xff), text + 2);
    MR_TEST_ASSERT_EQ_PTR(mr_strchr(text, 0x81), MR_NULL);
}

MR_TEST(string, memccpy_high_bit) {
    const char src[] = {(char)0xff, 0x02};
    char dst[sizeof(src)] = {0};
    void *end;

    /* Check memccpy high bit */
    end = mr_memccpy(dst, src, 0xff, sizeof(src));
    MR_TEST_ASSERT_EQ_PTR(end, dst + 1);
    MR_TEST_ASSERT_EQ_INT((unsigned char)dst[0], 0xffU);
    MR_TEST_ASSERT_EQ_INT(dst[1], 0);
}

MR_TEST(string, strncpy_pad) {
    char buf[8];
    mr_size_t i;

    /* Check memory fill */
    mr_memset(buf, 0xAA, sizeof(buf));
    MR_TEST_ASSERT_EQ_PTR(mr_strncpy(buf, "hi", sizeof(buf)), buf);
    MR_TEST_ASSERT_EQ_INT(buf[0], 'h');
    MR_TEST_ASSERT_EQ_INT(buf[1], 'i');
    for (i = 2; i < sizeof(buf); i++) {
        MR_TEST_ASSERT_EQ_INT(buf[i], '\0');
    }
}

MR_TEST(string, strncpy_boundary_ranges) {
    const char source[] = {'a', 'b', 'c', 'd'};
    char buffer[8];

    /* Check memory fill */
    mr_memset(buffer, 0x5A, sizeof(buffer));
    MR_TEST_ASSERT_EQ_PTR(mr_strncpy(buffer + 2, source, sizeof(source)),
                          buffer + 2);
    MR_TEST_ASSERT_EQ_INT(buffer[0], 0x5A);
    MR_TEST_ASSERT_EQ_INT(buffer[1], 0x5A);
    MR_TEST_ASSERT_EQ_INT(buffer[2], 'a');
    MR_TEST_ASSERT_EQ_INT(buffer[5], 'd');
    MR_TEST_ASSERT_EQ_INT(buffer[6], 0x5A);
    MR_TEST_ASSERT_EQ_INT(buffer[7], 0x5A);

    mr_memset(buffer, 0x5A, sizeof(buffer));
    MR_TEST_ASSERT_EQ_PTR(mr_strncpy(buffer + 1, "xy", 3), buffer + 1);
    MR_TEST_ASSERT_EQ_INT(buffer[0], 0x5A);
    MR_TEST_ASSERT_EQ_INT(buffer[1], 'x');
    MR_TEST_ASSERT_EQ_INT(buffer[2], 'y');
    MR_TEST_ASSERT_EQ_INT(buffer[3], '\0');
    MR_TEST_ASSERT_EQ_INT(buffer[4], 0x5A);
}

MR_TEST(string, strnlen_boundary_ranges) {
    const char terminated[] = {'a', 'b', '\0', 'c'};
    const char unterminated[] = {'a', 'b', 'c', 'd'};

    /* Check strnlen boundary ranges */
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(terminated, 0), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(terminated, 1), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(terminated, 2), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(terminated, 3), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(terminated, sizeof(terminated)), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(unterminated, 0), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(unterminated, 2), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(unterminated, sizeof(unterminated)),
                           sizeof(unterminated));
}

MR_TEST(string, empty_and_terminator) {
    const char s[] = "ab";
    const char empty[] = "";
    char buf[4];

    /* Check empty and terminator */
    MR_TEST_ASSERT_EQ_UINT(mr_strlen(empty), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_strnlen(empty, 4), 0);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(empty, ""), 0);
    MR_TEST_ASSERT_GT_INT(mr_strcmp("b", "a"), 0);
    MR_TEST_ASSERT_EQ_PTR(mr_strcpy(buf, empty), buf);
    MR_TEST_ASSERT_EQ_INT(buf[0], '\0');
    MR_TEST_ASSERT_EQ_PTR(mr_strchr(s, '\0'), s + 2);
    MR_TEST_ASSERT_EQ_PTR(mr_strchr(empty, '\0'), empty);
}

MR_TEST(string, strerror_text) {
    /* Check strerror text */
    MR_TEST_ASSERT_NE_PTR(mr_strerror(0), MR_NULL);
    MR_TEST_ASSERT_NE_PTR(mr_strerror(MR_EPERM), MR_NULL);
    MR_TEST_ASSERT_NE_PTR(mr_strerror(MR_ELOOP), MR_NULL);
    MR_TEST_ASSERT_NE_PTR(mr_strerror(MR_ECANCELED), MR_NULL);
    MR_TEST_ASSERT_NE_PTR(mr_strerror(-99999), MR_NULL);
    MR_TEST_ASSERT_GT_UINT(mr_strlen(mr_strerror(0)), 0);
    MR_TEST_ASSERT_GT_UINT(mr_strlen(mr_strerror(-99999)), 0);
#if !defined(MR_USE_STRING_STD)
    /* Check data contents */
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(mr_strerror(0), "Success"), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(mr_strerror(MR_ECANCELED), "Operation canceled"), 0);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(mr_strerror(-99999), "Unknown error"), 0);
#endif /* !defined(MR_USE_STRING_STD) */
}

MR_TEST(string, ffs_fls_all_bits) {
    int i;

    /* Check ffs fls all bits */
    for (i = 0; i < 32; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_ffs32(1U << i), i + 1);
        MR_TEST_ASSERT_EQ_INT(mr_fls32(1U << i), i + 1);
    }
    for (i = 0; i < 64; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_ffs64(1ULL << i), i + 1);
        MR_TEST_ASSERT_EQ_INT(mr_fls64(1ULL << i), i + 1);
    }
    MR_TEST_ASSERT_EQ_INT(mr_ffs32(0x12U), 2);
    MR_TEST_ASSERT_EQ_INT(mr_fls32(0x12U), 5);
    MR_TEST_ASSERT_EQ_INT(mr_ffs64(0x12ULL), 2);
    MR_TEST_ASSERT_EQ_INT(mr_fls64(0x12ULL), 5);
}

static int bytes_first_diff(const char *actual, const char *expected,
                            mr_size_t size) {
    mr_size_t i;

    for (i = 0; i < size; i++) {
        if ((mr_uint8_t)actual[i] != (mr_uint8_t)expected[i]) {
            return (int)i;
        }
    }
    return -1;
}

MR_TEST(string, strncpy_exact_fit) {
    char buf[9];
    char guard;

    /* Check memory fill */
    guard = (char)0xA5;
    mr_memset(buf, 0xAA, sizeof(buf));
    buf[8] = guard;
    MR_TEST_EXPECT_EQ_PTR(mr_strncpy(buf, "abcdefg", 8), buf);
    MR_TEST_EXPECT_EQ_INT(bytes_first_diff(buf, "abcdefg\0", 8), -1);
    /* One byte past the limit must stay untouched */
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)buf[8], 0xA5);
}

MR_TEST(string, strncpy_truncate_guard) {
    char buf[8];

    /* Check memory fill */
    mr_memset(buf, 0xAA, sizeof(buf));
    MR_TEST_EXPECT_EQ_PTR(mr_strncpy(buf, "abcdefghij", 5), buf);
    MR_TEST_EXPECT_EQ_INT(bytes_first_diff(buf, "abcde", 5), -1);
    /* Bytes beyond the limit keep the old pattern */
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)buf[5], 0xAA);
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)buf[6], 0xAA);
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)buf[7], 0xAA);
}

MR_TEST(string, strncpy_zero_and_embedded_nul) {
    const char src[] = {'a', '\0', 'b', 'c'};
    char buf[6];

    /* Zero size leaves the destination untouched */
    mr_memset(buf, 0x5A, sizeof(buf));
    MR_TEST_EXPECT_EQ_PTR(mr_strncpy(buf, "xyz", 0), buf);
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)buf[0], 0x5A);
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)buf[5], 0x5A);

    /* The embedded terminator stops the copy and pads with NULs */
    MR_TEST_EXPECT_EQ_PTR(mr_strncpy(buf, src, 4), buf);
    MR_TEST_EXPECT_EQ_INT(buf[0], 'a');
    MR_TEST_EXPECT_EQ_INT(buf[1], '\0');
    MR_TEST_EXPECT_EQ_INT(buf[2], '\0');
    MR_TEST_EXPECT_EQ_INT(buf[3], '\0');
}

MR_TEST(string, memccpy_match_positions) {
    const char src[] = {'x', 'y', 'z', 'w'};
    char dst[8];
    void *e;

    /* Match at the first byte */
    mr_memset(dst, 0xCC, sizeof(dst));
    e = mr_memccpy(dst, src, 'x', 4);
    MR_TEST_EXPECT_EQ_PTR(e, dst + 1);
    MR_TEST_EXPECT_EQ_INT(bytes_first_diff(dst, "x", 1), -1);
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)dst[1], 0xCC);

    /* Match in the middle */
    mr_memset(dst, 0xCC, sizeof(dst));
    e = mr_memccpy(dst, src, 'z', 4);
    MR_TEST_EXPECT_EQ_PTR(e, dst + 3);
    MR_TEST_EXPECT_EQ_INT(bytes_first_diff(dst, "xyz", 3), -1);
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)dst[3], 0xCC);

    /* Match at the last byte of the range */
    mr_memset(dst, 0xCC, sizeof(dst));
    e = mr_memccpy(dst, src, 'w', 4);
    MR_TEST_EXPECT_EQ_PTR(e, dst + 4);
    MR_TEST_EXPECT_EQ_INT(bytes_first_diff(dst, "xyzw", 4), -1);
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)dst[4], 0xCC);
}

MR_TEST(string, memccpy_raw_copy) {
    const char src[] = {'a', 'b', '\0', 'd', 'e', 'f'};
    char dst[8];
    void *e;

    /* No sentinel: exactly size bytes are copied and MR_NULL returned */
    mr_memset(dst, 0xCC, sizeof(dst));
    e = mr_memccpy(dst, "abcdef", 'z', 6);
    MR_TEST_EXPECT_EQ_PTR(e, MR_NULL);
    MR_TEST_EXPECT_EQ_INT(bytes_first_diff(dst, "abcdef", 6), -1);
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)dst[6], 0xCC);

    /* Bytes beyond an embedded NUL are still copied */
    e = mr_memccpy(dst, src, 'z', sizeof(src));
    MR_TEST_EXPECT_EQ_PTR(e, MR_NULL);
    MR_TEST_EXPECT_EQ_INT(bytes_first_diff(dst, "ab\0def", 6), -1);
}

MR_TEST(string, memcmp_range_edges) {
    const char a[] = {0, 'a', 0, 'b'};
    const char b[] = {0, 'a', 0, 'b'};
    const char c[] = {0, 'a', 0, 'c'};
    const char low[] = {(char)0x7F};
    const char high[] = {(char)0x80};

    /* Check data contents */
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(a, b, sizeof(a)), 0);
    /* Difference only beyond the compared size is ignored */
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(a, c, 3), 0);
    MR_TEST_EXPECT_LT_INT(mr_memcmp(a, c, sizeof(a)), 0);
    MR_TEST_EXPECT_GT_INT(mr_memcmp(c, a, sizeof(a)), 0);
    /* Byte order is unsigned even for high bit bytes */
    MR_TEST_EXPECT_LT_INT(mr_memcmp(low, high, 1), 0);
    MR_TEST_EXPECT_GT_INT(mr_memcmp(high, low, 1), 0);
}

MR_TEST(string, strcmp_prefix_and_high_bit) {
    const char x[] = {'a', 'b', (char)0x80, '\0'};
    const char y[] = {'a', 'b', (char)0x80, '\0'};

    /* Check data contents */
    MR_TEST_EXPECT_EQ_INT(mr_strcmp("abc", "abc"), 0);
    MR_TEST_EXPECT_LT_INT(mr_strcmp("abc", "abcdef"), 0);
    MR_TEST_EXPECT_GT_INT(mr_strcmp("abcdef", "abc"), 0);
    MR_TEST_EXPECT_LT_INT(mr_strcmp("", "a"), 0);
    MR_TEST_EXPECT_GT_INT(mr_strcmp("a", ""), 0);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(x, y), 0);
    MR_TEST_EXPECT_LT_INT(mr_strcmp("ab", x), 0);
}

MR_TEST(string, strncmp_edges) {
    const char abd[] = {'a', 'b', '\0', 'd'};

    /* Check data contents */
    MR_TEST_EXPECT_EQ_INT(mr_strncmp("abc", "abd", 0), 0);
    MR_TEST_EXPECT_EQ_INT(mr_strncmp("abc", "abd", 2), 0);
    MR_TEST_EXPECT_LT_INT(mr_strncmp("abc", "abd", 3), 0);
    /* The difference at index 2 is found before either terminator */
    MR_TEST_EXPECT_LT_INT(mr_strncmp("abc", "abd", 4), 0);
    MR_TEST_EXPECT_EQ_INT(mr_strncmp("ab", abd, 3), 0);
    MR_TEST_EXPECT_LT_INT(mr_strncmp("", "a", 1), 0);
}

MR_TEST(string, memmove_self_abut_overlap) {
    enum {
        BUFFER_SIZE = 96
    };

    /* Check memmove self abut overlap */
    static const struct {
        mr_size_t dst_off;
        mr_size_t src_off;
        mr_size_t size;
    } cases[] = {{16, 16, 32}, {40, 8, 24}, {32, 8, 24}, {31, 8, 24},
                 {16, 8, 24},  {40, 8, 40}, {44, 4, 20}};
    union {
        mr_uintptr_t align;
        mr_uint8_t bytes[BUFFER_SIZE];
    } storage;
    mr_uint8_t expected[BUFFER_SIZE];
    mr_size_t i, j;
    void *ret;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        for (j = 0; j < BUFFER_SIZE; j++) {
            storage.bytes[j] = (mr_uint8_t)(j * 37U + 0x80U);
        }
        copy_reference(expected, storage.bytes, BUFFER_SIZE, cases[i].dst_off,
                       cases[i].src_off, cases[i].size);
        ret = mr_memmove(storage.bytes + cases[i].dst_off,
                         storage.bytes + cases[i].src_off, cases[i].size);
        MR_TEST_EXPECT_EQ_PTR(ret, storage.bytes + cases[i].dst_off);
        MR_TEST_EXPECT_EQ_INT(bytes_first_diff((const char *)storage.bytes,
                                               (const char *)expected,
                                               BUFFER_SIZE),
                              -1);
    }
}

MR_TEST(string, memmove_aligned_word_overlap) {
    enum {
        BUFFER_SIZE = 96
    };
    static const mr_size_t sizes[] = {8, 16, 24, 32, 48, 64};
    union {
        mr_uintptr_t align;
        mr_uint8_t bytes[BUFFER_SIZE];
    } storage;
    mr_uint8_t expected[BUFFER_SIZE];
    mr_size_t i, k;
    void *ret;

    /* Forward into higher addresses with identical alignment */
    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        for (k = 0; k < BUFFER_SIZE; k++) {
            storage.bytes[k] = (mr_uint8_t)(k * 13U + 5U);
        }
        copy_reference(expected, storage.bytes, BUFFER_SIZE, 16, 8, sizes[i]);
        ret = mr_memmove(storage.bytes + 16, storage.bytes + 8, sizes[i]);
        MR_TEST_EXPECT_EQ_PTR(ret, storage.bytes + 16);
        MR_TEST_EXPECT_EQ_INT(bytes_first_diff((const char *)storage.bytes,
                                               (const char *)expected,
                                               BUFFER_SIZE),
                              -1);
    }

    /* Backward into lower addresses with identical alignment */
    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        for (k = 0; k < BUFFER_SIZE; k++) {
            storage.bytes[k] = (mr_uint8_t)(k * 13U + 5U);
        }
        copy_reference(expected, storage.bytes, BUFFER_SIZE, 8, 16, sizes[i]);
        ret = mr_memmove(storage.bytes + 8, storage.bytes + 16, sizes[i]);
        MR_TEST_EXPECT_EQ_PTR(ret, storage.bytes + 8);
        MR_TEST_EXPECT_EQ_INT(bytes_first_diff((const char *)storage.bytes,
                                               (const char *)expected,
                                               BUFFER_SIZE),
                              -1);
    }
}

MR_TEST(string, memcpy_word_boundaries) {
    enum {
        BUFFER_SIZE = 64
    };
    static const mr_size_t sizes[] = {1, 7, 8, 9, 15, 16, 17, 24, 31, 32};
    union {
        mr_uintptr_t align;
        mr_uint8_t bytes[BUFFER_SIZE];
    } source, destination;
    mr_uint8_t expected[BUFFER_SIZE];
    mr_size_t i, k, off;

    /* Check word-boundary copies */
    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        for (off = 0; off < 2; off++) {
            for (k = 0; k < BUFFER_SIZE; k++) {
                source.bytes[k] = (mr_uint8_t)(k * 7U + 1U);
                destination.bytes[k] = (mr_uint8_t)(k * 11U + 3U);
            }
            /* Offset 0 hits the aligned word path, offset 1 the byte path
               the reference builds on the destination content and copies
               the source range over it */
            for (k = 0; k < BUFFER_SIZE; k++) {
                expected[k] = destination.bytes[k];
            }
            for (k = 0; k < sizes[i]; k++) {
                expected[off + k] = source.bytes[off + k];
            }
            MR_TEST_EXPECT_EQ_PTR(mr_memcpy(destination.bytes + off,
                                            source.bytes + off, sizes[i]),
                                  destination.bytes + off);
            MR_TEST_EXPECT_EQ_INT(
                bytes_first_diff((const char *)destination.bytes,
                                 (const char *)expected, BUFFER_SIZE),
                -1);
        }
    }
}

static void fill_reference(mr_uint8_t *expected, const mr_uint8_t *base,
                           mr_size_t total, mr_size_t offset, mr_size_t size,
                           mr_uint8_t value) {
    mr_size_t i;

    for (i = 0; i < total; i++) {
        expected[i] = base[i];
    }
    for (i = 0; i < size; i++) {
        expected[offset + i] = value;
    }
}

MR_TEST(string, memset_value_truncation) {
    enum {
        BUFFER_SIZE = 64
    };
    static const int values[] = {0x00, 0xFF, 0x80, 0x100, -1, 0x1FF};
    static const mr_size_t offsets[] = {0, 1, 5, 7, 8, 9, 15};
    static const mr_size_t sizes[] = {1, 3, 8, 9, 16, 17};
    union {
        mr_uintptr_t align;
        mr_uint8_t bytes[BUFFER_SIZE];
    } storage;
    mr_uint8_t expected[BUFFER_SIZE];
    mr_size_t v, o, s, i;
    void *ret;

    /* Check fill byte truncation */
    for (v = 0; v < sizeof(values) / sizeof(values[0]); v++) {
        for (o = 0; o < sizeof(offsets) / sizeof(offsets[0]); o++) {
            for (s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
                if (offsets[o] + sizes[s] > BUFFER_SIZE) {
                    continue;
                }
                for (i = 0; i < BUFFER_SIZE; i++) {
                    storage.bytes[i] = (mr_uint8_t)(i * 19U + 9U);
                }
                fill_reference(expected, storage.bytes, BUFFER_SIZE, offsets[o],
                               sizes[s], (mr_uint8_t)values[v]);
                ret = mr_memset(storage.bytes + offsets[o], values[v],
                                sizes[s]);
                MR_TEST_EXPECT_EQ_PTR(ret, storage.bytes + offsets[o]);
                MR_TEST_EXPECT_EQ_INT(
                    bytes_first_diff((const char *)storage.bytes,
                                     (const char *)expected, BUFFER_SIZE),
                    -1);
            }
        }
    }
}

MR_TEST(string, memchr_positions) {
    const char buf[] = {'a', 'b', 'c', 'd', 'b'};
    const char high[] = {0x01, (char)0xFF, 0x02, (char)0xFF};

    /* Check memchr positions */
    MR_TEST_EXPECT_EQ_PTR(mr_memchr(buf, 'a', 5), buf);
    MR_TEST_EXPECT_EQ_PTR(mr_memchr(buf, 'b', 5), buf + 1);
    /* Only the first match is returned */
    MR_TEST_EXPECT_NE_PTR(mr_memchr(buf, 'b', 5), buf + 4);
    MR_TEST_EXPECT_EQ_PTR(mr_memchr(buf, 'd', 5), buf + 3);
    MR_TEST_EXPECT_EQ_PTR(mr_memchr(buf, 'z', 5), MR_NULL);
    /* Negative and oversized values are truncated to one byte */
    MR_TEST_EXPECT_EQ_PTR(mr_memchr(high, -1, 4), high + 1);
    /* 0x102 truncates to 0x02 which sits at index 2 */
    MR_TEST_EXPECT_EQ_PTR(mr_memchr(high, 0x102, 4), high + 2);
    MR_TEST_EXPECT_EQ_PTR(mr_memchr(high, 0x102, 2), MR_NULL);
}

#if defined(MR_USE_MALLOC)
MR_TEST(string, strcpy_long_and_empty) {
    char src[201];
    mr_size_t i;
    char *dst;

    /* Allocate memory */
    dst = mr_malloc(256);
    if (dst == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(dst, MR_NULL);
        return;
    }

    /* Check strcpy long and empty */
    for (i = 0; i < 200; i++) {
        src[i] = (char)('A' + (i % 26));
    }
    src[200] = '\0';
    mr_memset(dst, 0x5A, 256);
    MR_TEST_EXPECT_EQ_PTR(mr_strcpy(dst, src), dst);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(dst, src), 0);
    MR_TEST_EXPECT_EQ_UINT(mr_strlen(dst), 200);
    MR_TEST_EXPECT_EQ_INT(dst[200], '\0');
    /* The copy stops exactly at the terminator */
    MR_TEST_EXPECT_EQ_INT((mr_uint8_t)dst[201], 0x5A);

    /* Free memory */
    MR_TEST_EXPECT_EQ_PTR(mr_strcpy(dst, ""), dst);
    MR_TEST_EXPECT_EQ_INT(dst[0], '\0');
    mr_free(dst);
}
#endif /* defined(MR_USE_MALLOC) */

MR_TEST(string, strchr_positions) {
    const char text[] = {'q', (char)0x80, 'r', '\0', 's'};

    /* Check strchr positions */
    MR_TEST_EXPECT_EQ_PTR(mr_strchr(text, 'q'), text);
    MR_TEST_EXPECT_EQ_PTR(mr_strchr(text, (char)0x80), text + 1);
    MR_TEST_EXPECT_EQ_PTR(mr_strchr(text, '\0'), text + 3);
    MR_TEST_EXPECT_EQ_PTR(mr_strchr(text, 'z'), MR_NULL);
}

MR_TEST(string, strerror_negative_and_extended) {
    /* Check data contents */
    MR_TEST_EXPECT_EQ_INT(
        mr_strcmp(mr_strerror(-MR_EINVAL), "Invalid argument"), 0);
    MR_TEST_EXPECT_EQ_INT(
        mr_strcmp(mr_strerror(MR_EBADF), "Bad file descriptor"), 0);
    MR_TEST_EXPECT_EQ_INT(
        mr_strcmp(mr_strerror(-MR_ERANGE), "Result too large"), 0);
}

MR_TEST(string, memcpy_same_unaligned_offset) {
    mr_uint8_t src[32], dst[32];
    mr_size_t i;

    /* Check unaligned copy offsets */
    for (i = 0; i < sizeof(src); i++) {
        src[i] = (mr_uint8_t)(i + 1U);
        dst[i] = 0U;
    }
    MR_TEST_ASSERT_EQ_PTR(mr_memcpy(dst + 1, src + 1, 25), dst + 1);
    for (i = 1; i < 26; i++) {
        MR_TEST_EXPECT_EQ_UINT(dst[i], src[i]);
    }
    MR_TEST_EXPECT_EQ_UINT(dst[0], 0U);
    MR_TEST_EXPECT_EQ_UINT(dst[26], 0U);
}
#endif /* defined(MR_USE_STRING) */
#endif /* defined(MR_USE_TEST) */
