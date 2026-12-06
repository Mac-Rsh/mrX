/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_SPRINTF)
#include <mrX/libc/mr_sprintf.h>
#include <mrX/libc/mr_string.h>
#include <limits.h>

MR_TEST(sprintf, basic_int) {
    char buf[64];
    int ret;

    /* Check signed conversion */
    ret = mr_sprintf(buf, "%d", 123);
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "123"), 0);

    /* Check zero padding */
    ret = mr_sprintf(buf, "%04d", 42);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0042"), 0);

    /* Check hexadecimal conversion */
    ret = mr_sprintf(buf, "%x", 0xAB);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "ab"), 0);
}

MR_TEST(sprintf, string) {
    char buf[64];
    int ret;

    /* Check string conversion */
    ret = mr_sprintf(buf, "%s", "hello");
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "hello"), 0);

    /* Check output field width */
    ret = mr_sprintf(buf, "%10s", "test");
    MR_TEST_ASSERT_EQ_INT(ret, 10);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "      test"), 0);
}

MR_TEST(sprintf, mixed) {
    char buf[128];
    int ret;

    /* Check mixed conversions */
    ret = mr_sprintf(buf, "Val: %d, Str: %s, Hex: %x", 42, "world", 255);
    MR_TEST_ASSERT_EQ_INT(ret, 28);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "Val: 42, Str: world, Hex: ff"), 0);
}

MR_TEST(sprintf, snprintf_limit) {
    char buf[10];
    int ret;

    /* Check bounded output */
    ret = mr_snprintf(buf, sizeof(buf), "%s", "1234567890");
    MR_TEST_ASSERT_EQ_INT(ret, 10);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "123456789"), 0);
}

MR_TEST(sprintf, pointer) {
    const void *ptr;
    char buf[32];
    int ret;

    /* Prepare test data */
    ptr = (void *)0x12345678;

    /* Check pointer conversion */
    ret = mr_sprintf(buf, "%p", ptr);
    MR_TEST_ASSERT_GT_INT(ret, 0);
    MR_TEST_ASSERT_NE_PTR(mr_memchr(buf, '1', (mr_size_t)ret), MR_NULL);
}

MR_TEST(sprintf, edge_cases) {
    char buf[64];
    int ret;

    /* Check empty format */
    ret = mr_sprintf(buf, "");
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(buf[0], '\0');

    /* Check zero padding */
    ret = mr_sprintf(buf, "%05d", 7);
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "00007"), 0);

    /* Check left alignment */
    ret = mr_sprintf(buf, "%-5d", 42);
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "42   "), 0);
}

MR_TEST(sprintf, char_width) {
    char buf[16];
    int ret;

    /* Check character conversion */
    ret = mr_sprintf(buf, "%c", 'A');
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "A"), 0);

    /* Check output field width */
    ret = mr_sprintf(buf, "%3c", 'A');
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "  A"), 0);

    /* Check left alignment */
    ret = mr_sprintf(buf, "%-3c", 'A');
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "A  "), 0);
}

MR_TEST(sprintf, integer_arguments) {
#if LONG_MAX == 2147483647L
    const char expected[]
        = "-2147483648|4294967295|-128|255|-32768|65535|-2147483648|"
          "4294967295|-9223372036854775808|18446744073709551615";
#else
    const char expected[] = "-2147483648|4294967295|-128|255|-32768|65535|"
                            "-9223372036854775808|18446744073709551615|"
                            "-9223372036854775808|18446744073709551615";
#endif /* LONG_MAX == 2147483647L */
    char buf[192];
    int ret;

    /* Check unsigned conversion */
    ret = mr_sprintf(buf, "%d|%u|%hhd|%hhu|%hd|%hu|%ld|%lu|%lld|%llu", INT_MIN,
                     UINT_MAX, SCHAR_MIN, (unsigned int)UCHAR_MAX, SHRT_MIN,
                     (unsigned int)USHRT_MAX, LONG_MIN, ULONG_MAX, LLONG_MIN,
                     ULLONG_MAX);
    MR_TEST_ASSERT_EQ_INT(ret, (int)(sizeof(expected) - 1));
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, expected), 0);

#if defined(MR_USE_ARCH_64B)
    ret = mr_sprintf(buf, "%zd|%zu", (mr_ssize_t)LLONG_MIN,
                     (mr_size_t)MR_SIZE_MAX);
    MR_TEST_ASSERT_EQ_INT(ret, 41);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(buf, "-9223372036854775808|18446744073709551615"), 0);
#else
    ret = mr_sprintf(buf, "%zd|%zu", (mr_ssize_t)INT_MIN,
                     (mr_size_t)MR_SIZE_MAX);
    MR_TEST_ASSERT_EQ_INT(ret, 22);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "-2147483648|4294967295"), 0);
