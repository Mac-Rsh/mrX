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

MR_TEST(sprintf, mixed) {
    char buf[128];
    int ret;

    /* Check mixed conversions */
    ret = mr_sprintf(buf, "Val: %d, Str: %s, Hex: %x", 42, "world", 255);
    MR_TEST_ASSERT_EQ_INT(ret, 28);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "Val: 42, Str: world, Hex: ff"), 0);
}

MR_TEST(sprintf, pointer) {
    char buf[32];
    int ret;

    ret = mr_sprintf(buf, "%p", (void *)0x12345678);
    MR_TEST_ASSERT_EQ_INT(ret, 2 + 2 * sizeof(void *));
#if defined(MR_USE_ARCH_64B)
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(buf, "0x0000000012345678"), 0);
#else
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(buf, "0x12345678"), 0);
#endif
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

MR_TEST(sprintf, prefix_space_width) {
    char buf[32];
    int ret;

    /* Check alternate form */
    ret = mr_sprintf(buf, "%#6x|%#6o|%#7b", 0x12U, 8U, 3U);
    MR_TEST_ASSERT_EQ_INT(ret, 21);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "  0x12|   010|   0b11"), 0);
}

MR_TEST(sprintf, star_width_zero) {
    char buf[32];
    int ret;

    /* Check signed conversion */
    ret = mr_sprintf(buf, "%*d", 0, 42);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "42"), 0);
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

static void check_format(volatile mr_uint32_t *__test_status,
                         const char *format, const char *buf, int ret,
                         const char *expected) {
    mr_size_t len = mr_strlen(expected);
    int cmp = mr_strncmp(buf, expected, len + 1);

    if ((ret != (int)len) || (cmp != 0)) {
        mr_printf("format='%s', expected='%s', got='%.*s'\n", format, expected,
                  (int)len, buf);
    }
    MR_TEST_EXPECT_EQ_INT(ret, len);
    MR_TEST_EXPECT_EQ_INT(cmp, 0);
}

MR_TEST(sprintf_matrix, signed_fields) {
    static const struct {
        const char *format;
        int value;
        const char *expected;
    } cases[] = {
        {     "%d",       0,          "0"},
        {     "%d",       1,          "1"},
        {     "%d",      -1,         "-1"},
        {     "%d", INT_MAX, "2147483647"},
        {     "%i",       0,          "0"},
        {     "%i",      73,         "73"},
        {     "%i",     -73,        "-73"},
        {    "%5d",      12,      "   12"},
        {   "%05d",      12,      "00012"},
        {   "%-5d",      12,      "12   "},
        {    "%5d",     -12,      "  -12"},
        {   "%05d",     -12,      "-0012"},
        {   "%-5d",     -12,      "-12  "},
        {    "% d",     -12,        "-12"},
        {   "%.0d",       0,          "0"},
        {    "%.d",       0,          "0"},
        {   "%.4d",      12,       "0012"},
        {   "%.4d",     -12,      "-0012"},
        {  "%8.3d",      12,   "     012"},
        { "%08.3d",      12,   "00000012"},
        {  "%+.4d",      42,      "+0042"},
        {"%-08.3d",      12,   "012     "},
        { "%5.10d",      42, "0000000042"},
        {     "%c",     'A',          "A"},
        {  "%5.3c",     'A',      "    A"},
        {    "%4c",     'A',       "   A"},
        {   "%-4c",     'A',       "A   "},
        {   "%04c",     'A',       "   A"},
        {    "%1c",     'A',          "A"},
        {    "%0c",     'A',          "A"},
        {   "%06d",     -12,     "-00012"},
        {  "%+05d",      12,      "+0012"},
        {  "%+05d",     -12,      "-0012"},
        {  "% 05d",      12,      " 0012"},
        {  "% 05d",     -12,      "-0012"},
        { "% +05d",      12,      "+0012"},
        {  "%-05d",     -12,      "-12  "},
        { "%-+05d",      12,      "+12  "},
        { "%08.3d",     -12,   "-0000012"},
        {  "%#05d",     -12,      "-0012"},
        {  "%+08d",      12,   "+0000012"},
        {  "%+08d",     -12,   "-0000012"},
    };
    char buf[96];
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
        int ret = mr_sprintf(buf, cases[i].format, cases[i].value);
        check_format(__test_status, cases[i].format, buf, ret,
                     cases[i].expected);
    }
}

