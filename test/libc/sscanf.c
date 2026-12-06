/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_SSCANF)
#include <mrX/libc/mr_sscanf.h>
#include <mrX/libc/mr_string.h>
#include <limits.h>
#include <stdio.h>

MR_TEST(sscanf, basic) {
    int val, ret;
    char buf[8];

    /* Check input field width */
    ret = mr_sscanf("42 hello", "%d %7s", &val, buf);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(val, 42);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "hello"), 0);
}

MR_TEST(sscanf, null_empty) {
    int val;

    /* Check signed conversion */
    MR_TEST_ASSERT_EQ_INT(mr_sscanf("", "%d", &val), -1);
    MR_TEST_ASSERT_EQ_INT(mr_sscanf("123", "", &val), 0);
    MR_TEST_ASSERT_EQ_INT(mr_sscanf(MR_NULL, "%d", &val), -1);
    MR_TEST_ASSERT_EQ_INT(mr_sscanf("123", MR_NULL, &val), -1);
}

MR_TEST(sscanf, numeric_formats) {
    unsigned int u;
    int ret;
    char ch;
    int d;
    int n;

    /* Check signed conversion */
    ret = mr_sscanf("-42", "%d", &d);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(d, -42);

    /* Check unsigned conversion */
    ret = mr_sscanf("4294967295", "%u", &u);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_UINT(u, 4294967295U);

    /* Check hexadecimal conversion */
    ret = mr_sscanf("1aF", "%x", &u);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_UINT(u, 0x1AFU);

    /* Check octal conversion */
    ret = mr_sscanf("755", "%o", &u);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_UINT(u, 0755U);

    /* Check character conversion */
    ret = mr_sscanf("Z", "%c", &ch);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(ch, 'Z');

    /* Check consumed input length */
    ret = mr_sscanf("12abc", "%d%n", &d, &n);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(d, 12);
    MR_TEST_ASSERT_EQ_INT(n, 2);
}

MR_TEST(sscanf, width_and_whitespace) {
    char buf[8];
    int ret;
    int a;
    int b;

    /* Check input field width */
    ret = mr_sscanf("1234", "%2d%d", &a, &b);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(a, 12);
    MR_TEST_ASSERT_EQ_INT(b, 34);

    /* Check signed conversion */
    ret = mr_sscanf("  7\t8", "%d %d", &a, &b);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(a, 7);
    MR_TEST_ASSERT_EQ_INT(b, 8);

    /* Check width and whitespace */
    ret = mr_sscanf("100%", "%d%%", &a);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(a, 100);

    /* Check suppressed assignment */
    ret = mr_sscanf("skip 9", "%*s %d", &a);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(a, 9);

    /* Check input field width */
    ret = mr_sscanf("abcXYZ", "%3s", buf);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "abc"), 0);
}

MR_TEST(sscanf, scanset_and_partial) {
    char buf[8];
    int val;
    int ret;

    /* Check scanset parsing */
    ret = mr_sscanf("hello123", "%[a-z]", buf);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(buf, "hello"), 0);

    /* Check signed conversion */
    ret = mr_sscanf("42 x", "%d %d", &val, &val);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(val, 42);
}

MR_TEST(sscanf, decimal_int_limits) {
    char input[3 * sizeof(int) * CHAR_BIT + 2];
    int lower;
    int upper;
    int ret;

    /* Prepare test data */
    lower = 0;
    upper = 0;

    /* Check signed conversion */
    snprintf(input, sizeof(input), "%d %d", INT_MIN, INT_MAX);
    ret = mr_sscanf(input, "%d %d", &lower, &upper);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_EXPECT_EQ_INT(lower, INT_MIN);
    MR_TEST_EXPECT_EQ_INT(upper, INT_MAX);
}