#endif /* defined(MR_USE_ARCH_64B) */

    ret = mr_sprintf(buf, "%d|%llu|%hd|%lu|%hhu|%zd|%x", -7,
                     18446744073709551615ULL, -123, 123456UL, 250U,
                     (mr_ssize_t)-99, 0xabU);
    MR_TEST_ASSERT_EQ_INT(ret, 46);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(buf, "-7|18446744073709551615|-123|123456|250|-99|ab"), 0);
}

MR_TEST(sprintf, snprintf_null_zero) {
    int ret;

    /* Check string conversion */
    ret = mr_snprintf(MR_NULL, 0, "%d-%s", 123, "abc");
    MR_TEST_ASSERT_EQ_INT(ret, 7);
}

MR_TEST(sprintf, null_string) {
    char buf[32];
    int ret;

    /* Check string conversion */
    ret = mr_sprintf(buf, "%s", MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "(null)"), 0);
}

MR_TEST(sprintf, unsigned_octal_bin) {
    char buf[64];
    int ret;

    /* Check unsigned conversion */
    ret = mr_sprintf(buf, "%u", 123U);
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "123"), 0);

    /* Check octal conversion */
    ret = mr_sprintf(buf, "%o", 0777U);
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "777"), 0);

    /* Check unsigned base conversions */
    ret = mr_sprintf(buf, "%b", 10U);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "1010"), 0);

    /* Check literal percent */
    ret = mr_sprintf(buf, "%% %d%%", 50);
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "% 50%"), 0);
}

MR_TEST(sprintf, hex_upper) {
    char buf[32];
    int ret;

    /* Check hexadecimal conversion */
    ret = mr_sprintf(buf, "%X", 0xdead);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "DEAD"), 0);

    /* Check zero padding */
    ret = mr_sprintf(buf, "%08X", 0xff);
    MR_TEST_ASSERT_EQ_INT(ret, 8);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "000000FF"), 0);
}

MR_TEST(sprintf, sign_flags) {
    char buf[32];
    int ret;

    /* Check explicit sign */
    ret = mr_sprintf(buf, "%+d", 42);
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "+42"), 0);

    ret = mr_sprintf(buf, "%+d", -42);
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "-42"), 0);

    /* Check signed conversion */
    ret = mr_sprintf(buf, "% d", 42);
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, " 42"), 0);
}

MR_TEST(sprintf, special_prefix) {
    char buf[32];
    int ret;

    /* Check alternate form */
    ret = mr_sprintf(buf, "%#x", 0xff);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0xff"), 0);

    ret = mr_sprintf(buf, "%#X", 0xff);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0XFF"), 0);

    ret = mr_sprintf(buf, "%#o", 0777);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0777"), 0);

    ret = mr_sprintf(buf, "%#b", 10);
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0b1010"), 0);
}

MR_TEST(sprintf, precision) {
    char buf[32];
    int ret;

    /* Check output precision */
    ret = mr_sprintf(buf, "%.4d", 7);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0007"), 0);

    ret = mr_sprintf(buf, "%.*s", 3, "hello");
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "hel"), 0);
}

MR_TEST(sprintf, asterisk_width) {
    char buf[32];
    int ret;

    /* Check signed conversion */
    ret = mr_sprintf(buf, "%*d", 8, 123);
    MR_TEST_ASSERT_EQ_INT(ret, 8);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "     123"), 0);

    ret = mr_sprintf(buf, "%*d", -8, 123);
    MR_TEST_ASSERT_EQ_INT(ret, 8);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "123     "), 0);
}

MR_TEST(sprintf, long_modifier) {
    char buf[32];
    int ret;

    /* Check signed conversion */
    ret = mr_sprintf(buf, "%ld", 123456L);
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "123456"), 0);

    /* Check hexadecimal conversion */
    ret = mr_sprintf(buf, "%lx", 0xabcdefUL);
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "abcdef"), 0);
}

MR_TEST(sprintf, short_modifier) {
    char buf[32];
    int ret;

    /* Check signed conversion */
    ret = mr_sprintf(buf, "%hd", (short)-12345);
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "-12345"), 0);

    /* Check unsigned conversion */
    ret = mr_sprintf(buf, "%hu", (unsigned short)0xabcd);
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "43981"), 0);
}

MR_TEST(sprintf, snprintf_null_fmt) {
    char buf[32];
    int ret;

    /* Check null argument */
    ret = mr_snprintf(buf, sizeof(buf), MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
}

static int vsprintf_wrapper(char *buf, const char *fmt, ...) {
    mr_va_list args;
    int ret;

    mr_va_start(args, fmt);
    ret = mr_vsprintf(buf, fmt, args);
    mr_va_end(args);
    return ret;
}

MR_TEST(sprintf, vsprintf) {
    char buf[64];
    int ret;

    /* Check data contents */
    ret = vsprintf_wrapper(buf, "%d_%s_%x", 42, "test", 0xff);
    MR_TEST_ASSERT_EQ_INT(ret, 10);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "42_test_ff"), 0);
}