MR_TEST(sprintf_matrix, unsigned_fields) {
    static const struct {
        const char *format;
        unsigned int value;
        const char *expected;
    } cases[] = {
        {         "%u",          0U,                                "0"},
        {         "%u",          1U,                                "1"},
        {         "%u", 4000000000U,                       "4000000000"},
        {         "%x",          0U,                                "0"},
        {         "%x",   0xabcdefU,                           "abcdef"},
        {         "%x",     0x10afU,                             "10af"},
        {         "%x",    UINT_MAX,                         "ffffffff"},
        {         "%X",   0xabcdefU,                           "ABCDEF"},
        {         "%X",     0x10afU,                             "10AF"},
        {         "%X",    UINT_MAX,                         "FFFFFFFF"},
        {         "%o",          0U,                                "0"},
        {         "%o",          1U,                                "1"},
        {         "%o",   01234567U,                          "1234567"},
        {         "%o",    UINT_MAX,                      "37777777777"},
        {         "%b",          0U,                                "0"},
        {         "%b",          1U,                                "1"},
        {         "%b",       0x25U,                           "100101"},
        {         "%b", 0x80000000U, "10000000000000000000000000000000"},
        {        "%#x",       0x12U,                             "0x12"},
        {        "%#X",       0x12U,                             "0X12"},
        {        "%#o",        012U,                              "012"},
        {        "%#b",          5U,                            "0b101"},
        {      "%#08x",       0xffU,                         "0x0000ff"},
        {       "%08X",       0xffU,                         "000000FF"},
        {    "%#08.5x",       0x1aU,                         "0x00001a"},
        {      "%-#8x",       0x1aU,                         "0x1a    "},
        {"%-+ #012.4x",       0xabU,                     "0x00ab      "},
        {   "%#012.6X",       0xabU,                     "0X00000000AB"},
        {      "%#08o",       0755U,                         "00000755"},
        /* Octal '#' must not add a second leading zero beyond precision. */
        {      "%#.3o",          8U,                              "010"},
        {     "%#.10o",          0U,                       "0000000000"},
        {      "%-#8b",          3U,                         "0b11    "},
        {        "%#x",          0U,                                "0"},
        {        "%#X",          0U,                                "0"},
        {        "%#o",          0U,                                "0"},
        {        "%#b",          0U,                                "0"},
        {       "%#5x",          0U,                            "    0"},
        {      "%#05o",          0U,                            "00000"},
        {       "%.5x",       0x12U,                            "00012"},
    };
    char buf[96];
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
        int ret = mr_sprintf(buf, cases[i].format, cases[i].value);
        check_format(__test_status, cases[i].format, buf, ret,
                     cases[i].expected);
    }
}

MR_TEST(sprintf_matrix, string_fields) {
    static const struct {
        const char *format;
        const char *value;
        const char *expected;
    } cases[] = {
        {      "%.s", "hello",           ""},
        {       "%s", "hello",      "hello"},
        {"%.999999s",    "hi",         "hi"},
        {   "%10.6s",    "hi", "        hi"},
        {      "%8s", "hello",   "   hello"},
        {     "%-8s", "hello",   "hello   "},
        {     "%.3s", "hello",        "hel"},
        {     "%.0s", "hello",           ""},
        {    "%8.3s", "hello",   "     hel"},
        {   "%-8.3s", "hello",   "hel     "},
    };
    char buf[96];
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
        int ret = mr_sprintf(buf, cases[i].format, cases[i].value);
        check_format(__test_status, cases[i].format, buf, ret,
                     cases[i].expected);
    }
}

MR_TEST(sprintf_matrix, dynamic_fields) {
    char buf[32];
    int ret;

    ret = mr_sprintf(buf, "%0*d|%0*d", 5, -12, -5, 12);
    check_format(__test_status, "%0*d|%0*d", buf, ret, "-0012|12   ");
    ret = mr_sprintf(buf, "%.*d|%.*d", 4, 12, -1, 12);
    check_format(__test_status, "%.*d|%.*d", buf, ret, "0012|12");
    ret = mr_sprintf(buf, "%*.*d|%*.*d", 7, 4, 12, -7, 4, 12);
    check_format(__test_status, "%*.*d|%*.*d", buf, ret, "   0012|0012   ");
    ret = mr_sprintf(buf, "%*s|%*.*s", 6, "hi", 6, 3, "hello");
    check_format(__test_status, "%*s|%*.*s", buf, ret, "    hi|   hel");
}

MR_TEST(sprintf_matrix, snprintf_boundaries) {
    static const char expected[] = "-0012:0x12:abc";
    char buf[sizeof(expected) + 3];
    mr_size_t size, written, i;
    int ret;

    /* Cut through the sign, padding, prefix, separators and final string. */
    for (size = 0; size < sizeof(buf); size++) {
        mr_memset(buf, 'X', sizeof(buf));
        ret = mr_snprintf(buf, size, "%05d:%#x:%s", -12, 0x12U, "abc");
        MR_TEST_EXPECT_EQ_INT(ret, sizeof(expected) - 1);
        written = 0;
        if (size > 0) {
            written = MR_MIN(size - 1, sizeof(expected) - 1);
            MR_TEST_EXPECT_EQ_INT(mr_memcmp(buf, expected, written), 0);
            MR_TEST_EXPECT_EQ_INT(buf[written], '\0');
            written++;
        }
        for (i = written; i < sizeof(buf); i++) {
            MR_TEST_EXPECT_EQ_INT(buf[i], 'X');
        }
    }
    MR_TEST_EXPECT_EQ_INT(mr_snprintf(buf, sizeof(buf), ""), 0);
    MR_TEST_EXPECT_EQ_INT(buf[0], '\0');
}

MR_TEST(sprintf_matrix, character_null_preserves_following_output) {
    char buffer[4];
    int ret;

    /* A NUL character counts as output and does not end the conversion. */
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

#endif /* defined(MR_USE_SPRINTF) */
#endif /* defined(MR_USE_TEST) */