MR_TEST(sscanf, decimal_unsigned_limit) {
    char input[sizeof(unsigned int) * CHAR_BIT + 1];
    unsigned int value;
    int ret;

    /* Prepare test data */
    value = 0U;

    /* Check unsigned conversion */
    snprintf(input, sizeof(input), "%u", UINT_MAX);
    ret = mr_sscanf(input, "%u", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_EXPECT_EQ_UINT(value, UINT_MAX);
}

MR_TEST(sscanf, hhu_in_range) {
    unsigned char value;
    int ret;

    /* Prepare test data */
    value = 0U;

    /* Check unsigned conversion */
    ret = mr_sscanf("255", "%hhu", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_UINT(value, 255U);
}

MR_TEST(sscanf, hd_in_range) {
    short value;
    int ret;

    /* Prepare test data */
    value = 0;

    /* Check signed conversion */
    ret = mr_sscanf("-32768", "%hd", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_EXPECT_EQ_INT(value, -32768);
}

MR_TEST(sscanf, n_counts_whitespace) {
    int value;
    int count;
    int ret;

    /* Prepare test data */
    value = 0;
    count = -1;

    /* Check consumed input length */
    ret = mr_sscanf("  42x", "%d%n", &value, &count);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(value, 42);
    MR_TEST_ASSERT_EQ_INT(count, 4);
}

MR_TEST(sscanf, n_not_written_on_mismatch) {
    int value;
    int count;
    int ret;

    /* Prepare test data */
    value = 0;
    count = -1;

    /* Check consumed input length */
    ret = mr_sscanf("12zy", "%d x%n", &value, &count);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(value, 12);
    MR_TEST_ASSERT_EQ_INT(count, -1);
}

MR_TEST(sscanf, trailing_literal_unmatched) {
    int value;
    int ret;

    /* Prepare test data */
    value = 0;

    /* Check hexadecimal conversion */
    ret = mr_sscanf("12", "%d x", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(value, 12);
}

MR_TEST(sscanf, whitespace_only_eof) {
    int value;

    /* Prepare test data */
    value = 0;

    /* Check signed conversion */
    MR_TEST_ASSERT_EQ_INT(mr_sscanf("   ", "%d", &value), -1);
    MR_TEST_ASSERT_EQ_INT(value, 0);
}

MR_TEST(sscanf, hex_prefix_partial) {
    unsigned int expected;
    int expected_ret, ret;
    unsigned int value;

    /* Prepare test data */
    expected = 7U;
    value = 7U;

    /* Check hexadecimal conversion */
    expected_ret = sscanf("0x", "%x", &expected);
    ret = mr_sscanf("0x", "%x", &value);
    MR_TEST_EXPECT_EQ_INT(ret, expected_ret);
    MR_TEST_EXPECT_EQ_UINT(value, expected);
}

MR_TEST(sscanf, hex_prefix_upper) {
    unsigned int value;
    int ret;

    /* Prepare test data */
    value = 0U;

    /* Check hexadecimal conversion */
    ret = mr_sscanf("0X1F", "%x", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_UINT(value, 31U);
}

MR_TEST(sscanf, i_negative_bases) {
    int value;
    int ret;

    /* Prepare test data */
    value = 0;

    /* Check signed conversion */
    ret = mr_sscanf("-0x10", "%i", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(value, -16);

    ret = mr_sscanf("-0755", "%i", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(value, -493);
}

MR_TEST(sscanf, u_explicit_plus) {
    unsigned int value;
    int ret;

    /* Prepare test data */
    value = 0U;

    /* Check unsigned conversion */
    ret = mr_sscanf("+5", "%u", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_UINT(value, 5U);
}

MR_TEST(sscanf, u_negative_value) {
    unsigned int value;
    int ret;

    /* Prepare test data */
    value = 0U;

    /* Check unsigned conversion */
    ret = mr_sscanf("-1", "%u", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_UINT(value, 4294967295U);
}

MR_TEST(sscanf, double_sign_mismatch) {
    int value;
    int ret;

    /* Prepare test data */
    value = -999;

    /* Check signed conversion */
    ret = mr_sscanf("++5", "%d", &value);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(value, -999);
}

MR_TEST(sscanf, fmt3_s_width_limit) {
    char first[8] = {0};
    char second[8] = {0};
    int ret;

    /* Check input field width */
    ret = mr_sscanf("abcdef", "%3s%4s", first, second);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(first, "abc"), 0);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(second, "def"), 0);
}

MR_TEST(sscanf, fmt3_c_multiple) {
    char first[4] = {0};
    char second[4] = {0};
    int ret;

    /* Check input field width */
    ret = mr_sscanf("abcd", "%2c%2c", first, second);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(mr_strncmp(first, "ab", 2), 0);
    MR_TEST_ASSERT_EQ_INT(mr_strncmp(second, "cd", 2), 0);
    MR_TEST_ASSERT_EQ_INT(first[2], '\0');
}

/* Keep parsing inputs independently selectable for focused regressions */
#define SSCANF_INT_CASE(_name, _input, _format, _ret, _expected)               \
    MR_TEST(sscanf_matrix, _name) {                                            \
        int value = -999;                                                      \
        int ret;                                                               \
                                                                               \
        /* Parse test input */                                                 \
        ret = mr_sscanf(_input, _format, &value);                              \
                                                                               \
        /* Check result */                                                     \
        MR_TEST_ASSERT_EQ_INT(ret, _ret);                                      \
        MR_TEST_ASSERT_EQ_INT(value, _expected);                               \
    }

#define SSCANF_UINT_CASE(_name, _input, _format, _ret, _expected)              \
    MR_TEST(sscanf_matrix, _name) {                                            \
        unsigned int value = 0U;                                               \
        int ret;                                                               \
                                                                               \
        /* Parse test input */                                                 \
        ret = mr_sscanf(_input, _format, &value);                              \
                                                                               \
        /* Check result */                                                     \
        MR_TEST_ASSERT_EQ_INT(ret, _ret);                                      \
        MR_TEST_ASSERT_EQ_UINT(value, _expected);                              \
    }

#define SSCANF_STRING_CASE(_name, _input, _format, _ret, _expected)            \
    MR_TEST(sscanf_matrix, _name) {                                            \
        char value[16];                                                        \
        int ret;                                                               \
                                                                               \
        mr_memset(value, 0, sizeof(value));                                    \
        /* Parse test input */                                                 \
        ret = mr_sscanf(_input, _format, value);                               \
                                                                               \
        /* Check result */                                                     \
        MR_TEST_ASSERT_EQ_INT(ret, _ret);                                      \
        MR_TEST_ASSERT_EQ_INT(mr_strcmp(value, _expected), 0);                 \
    }

#define SSCANF_CHAR_CASE(_name, _input, _format, _expected)                    \
    MR_TEST(sscanf_matrix, _name) {                                            \
        char value;                                                            \
        int ret;                                                               \
                                                                               \
        value = '\0';                                                          \
        /* Parse test input */                                                 \
        ret = mr_sscanf(_input, _format, &value);                              \
                                                                               \
        /* Check result */                                                     \
        MR_TEST_ASSERT_EQ_INT(ret, 1);                                         \
        MR_TEST_ASSERT_EQ_INT(value, _expected);                               \
    }

/* Decimal parsing reaches sign, whitespace, width, and mismatch paths */
SSCANF_INT_CASE(decimal_zero, "0", "%d", 1, 0)
SSCANF_INT_CASE(decimal_positive, "73", "%d", 1, 73)
SSCANF_INT_CASE(decimal_negative, "-73", "%d", 1, -73)
SSCANF_INT_CASE(decimal_positive_sign, "+73", "%d", 1, 73)
SSCANF_INT_CASE(decimal_leading_space, "  \t73", "%d", 1, 73)
SSCANF_INT_CASE(decimal_width, "1234", "%2d", 1, 12)
SSCANF_INT_CASE(decimal_suffix, "12x", "%d", 1, 12)
SSCANF_INT_CASE(decimal_mismatch, "x", "%d", 0, -999)
SSCANF_INT_CASE(integer_auto_decimal, "73", "%i", 1, 73)
SSCANF_INT_CASE(integer_auto_hex, "0x20", "%i", 1, 32)
SSCANF_INT_CASE(integer_auto_octal, "0755", "%i", 1, 0755)

/* Unsigned base conversion covers standard prefixes and field widths */
SSCANF_UINT_CASE(unsigned_zero, "0", "%u", 1, 0U)
SSCANF_UINT_CASE(unsigned_width, "1234", "%3u", 1, 123U)
SSCANF_UINT_CASE(hex_lower, "1af", "%x", 1, 0x1afU)
SSCANF_UINT_CASE(hex_prefix, "0x1AF", "%x", 1, 0x1afU)

/* String and scanset conversions differ in whitespace and terminator rules */
SSCANF_STRING_CASE(string_plain, "hello", "%15s", 1, "hello")
SSCANF_STRING_CASE(string_width, "abcdef", "%3s", 1, "abc")
SSCANF_STRING_CASE(string_whitespace, "  hello world", "%15s", 1, "hello")
SSCANF_STRING_CASE(scanset_digits, "123abc", "%[0-9]", 1, "123")

/* Character conversion does not skip whitespace */
SSCANF_CHAR_CASE(char_whitespace, " Z", "%c", ' ')

MR_TEST(sscanf_matrix, chars_width) {
    char value[4];
    int ret;

    /* Init test data */
    mr_memset(value, 0, sizeof(value));
    ret = mr_sscanf("abcd", "%3c", value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(value, "abc", 3), 0);
}

MR_TEST(sscanf_matrix, literal_mismatch) {
    /* Check literal mismatch */
    MR_TEST_ASSERT_EQ_INT(mr_sscanf("x", "y"), 0);
}

MR_TEST(sscanf_matrix, partial_assignment) {
    int second;
    int first;
    int ret;

    /* Check signed conversion */
    ret = mr_sscanf("12 x", "%d %d", &first, &second);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(first, 12);
}

MR_TEST(sscanf_matrix, inverted_scanset) {
    char value[8] = {'X', '\0'};
    int ret;

    /* Check output field width */
    ret = mr_sscanf("abc123", "%7[^0-9]", value);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(value, "abc"), 0);

    ret = mr_sscanf("123", "%7[^0-9]", value);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_ASSERT_EQ_INT(mr_strcmp(value, "abc"), 0);
}

#undef SSCANF_CHAR_CASE
#undef SSCANF_STRING_CASE
#undef SSCANF_UINT_CASE
#undef SSCANF_INT_CASE
#endif /* defined(MR_USE_SSCANF) */
#endif /* defined(MR_USE_TEST) */