MR_TEST(sprintf, snprintf_size1) {
    char buf[1];
    int ret;

    /* Check signed conversion */
    ret = mr_snprintf(buf, 1, "%d", 123);
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(buf[0], '\0');
}

MR_TEST(sprintf, prefix_octal_precision) {
    char buf[32];
    int ret;

    /* C99 7.19.6.1: for 'o' the # flag only increases precision to force a
     * leading zero, it must not add one beyond the requested precision
     */
    ret = mr_sprintf(buf, "%#.3o", 8U);
    MR_TEST_EXPECT_EQ_INT(ret, 3);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(buf, "010"), 0);
}

MR_TEST(sprintf, prefix_hex_zero_pad_precision) {
    char buf[32];
    int ret;

    /* Check zero padding */
    ret = mr_sprintf(buf, "%#08.5x", 0x1aU);
    MR_TEST_ASSERT_EQ_INT(ret, 8);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0x00001a"), 0);
}

MR_TEST(sprintf, prefix_hex_left_width) {
    char buf[32];
    int ret;

    /* Check left alignment */
    ret = mr_sprintf(buf, "%-#8x", 0x1aU);
    MR_TEST_ASSERT_EQ_INT(ret, 8);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0x1a    "), 0);
}

MR_TEST(sprintf, prefix_space_width) {
    char buf[32];
    int ret;

    /* Check alternate form */
    ret = mr_sprintf(buf, "%#6x|%#6o|%#7b", 0x12U, 8U, 3U);
    MR_TEST_ASSERT_EQ_INT(ret, 21);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "  0x12|   010|   0b11"), 0);
}

MR_TEST(sprintf, prefix_octal_zero_pad) {
    char buf[32];
    int ret;

    /* Check zero padding */
    ret = mr_sprintf(buf, "%#08o", 0755U);
    MR_TEST_ASSERT_EQ_INT(ret, 8);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "00000755"), 0);
}

MR_TEST(sprintf, plus_precision) {
    char buf[32];
    int ret;

    /* Check explicit sign */
    ret = mr_sprintf(buf, "%+.4d", 42);
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "+0042"), 0);
}

MR_TEST(sprintf, left_zero_precision) {
    char buf[32];
    int ret;

    /* Check zero padding */
    ret = mr_sprintf(buf, "%-08.3d", 12);
    MR_TEST_ASSERT_EQ_INT(ret, 8);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "012     "), 0);
}

MR_TEST(sprintf, precision_exceeds_width) {
    char buf[32];
    int ret;

    /* Check output precision */
    ret = mr_sprintf(buf, "%5.10d", 42);
    MR_TEST_ASSERT_EQ_INT(ret, 10);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0000000042"), 0);
}

MR_TEST(sprintf, star_width_zero) {
    char buf[32];
    int ret;

    /* Check signed conversion */
    ret = mr_sprintf(buf, "%*d", 0, 42);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "42"), 0);
}

MR_TEST(sprintf, string_huge_precision) {
    char buf[32];
    int ret;

    /* Check output precision */
    ret = mr_sprintf(buf, "%.999999s", "hi");
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "hi"), 0);
}

MR_TEST(sprintf, string_precision_beyond_len) {
    char buf[32];
    int ret;

    /* Check output precision */
    ret = mr_sprintf(buf, "%10.6s", "hi");
    MR_TEST_ASSERT_EQ_INT(ret, 10);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "        hi"), 0);
}

MR_TEST(sprintf, char_ignores_precision) {
    char buf[32];
    int ret;

    /* Check output precision */
    ret = mr_sprintf(buf, "%5.3c", 'A');
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "    A"), 0);
}

MR_TEST(sprintf, hh_narrow_modulo) {
    char buf[32];
    int ret;

    /* Narrowing to signed char is implementation defined but wraps on GCC */
    ret = mr_sprintf(buf, "%hhd|%hhu", 300, 300);
    MR_TEST_EXPECT_EQ_INT(ret, 5);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(buf, "44|44"), 0);
}

MR_TEST(sprintf, h_narrow_modulo) {
    char buf[32];
    int ret;

    /* Check unsigned conversion */
    ret = mr_sprintf(buf, "%hd|%hu", 32768, 65536);
    MR_TEST_EXPECT_EQ_INT(ret, 8);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(buf, "-32768|0"), 0);
}

MR_TEST(sprintf, ll_unsigned_max_bases) {
    char buf[64];
    int ret;

    /* Check hexadecimal conversion */
    ret = mr_sprintf(buf, "%llx|%llo", ULLONG_MAX, ULLONG_MAX);
    MR_TEST_ASSERT_EQ_INT(ret, 39);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(buf, "ffffffffffffffff|1777777777777777777777"), 0);
}

MR_TEST(sprintf, unknown_conv_echo) {
    char buf[32];
    int ret;

    /* Check unknown conversion */
    ret = mr_sprintf(buf, "a%qb", 1);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "a%qb"), 0);

    /* Trailing percent with no conversion echoes once and terminates */
    ret = mr_sprintf(buf, "abc%");
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "abc%"), 0);
}

