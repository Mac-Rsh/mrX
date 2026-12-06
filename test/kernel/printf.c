/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_PRINTF)
#include <mrX/kernel/mr_printf.h>

MR_TEST(printf, null_fmt) {
    /* Check null argument */
    MR_TEST_ASSERT_EQ_INT(mr_printf(MR_NULL), -MR_EINVAL);
}

MR_TEST(printf, empty_fmt) {
    /* Check empty format */
    MR_TEST_ASSERT_EQ_INT(mr_printf(""), -MR_EINVAL);
}

MR_TEST(printf, basic) {
    int ret;

    /* Check output result */
    ret = mr_printf("simple string\n");
    MR_TEST_ASSERT_GT_INT(ret, 0);

    /* Check hexadecimal conversion */
    ret = mr_printf("int: %d, hex: %x, str: %s\n", 42, 0xff, "hello");
    MR_TEST_ASSERT_GT_INT(ret, 0);
}

static int vprintf_wrapper(const char *fmt, ...) {
    mr_va_list args;
    int ret;

    mr_va_start(args, fmt);
    ret = mr_vprintf(fmt, args);
    mr_va_end(args);
    return ret;
}

MR_TEST(printf, vprintf_null_fmt) {
    /* Check null format */
    MR_TEST_ASSERT_EQ_INT(vprintf_wrapper(MR_NULL), -MR_EINVAL);
}

MR_TEST(printf, vprintf_empty_fmt) {
    /* Check empty format */
    MR_TEST_ASSERT_EQ_INT(vprintf_wrapper(""), -MR_EINVAL);
}

MR_TEST(printf, vprintf_basic) {
    int ret;

    /* Check formatted output */
    ret = vprintf_wrapper("simple string\n");
    MR_TEST_ASSERT_GT_INT(ret, 0);

    ret = vprintf_wrapper("int: %d, hex: %x, str: %s\n", 42, 0xff, "hello");
    MR_TEST_ASSERT_GT_INT(ret, 0);

    ret = vprintf_wrapper("%x %04u %c\n", 0xab, 42, 'Z');
    MR_TEST_ASSERT_GT_INT(ret, 0);
}

MR_TEST(printf, vprintf_long_format) {
    int ret;

    /* Check long formatted output */
    ret = vprintf_wrapper(
        "this_is_a_very_long_format_string_that_exceeds_sixty_four_bytes_%s\n",
        "done");
    MR_TEST_ASSERT_GT_INT(ret, 0);
}

#if defined(MR_USE_SPRINTF_STD)
#include <stdio.h>
#endif /* defined(MR_USE_SPRINTF_STD) */

#if !defined(MR_CFG_PRINTF_BUF_SIZE)
#define MR_CFG_PRINTF_BUF_SIZE          (64)
#endif /* !defined(MR_CFG_PRINTF_BUF_SIZE) */

MR_TEST(printf, percent_percent) {
    /* Check literal percent */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%%"), 1);
    MR_TEST_ASSERT_EQ_INT(mr_printf("a%%b"), 3);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%%%%"), 2);
}

#if defined(MR_USE_SPRINTF)
/* Invalid format strings and NULL %s are not portable libc inputs. */
MR_TEST(printf, unknown_and_trailing_specifier) {
    /* Unknown specifiers echo the conversion verbatim */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%q"), 2);
    /* Width is ignored for unknown specifiers */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%5q"), 2);
    /* A lone effector at end of format must not read past the terminator */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%z"), 1);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%l"), 1);
    /* A trailing single percent must be safe and emit one percent */
    MR_TEST_ASSERT_EQ_INT(mr_printf("abc%"), 4);
}

MR_TEST(printf, null_string) {
    /* NULL string argument prints "(null)" */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%s", MR_NULL), 6);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%s|%s", MR_NULL, "abc"), 10);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%10s", MR_NULL), 10);
}
#endif /* defined(MR_USE_SPRINTF) */

MR_TEST(printf, string_precision) {
    /* Check output precision */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%.3s", "abcdef"), 3);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%.0s", "abc"), 0);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%.*s", 2, "abcdef"), 2);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%8.3s", "abcdef"), 8);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%-8.3s|", "abcdef"), 9);
}

MR_TEST(printf, string_width) {
    /* Check output field width */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%8s", "abc"), 8);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%-8s|", "abc"), 9);
    /* Width smaller than the string must not truncate it */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%2s", "hello"), 5);
}

MR_TEST(printf, star_width) {
    /* Negative star width means left align with the absolute value */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*d|", -5, 42), 6);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*d", 6, 42), 6);
    /* Note: huge star width or precision values are intentionally not
     * tested, they would drive multi-billion iteration fill loops
     */
}

MR_TEST(printf, int_boundaries) {
    /* Check signed conversion */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%d", (-2147483647 - 1)), 11);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%d", 2147483647), 10);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%u", 4294967295U), 10);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%d", 0), 1);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%u", 0U), 1);
}

MR_TEST(printf, int64_boundaries) {
    /* Check signed conversion */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%lld", (-9223372036854775807LL - 1)), 20);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%lld", 9223372036854775807LL), 19);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%llu", 18446744073709551615ULL), 20);
}

MR_TEST(printf, sign_and_zero_pad) {
    /* Zero pad keeps the sign ahead of the padding zeros */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%08d", -42), 8);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%08x", 0xab), 8);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%+d", 42), 3);
    MR_TEST_ASSERT_EQ_INT(mr_printf("% d", 42), 3);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%+d", -42), 3);
    /* Left align clears the zero pad flag */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%-08d|", 42), 9);
}