MR_TEST(sprintf, float_conv_consumes_arg) {
    char buf[32];
    int ret;

    /* Check floating conversion */
    ret = mr_sprintf(buf, "x%f=%d", 1.5, 42);
    /* The echoed specifier is six characters in total */
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "x%f=42"), 0);
}

MR_TEST(sprintf, sprintf_no_buffer_cap) {
    char buf[128];
    int ret;

    /* Check left alignment */
    ret = mr_sprintf(buf, "%-100d", 7);
    MR_TEST_ASSERT_EQ_INT(ret, 100);
    MR_TEST_ASSERT_EQ_INT(buf[0], '7');
    MR_TEST_ASSERT_EQ_INT(buf[99], ' ');
    MR_TEST_ASSERT_EQ_INT(buf[100], '\0');
}

MR_TEST(sprintf, snprintf_null_buf_nonzero_size) {
    int ret;

    /* Check signed conversion */
    ret = mr_snprintf(MR_NULL, 16, "%d", 12345);
    MR_TEST_ASSERT_EQ_INT(ret, 5);
}

MR_TEST(sprintf, snprintf_truncation_returns_needed) {
    char buf[6];
    int ret;

    /* Check signed conversion */
    ret = mr_snprintf(buf, sizeof(buf), "%d-%d", 123, 456);
    MR_TEST_ASSERT_EQ_INT(ret, 7);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "123-4"), 0);
}

MR_TEST(sprintf, pointer_explicit_width) {
    const void *ptr;
    char buf[32];
    int ret;

    /* Prepare test data */
    ptr = (void *)0x1234;

    /* Check output field width */
    ret = mr_sprintf(buf, "%12p", ptr);
    MR_TEST_ASSERT_EQ_INT(ret, 12);
}

typedef struct test_cb_buf {
    char data[64];
    mr_size_t len;
} test_cb_buf_t;

static void test_cb_out(char c, void *ctx) {
    test_cb_buf_t *b;

    b = (test_cb_buf_t *)ctx;

    if (b->len + 1U < sizeof(b->data)) {
        b->data[b->len++] = c;
        b->data[b->len] = '\0';
    }
}

static int test_vcb_helper(test_cb_buf_t *b, const char *fmt, ...) {
    mr_va_list args;
    int ret;

    b->len = 0U;
    b->data[0] = '\0';
    mr_va_start(args, fmt);
    ret = mr_vcbprintf(test_cb_out, b, fmt, args);
    mr_va_end(args);
    return ret;
}

MR_TEST(sprintf, j_t_modifiers_long_double_and_vcbprintf) {
    test_cb_buf_t cb;
    char buf[64];
    int ret;

    /* Check signed conversion */
    ret = mr_snprintf(buf, sizeof(buf), "%jd|%td", (long long)-42,
                      (mr_intptr_t)123);
    MR_TEST_EXPECT_EQ_INT(ret, 7);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(buf, "-42|123"), 0);

    /* Check floating conversion */
    ret = mr_snprintf(buf, sizeof(buf), "%Lf|%d", (long double)1.5, 99);
    MR_TEST_EXPECT_EQ_INT(ret, 5);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(buf, "%f|99"), 0);

    /* Check length modifiers */
    ret = test_vcb_helper(&cb, "cb:%s=%u", "ok", 7U);
    MR_TEST_EXPECT_EQ_INT(ret, 7);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(cb.data, "cb:ok=7"), 0);
}

MR_TEST(sprintf, fmt3_flag_kitchen_hex) {
    char buf[32];
    int ret;

    /* '#' adds the 0x prefix, '-' clears '0', '+' and ' ' are inert for
     * unsigned conversions, precision 4 zero extends the two digits
     */
    ret = mr_sprintf(buf, "%-+ #012.4x", 0xabU);
    MR_TEST_ASSERT_EQ_INT(ret, 12);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0x00ab      "), 0);
}

MR_TEST(sprintf, fmt3_both_sign_flags) {
    char buf[32];
    int ret;

    /* Check zero padding */
    ret = mr_sprintf(buf, "% +d|% +05d", 12, -12);
    MR_TEST_ASSERT_EQ_INT(ret, 9);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "+12|-0012"), 0);
}

MR_TEST(sprintf, fmt3_star_neg_width_prec) {
    char buf[32];
    int ret;

    /* A negative star width means left justify with the absolute width */
    ret = mr_sprintf(buf, "%*.*d|%0*.*d", -8, -3, 12, -8, 4, 12);
    MR_TEST_ASSERT_EQ_INT(ret, 17);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "12      |0012    "), 0);
}

MR_TEST(sprintf, fmt3_upper_hex_all) {
    char buf[32];
    int ret;

    /* Check zero padding */
    ret = mr_sprintf(buf, "%#012.6X", 0xabU);
    MR_TEST_ASSERT_EQ_INT(ret, 12);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0X00000000AB"), 0);
}