MR_TEST(printf, int_width_precision) {
    /* Check output precision */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%8.4d", 42), 8);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%-8.4d|", 42), 9);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%.5d", 42), 5);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%.0d", 5), 1);
}

MR_TEST(printf, precision_star_negative) {
    int ret;

    /* Potential bug: a negative precision for %.*s must be treated as an
     * omitted precision per the C standard, but mr_vsnprintf clamps it to
     * zero and prints nothing
     */
    ret = mr_printf("%.*s|", -1, "abc");
    MR_TEST_EXPECT_EQ_INT(ret, 4);

    /* Potential bug: a bare "." precision must be treated as precision zero
     * per the C standard, but mr_vsnprintf keeps it at minus one and prints
     * the full string
     */
    ret = mr_printf("%.s|", "abc");
    MR_TEST_EXPECT_EQ_INT(ret, 1);
}

MR_TEST(printf, precision_zero_zero_value) {
    int ret;

    /* Check output precision */
    ret = mr_printf("%.0d", 0);
#if defined(MR_USE_SPRINTF)
    /* Project formatting keeps one digit for zero at precision zero. */
    MR_TEST_EXPECT_EQ_INT(ret, 1);
#else
    /* Standard formatting produces no digits for zero at precision zero. */
    MR_TEST_EXPECT_EQ_INT(ret, 0);
#endif /* defined(MR_USE_SPRINTF) */
}

MR_TEST(printf, truncation_boundary) {
    const int limit = MR_CFG_PRINTF_BUF_SIZE - 1;

#if defined(MR_USE_SPRINTF)
    /* Streaming printf flushes in chunks without truncating at buffer size */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*s", limit - 1, "A"), limit - 1);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*s", limit, "A"), limit);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*s", limit + 1, "A"), limit + 1);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*s", limit + 100, "A"), limit + 100);
#else
    /* The terminator occupies the last byte of the configured buffer. */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*s", limit - 1, "A"), limit - 1);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*s", limit, "A"), limit);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*s", limit + 1, "A"), limit);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%*s", limit + 100, "A"), limit);
#endif /* defined(MR_USE_SPRINTF) */
}

MR_TEST(printf, pointer_format) {
    int local;

#if defined(MR_USE_SPRINTF)
    /* Internal formatting uses a fixed-width hexadecimal pointer. */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%p", MR_NULL),
                          (int)(2 + sizeof(void *) * 2));
    MR_TEST_ASSERT_EQ_INT(mr_printf("%p", (void *)&local),
                          (int)(2 + sizeof(void *) * 2));
#elif defined(MR_USE_SPRINTF_STD)
    char expected[64];
    int length;

    /* The standard library's pointer representation is implementation-defined.
     */
    length = snprintf(expected, sizeof(expected), "%p", (void *)MR_NULL);
    MR_TEST_ASSERT_GT_INT(length, 0);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%p", (void *)MR_NULL), length);
    length = snprintf(expected, sizeof(expected), "%p", (void *)&local);
    MR_TEST_ASSERT_GT_INT(length, 0);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%p", (void *)&local), length);
#endif /* defined(MR_USE_SPRINTF) */
}

MR_TEST(printf, char_and_bases) {
    /* Check character conversion */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%c", 'A'), 1);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%5c", 'A'), 5);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%-5c|", 'A'), 6);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%o", 8), 2);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%#o", 8), 3);
#if defined(MR_USE_SPRINTF)
    /* Binary conversions are not available in every host libc. */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%b", 5), 3);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%#b", 5), 5);
#endif /* defined(MR_USE_SPRINTF) */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%x", 0), 1);
    /* Zero value clears the alternate form prefix */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%#x", 0), 1);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%X", 0xdeadbeefU), 8);
}

MR_TEST(printf, unsupported_float) {
#if defined(MR_USE_SPRINTF)
    /* Float conversions echo the specifier, but still consume the argument. */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%f|%d", 1.5, 7), 4);
#elif defined(MR_USE_SPRINTF_STD)
    /* Check output precision */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%.1f|%d", 1.5, 7), 5);
#endif /* defined(MR_USE_SPRINTF) */
}

MR_TEST(printf, length_modifiers) {
    /* Check signed conversion */
    MR_TEST_ASSERT_EQ_INT(mr_printf("%hhd", -1), 2);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%hhu", 300), 2);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%hd", 70000), 4);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%lu", 100000UL), 6);
    MR_TEST_ASSERT_EQ_INT(mr_printf("%zu", (mr_size_t)42), 2);
}

MR_TEST(printf, vprintf_truncation_boundary) {
    const int limit = MR_CFG_PRINTF_BUF_SIZE - 1;

#if defined(MR_USE_SPRINTF)
    /* Check output truncation */
    MR_TEST_ASSERT_EQ_INT(vprintf_wrapper("%*s|", limit - 1, "A"), limit);
    MR_TEST_ASSERT_EQ_INT(vprintf_wrapper("%*s|", limit, "A"), limit + 1);
#else
    MR_TEST_ASSERT_EQ_INT(vprintf_wrapper("%*s|", limit - 1, "A"), limit);
    MR_TEST_ASSERT_EQ_INT(vprintf_wrapper("%*s|", limit, "A"), limit);
#endif /* defined(MR_USE_SPRINTF) */
}
#endif /* defined(MR_USE_PRINTF) */
#endif /* defined(MR_USE_TEST) */