MR_TEST(sprintf, fmt3_octal_hash_big_prec_zero) {
    char buf[32];
    int ret;

    /* C99: '#o' only forces the leading zero when precision does not
     * already supply one, so ten zeros are emitted without an extra digit
     */
    ret = mr_sprintf(buf, "%#.10o", 0U);
    MR_TEST_ASSERT_EQ_INT(ret, 10);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "0000000000"), 0);
}

MR_TEST(sprintf, fmt3_char_zero_width) {
    char buf[16];
    int ret;

    /* Check output field width */
    ret = mr_sprintf(buf, "%6c", '\0');
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(buf[0], ' ');
    MR_TEST_ASSERT_EQ_INT(buf[4], ' ');
    MR_TEST_ASSERT_EQ_INT(buf[5], '\0');

    /* Check left alignment */
    ret = mr_sprintf(buf, "%-6c", 'Z');
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "Z     "), 0);
}

MR_TEST(sprintf, fmt3_string_prec_embedded_nul) {
    char src[6] = {'a', 'b', '\0', 'c', 'd', 'e'};
    char buf[16];
    int ret;

    mr_memset(buf, 0xaa, sizeof(buf));

    /* Precision limits the scan but does not include a terminating null */
    ret = mr_sprintf(buf, "%.5s", src);
    MR_TEST_EXPECT_EQ_INT(ret, 2);
    MR_TEST_EXPECT_EQ_INT(buf[0], 'a');
    MR_TEST_EXPECT_EQ_INT(buf[1], 'b');
    MR_TEST_EXPECT_EQ_INT(buf[2], '\0');
    MR_TEST_EXPECT_EQ_UINT((mr_uint8_t)buf[3], 0xaaU);
}

MR_TEST(sprintf, fmt3_pointer_left_width) {
    const void *ptr;
    char buf[32];
    int ret;

    ptr = (void *)0x1234;

    /* The pointer representation is implementation defined, this engine
     * prints raw hex without a prefix when a width is spelled out
     */
    ret = mr_sprintf(buf, "%-20p", ptr);
    MR_TEST_ASSERT_EQ_INT(ret, 20);
    MR_TEST_ASSERT_EQ_INT(buf[0], '1');
    MR_TEST_ASSERT_EQ_INT(buf[3], '4');
    MR_TEST_ASSERT_EQ_INT(buf[4], ' ');
    MR_TEST_ASSERT_EQ_INT(buf[19], ' ');
    MR_TEST_ASSERT_EQ_INT(buf[20], '\0');
}

MR_TEST(sprintf, fmt3_length_wrap_hd) {
    char buf[32];
    int ret;

    /* INT_MIN + 32768 = 0x80008000 narrows to short -32768, and the
     * unsigned byte conversion of -1 narrows to 255
     */
    ret = mr_sprintf(buf, "%hd|%hhu", INT_MIN + 32768, (unsigned int)-1);
    MR_TEST_ASSERT_EQ_INT(ret, 10);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "-32768|255"), 0);
}

MR_TEST(sprintf, fmt3_ll_boundaries) {
    char buf[64];
    int ret;

    /* Check hexadecimal conversion */
    ret = mr_sprintf(buf, "%llu|%lld|%llx", ULLONG_MAX, LLONG_MIN,
                     (unsigned long long)4294967296ULL);
    MR_TEST_ASSERT_EQ_INT(ret, 51);
    MR_TEST_ASSERT_EQ_INT(
        mr_strcmp(buf, "18446744073709551615|-9223372036854775808|100000000"),
        0);
}

MR_TEST(sprintf, fmt3_arg_discipline_unknown) {
    char buf[32];
    int ret;

    /* Undefined in C99, this engine echoes %q verbatim and keeps the two
     * valid conversions aligned with the two supplied arguments
     */
    ret = mr_sprintf(buf, "%d%q%d", 1, 2);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "1%q2"), 0);
}

MR_TEST(sprintf, fmt3_star_successive) {
    char buf[32];
    int ret;

    /* Check signed conversion */
    ret = mr_sprintf(buf, "%*d|%*d", 6, 12, 7, -12);
    MR_TEST_ASSERT_EQ_INT(ret, 14);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "    12|    -12"), 0);
}

MR_TEST(sprintf, fmt3_literal_between) {
    char buf[32];
    int ret;

    /* The percent escape leaves the next argument and literal intact. */
    ret = mr_sprintf(buf, "%d%%d%d", 7, 8);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "7%d8"), 0);
}

MR_TEST(sprintf, fmt3_snprintf_boundary) {
    char buf[8];
    int ret;

    /* Check signed conversion */
    ret = mr_snprintf(MR_NULL, 0, "%d", 42);
    MR_TEST_ASSERT_EQ_INT(ret, 2);

    /* Check bounded output */
    ret = mr_snprintf(buf, 1, "abcdef");
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(buf[0], '\0');

    ret = mr_snprintf(buf, 5, "abcdef");
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "abcd"), 0);

    ret = mr_snprintf(buf, 6, "abcdef");
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "abcde"), 0);

    ret = mr_snprintf(buf, 7, "abcdef");
    MR_TEST_ASSERT_EQ_INT(ret, 6);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "abcdef"), 0);
    MR_TEST_ASSERT_EQ_INT(buf[6], '\0');
}

/* Each table entry is deliberately a separately selectable regression test */
#define SPRINTF_CASE0(_name, _format, _expected)                               \
    MR_TEST(sprintf_matrix, _name) {                                           \
        char buffer[96];                                                       \
        int ret;                                                               \
                                                                               \
        /* Format test output */                                               \
        ret = mr_sprintf(buffer, _format);                                     \
                                                                               \
        /* Check result */                                                     \
        MR_TEST_ASSERT_EQ_INT(ret, (mr_int64_t)mr_strlen(_expected));          \
        MR_TEST_ASSERT_EQ_INT(mr_strcmp(buffer, _expected), 0);                \
    }

#define SPRINTF_CASE1(_name, _format, _value, _expected)                       \
    MR_TEST(sprintf_matrix, _name) {                                           \
        char buffer[96];                                                       \
        int ret;                                                               \
                                                                               \
        /* Format test output */                                               \
        ret = mr_sprintf(buffer, _format, _value);                             \
                                                                               \
        /* Check result */                                                     \
        MR_TEST_ASSERT_EQ_INT(ret, (mr_int64_t)mr_strlen(_expected));          \
        MR_TEST_ASSERT_EQ_INT(mr_strcmp(buffer, _expected), 0);                \
    }

#define SPRINTF_CASE2(_name, _format, _first, _second, _expected)              \
    MR_TEST(sprintf_matrix, _name) {                                           \
        char buffer[96];                                                       \
        int ret;                                                               \
                                                                               \
        /* Format test output */                                               \
        ret = mr_sprintf(buffer, _format, _first, _second);                    \
                                                                               \
        /* Check result */                                                     \
        MR_TEST_ASSERT_EQ_INT(ret, (mr_int64_t)mr_strlen(_expected));          \
        MR_TEST_ASSERT_EQ_INT(mr_strcmp(buffer, _expected), 0);                \
    }

#define SPRINTF_CASE3(_name, _format, _first, _second, _third, _expected)      \
    MR_TEST(sprintf_matrix, _name) {                                           \
        char buffer[96];                                                       \
        int ret;                                                               \
                                                                               \
        /* Format test output */                                               \
        ret = mr_sprintf(buffer, _format, _first, _second, _third);            \
                                                                               \
        /* Check result */                                                     \
        MR_TEST_ASSERT_EQ_INT(ret, (mr_int64_t)mr_strlen(_expected));          \
        MR_TEST_ASSERT_EQ_INT(mr_strcmp(buffer, _expected), 0);                \
    }

/* Decimal conversion and sign handling */
SPRINTF_CASE1(decimal_zero, "%d", 0, "0")
SPRINTF_CASE1(decimal_one, "%d", 1, "1")
SPRINTF_CASE1(decimal_negative_one, "%d", -1, "-1")
SPRINTF_CASE1(decimal_int_max, "%d", INT_MAX, "2147483647")
SPRINTF_CASE1(integer_zero, "%i", 0, "0")
SPRINTF_CASE1(integer_positive, "%i", 73, "73")
SPRINTF_CASE1(integer_negative, "%i", -73, "-73")
SPRINTF_CASE1(unsigned_zero, "%u", 0U, "0")
SPRINTF_CASE1(unsigned_one, "%u", 1U, "1")
SPRINTF_CASE1(unsigned_mid, "%u", 4000000000U, "4000000000")

/* Alternate bases exercise every digit table and prefix branch */
SPRINTF_CASE1(hex_zero, "%x", 0U, "0")
SPRINTF_CASE1(hex_lower_digits, "%x", 0xabcdefU, "abcdef")
SPRINTF_CASE1(hex_lower_mixed, "%x", 0x10afU, "10af")
SPRINTF_CASE1(hex_lower_max, "%x", UINT_MAX, "ffffffff")
SPRINTF_CASE1(hex_upper_digits, "%X", 0xabcdefU, "ABCDEF")
SPRINTF_CASE1(hex_upper_mixed, "%X", 0x10afU, "10AF")
SPRINTF_CASE1(hex_upper_max, "%X", UINT_MAX, "FFFFFFFF")
SPRINTF_CASE1(octal_zero, "%o", 0U, "0")
SPRINTF_CASE1(octal_one, "%o", 1U, "1")
SPRINTF_CASE1(octal_mixed, "%o", 01234567U, "1234567")
SPRINTF_CASE1(octal_max, "%o", UINT_MAX, "37777777777")
SPRINTF_CASE1(binary_zero, "%b", 0U, "0")
SPRINTF_CASE1(binary_one, "%b", 1U, "1")
SPRINTF_CASE1(binary_mixed, "%b", 0x25U, "100101")
SPRINTF_CASE1(binary_high_bit, "%b", 0x80000000U,
              "10000000000000000000000000000000")

/* Width, padding, and sign flags use mutually exclusive formatter paths */
SPRINTF_CASE1(width_decimal, "%5d", 12, "   12")
SPRINTF_CASE1(width_zero_decimal, "%05d", 12, "00012")
SPRINTF_CASE1(width_left_decimal, "%-5d", 12, "12   ")
SPRINTF_CASE1(width_negative_decimal, "%5d", -12, "  -12")
SPRINTF_CASE1(width_zero_negative_decimal, "%05d", -12, "-0012")
SPRINTF_CASE1(width_left_negative_decimal, "%-5d", -12, "-12  ")
SPRINTF_CASE1(sign_space_negative, "% d", -12, "-12")
SPRINTF_CASE1(prefix_hex_lower, "%#x", 0x12U, "0x12")
SPRINTF_CASE1(prefix_hex_upper, "%#X", 0x12U, "0X12")
SPRINTF_CASE1(prefix_octal, "%#o", 012U, "012")
SPRINTF_CASE1(prefix_binary, "%#b", 5U, "0b101")
SPRINTF_CASE1(prefix_width_hex, "%#08x", 0xffU, "0x0000ff")
SPRINTF_CASE1(prefix_left_binary, "%-#8b", 3U, "0b11    ")

/* Alternate form does not add a redundant base marker for a zero value */
SPRINTF_CASE1(prefix_hex_zero, "%#x", 0U, "0")
SPRINTF_CASE1(prefix_upper_hex_zero, "%#X", 0U, "0")
SPRINTF_CASE1(prefix_octal_zero, "%#o", 0U, "0")
SPRINTF_CASE1(prefix_binary_zero, "%#b", 0U, "0")
SPRINTF_CASE1(prefix_hex_zero_width, "%#5x", 0U, "    0")
SPRINTF_CASE1(prefix_octal_zero_width, "%#05o", 0U, "00000")

/* Precision is parsed independently from width and flags */
SPRINTF_CASE1(precision_zero_decimal, "%.0d", 0, "0")
SPRINTF_CASE1(precision_dot_only_decimal, "%.d", 0, "0")
SPRINTF_CASE1(precision_dot_only_string, "%.s", "hello", "")
SPRINTF_CASE1(precision_decimal, "%.4d", 12, "0012")
SPRINTF_CASE1(precision_negative_decimal, "%.4d", -12, "-0012")
SPRINTF_CASE1(precision_hex, "%.5x", 0x12U, "00012")
SPRINTF_CASE1(precision_width_decimal, "%8.3d", 12, "     012")
SPRINTF_CASE1(precision_zero_width_decimal, "%08.3d", 12, "00000012")

/* Character and string field widths cover both flush directions */
SPRINTF_CASE1(char_width, "%4c", 'A', "   A")
SPRINTF_CASE1(char_left, "%-4c", 'A', "A   ")
SPRINTF_CASE1(char_zero_flag, "%04c", 'A', "   A")
SPRINTF_CASE1(char_width_one, "%1c", 'A', "A")
SPRINTF_CASE1(char_width_zero, "%0c", 'A', "A")
SPRINTF_CASE1(string_width, "%8s", "hello", "   hello")
SPRINTF_CASE1(string_left, "%-8s", "hello", "hello   ")
SPRINTF_CASE1(string_precision, "%.3s", "hello", "hel")
SPRINTF_CASE1(string_zero_precision, "%.0s", "hello", "")
SPRINTF_CASE1(string_width_precision, "%8.3s", "hello", "     hel")
SPRINTF_CASE1(string_left_precision, "%-8.3s", "hello", "hel     ")

/* Dynamic width and precision cover the argument-driven parser branches */
SPRINTF_CASE2(star_width, "%*d", 6, 12, "    12")
SPRINTF_CASE2(star_width_negative, "%*d", -6, 12, "12    ")
SPRINTF_CASE2(star_precision, "%.*d", 4, 12, "0012")
SPRINTF_CASE2(star_precision_negative, "%.*d", -1, 12, "12")
SPRINTF_CASE2(star_string_width, "%*s", 6, "hi", "    hi")
SPRINTF_CASE3(star_width_precision, "%*.*d", 7, 4, 12, "   0012")
SPRINTF_CASE3(star_width_precision_left, "%*.*d", -7, 4, 12, "0012   ")
SPRINTF_CASE3(star_string_width_precision, "%*.*s", 6, 3, "hello", "   hel")

/* Length modifiers select every integer argument extraction branch */
SPRINTF_CASE1(short_signed, "%hd", (int)-123, "-123")
SPRINTF_CASE1(char_signed, "%hhd", (int)-12, "-12")
SPRINTF_CASE1(long_signed, "%ld", (long)-123456L, "-123456")
SPRINTF_CASE1(long_long_signed, "%lld", (long long)-123456789LL, "-123456789")
SPRINTF_CASE1(long_long_unsigned, "%llu", (unsigned long long)123456789ULL,
              "123456789")
SPRINTF_CASE1(size_unsigned, "%zu", (mr_size_t)99, "99")

/* Signed zero padding keeps the sign before every inserted zero */
SPRINTF_CASE1(zero_pad_negative_width_six, "%06d", -12, "-00012")
SPRINTF_CASE1(zero_pad_plus_positive, "%+05d", 12, "+0012")
SPRINTF_CASE1(zero_pad_plus_negative, "%+05d", -12, "-0012")
SPRINTF_CASE1(zero_pad_space_positive, "% 05d", 12, " 0012")
SPRINTF_CASE1(zero_pad_space_negative, "% 05d", -12, "-0012")
SPRINTF_CASE1(zero_pad_flag_precedence, "% +05d", 12, "+0012")
SPRINTF_CASE1(zero_pad_left_ignored, "%-05d", -12, "-12  ")
SPRINTF_CASE1(zero_pad_left_plus, "%-+05d", 12, "+12  ")
SPRINTF_CASE1(zero_pad_precision_negative, "%08.3d", -12, "-0000012")
SPRINTF_CASE1(zero_pad_special_decimal, "%#05d", -12, "-0012")
SPRINTF_CASE1(zero_pad_plus_width, "%+08d", 12, "+0000012")
SPRINTF_CASE1(zero_pad_plus_negative_width, "%+08d", -12, "-0000012")
SPRINTF_CASE2(zero_pad_dynamic_width, "%0*d", 5, -12, "-0012")
SPRINTF_CASE2(zero_pad_dynamic_left, "%0*d", -5, 12, "12   ")

MR_TEST(sprintf_matrix, zero_pad_negative_snprintf_truncated) {
    char buffer[4];
    int ret;

    /* Check zero padding */
    ret = mr_snprintf(buffer, sizeof(buffer), "%05d", -12);
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buffer, "-00"), 0);
}

MR_TEST(sprintf_matrix, zero_pad_negative_snprintf_size_one) {
    char buffer[1];
    int ret;

    /* Check zero padding */
    ret = mr_snprintf(buffer, sizeof(buffer), "%05d", -12);
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_ASSERT_EQ_INT(buffer[0], '\0');
}

MR_TEST(sprintf_matrix, snprintf_size_zero_preserves_buffer) {
    char buffer[2] = {'X', '\0'};
    int ret;

    /* Check string conversion */
    ret = mr_snprintf(buffer, 0, "%s", "abc");
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(buffer[0], 'X');
    MR_TEST_ASSERT_EQ_INT(buffer[1], '\0');
}

MR_TEST(sprintf_matrix, snprintf_exact_limit) {
    char buffer[4] = {'X', 'X', 'X', 'X'};
    int ret;

    /* Check string conversion */
    ret = mr_snprintf(buffer, 3, "%s", "abc");
    MR_TEST_ASSERT_EQ_INT(ret, 3);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buffer, "ab"), 0);
    MR_TEST_ASSERT_EQ_INT(buffer[3], 'X');
}

MR_TEST(sprintf_matrix, snprintf_compound_truncation) {
    char buffer[6] = {'X', 'X', 'X', 'X', 'X', 'X'};
    int ret;

    /* Check alternate form */
    ret = mr_snprintf(buffer, sizeof(buffer), "%#x:%s", 0x12U, "abc");
    MR_TEST_ASSERT_EQ_INT(ret, 8);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buffer, "0x12:"), 0);
}

MR_TEST(sprintf_matrix, character_null_preserves_following_output) {
    char buffer[4];
    int ret;

    /* Check hexadecimal conversion */
    ret = mr_sprintf(buffer, "%cX", '\0');
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(buffer[0], '\0');
    MR_TEST_ASSERT_EQ_INT(buffer[1], 'X');
    MR_TEST_ASSERT_EQ_INT(buffer[2], '\0');
}

MR_TEST(sprintf_matrix, pointer_default_shape) {
    char buffer[32];
    int ret;

    /* Check pointer conversion */
    ret = mr_sprintf(buffer, "%p", MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, (int)((sizeof(void *) << 1) + 2));
    MR_TEST_ASSERT_EQ_INT(buffer[0], '0');
    MR_TEST_ASSERT_EQ_INT(buffer[1], 'x');
    MR_TEST_ASSERT_EQ_INT(buffer[ret - 1], '0');
}

MR_TEST(sprintf_matrix, null_string_width_precision) {
    char buffer[16];
    int ret;

    /* Check output precision */
    ret = mr_sprintf(buffer, "%8.4s", MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, 8);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buffer, "    (nul"), 0);
}

#undef SPRINTF_CASE3
#undef SPRINTF_CASE2
#undef SPRINTF_CASE1
#undef SPRINTF_CASE0
#endif /* defined(MR_USE_SPRINTF) */
#endif /* defined(MR_USE_TEST) */
