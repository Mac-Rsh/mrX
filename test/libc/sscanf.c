/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_SSCANF)
#include <mrX/libc/mr_sscanf.h>
#include <mrX/libc/mr_string.h>
#include <limits.h>

MR_TEST(sscanf, null_empty) {
    int value = 73;

    MR_TEST_EXPECT_EQ_INT(mr_sscanf(MR_NULL, "%d", &value), -1);
    MR_TEST_EXPECT_EQ_INT(mr_sscanf("123", MR_NULL, &value), -1);
    MR_TEST_EXPECT_EQ_INT(mr_sscanf("", "%d", &value), -1);
    MR_TEST_EXPECT_EQ_INT(mr_sscanf("   ", "%d", &value), -1);
    MR_TEST_EXPECT_EQ_INT(mr_sscanf("123", "", &value), 0);
    MR_TEST_EXPECT_EQ_INT(value, 73);
}

MR_TEST(sscanf_matrix, signed_numbers) {
    static const struct {
        const char *input, *format;
        int assignments, expected;
    } cases[] = {
        {     "0",     "%d", 1,    0},
        {    "73",     "%d", 1,   73},
        {   "-73",     "%d", 1,  -73},
        {   "+73",     "%d", 1,   73},
        {"  \t73",     "%d", 1,   73},
        {  "1234",    "%2d", 1,   12},
        {  "-123",    "%2d", 1,   -1},
        {   "12x",     "%d", 1,   12},
        {    "12",   "%d x", 1,   12},
        {  "100%",   "%d%%", 1,  100},
        {"skip 9", "%*s %d", 1,    9},
        {     "x",     "%d", 0, -999},
        {   "++5",     "%d", 0, -999},
        {    "73",     "%i", 1,   73},
        {  "0x20",     "%i", 1,   32},
        { "-0x10",     "%i", 1,  -16},
        {  "0755",     "%i", 1,  493},
        { "-0755",     "%i", 1, -493},
    };
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
        int value = -999;
        int ret = mr_sscanf(cases[i].input, cases[i].format, &value);
        if ((ret != cases[i].assignments) || (value != cases[i].expected)) {
            mr_printf("input='%s', format='%s'\n", cases[i].input,
                      cases[i].format);
        }
        MR_TEST_EXPECT_EQ_INT(ret, cases[i].assignments);
        MR_TEST_EXPECT_EQ_INT(value, cases[i].expected);
    }
}

MR_TEST(sscanf_matrix, unsigned_numbers) {
    static const struct {
        const char *input, *format;
        unsigned int expected;
    } cases[] = {
        {    "0",  "%u",       0U},
        {   "+5",  "%u",       5U},
        {   "-1",  "%u", UINT_MAX},
        { "1234", "%3u",     123U},
        {  "755",  "%o",    0755U},
        {  "1aF",  "%x",   0x1afU},
        {"0x1AF",  "%x",   0x1afU},
        { "0X1F",  "%x",      31U},
    };
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
        unsigned int value = 42U;
        int ret = mr_sscanf(cases[i].input, cases[i].format, &value);
        if ((ret != 1) || (value != cases[i].expected)) {
            mr_printf("input='%s', format='%s'\n", cases[i].input,
                      cases[i].format);
        }
        MR_TEST_EXPECT_EQ_INT(ret, 1);
        MR_TEST_EXPECT_EQ_UINT(value, cases[i].expected);
    }
}

MR_TEST(sscanf, integer_limits) {
    int lower, upper;
    unsigned int value;
    unsigned char byte;
    short small;
    int ret;

    ret = mr_sscanf("-2147483648 2147483647 4294967295 255 -32768",
                    "%d %d %u %hhu %hd", &lower, &upper, &value, &byte, &small);
    MR_TEST_ASSERT_EQ_INT(ret, 5);
    MR_TEST_EXPECT_EQ_INT(lower, INT_MIN);
    MR_TEST_EXPECT_EQ_INT(upper, INT_MAX);
    MR_TEST_EXPECT_EQ_UINT(value, UINT_MAX);
    MR_TEST_EXPECT_EQ_UINT(byte, UCHAR_MAX);
    MR_TEST_EXPECT_EQ_INT(small, SHRT_MIN);
}

MR_TEST(sscanf, width_and_whitespace) {
    int first, second;
    char word[8];

    MR_TEST_ASSERT_EQ_INT(mr_sscanf("1234", "%2d%d", &first, &second), 2);
    MR_TEST_EXPECT_EQ_INT(first, 12);
    MR_TEST_EXPECT_EQ_INT(second, 34);
    MR_TEST_ASSERT_EQ_INT(
        mr_sscanf("  7\t8 hello", "%d %d %7s", &first, &second, word), 3);
    MR_TEST_EXPECT_EQ_INT(first, 7);
    MR_TEST_EXPECT_EQ_INT(second, 8);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(word, "hello"), 0);
}

MR_TEST(sscanf, n_counts_whitespace) {
    int value, count = -1;
    char tail;

    /* Suppressed fields and %n consume no assignment slots. */
    MR_TEST_ASSERT_EQ_INT(mr_sscanf("  42x", "%d%n", &value, &count), 1);
    MR_TEST_EXPECT_EQ_INT(value, 42);
    MR_TEST_EXPECT_EQ_INT(count, 4);
    MR_TEST_ASSERT_EQ_INT(
        mr_sscanf("12:345%Z", "%*2d:%d%%%n%c", &value, &count, &tail), 2);
    MR_TEST_EXPECT_EQ_INT(value, 345);
    MR_TEST_EXPECT_EQ_INT(count, 7);
    MR_TEST_EXPECT_EQ_INT(tail, 'Z');
}

MR_TEST(sscanf_matrix, partial_assignment) {
    int first = -1, second = -2, count = -3;

    MR_TEST_EXPECT_EQ_INT(mr_sscanf("x", "y"), 0);
    MR_TEST_EXPECT_EQ_INT(mr_sscanf("12 x", "%d %d%n", &first, &second, &count),
                          1);
    MR_TEST_EXPECT_EQ_INT(first, 12);
    MR_TEST_EXPECT_EQ_INT(second, -2);
    MR_TEST_EXPECT_EQ_INT(count, -3);
    MR_TEST_EXPECT_EQ_INT(mr_sscanf("34zy", "%d x%n", &first, &count), 1);
    MR_TEST_EXPECT_EQ_INT(first, 34);
    MR_TEST_EXPECT_EQ_INT(count, -3);
}

MR_TEST(sscanf_matrix, strings_and_scansets) {
    static const struct {
        const char *input, *format, *expected;
    } cases[] = {
        {        "hello",      "%7s", "hello"},
        {       "abcdef",      "%3s",   "abc"},
        {"  hello world",      "%7s", "hello"},
        {     "hello123",  "%7[a-z]", "hello"},
        {       "123abc",  "%7[0-9]",   "123"},
        {       "abc123", "%7[^0-9]",   "abc"},
        {        "a b:c",   "%7[^:]",   "a b"},
    };
    char value[9];
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
        mr_size_t len = mr_strlen(cases[i].expected);
        mr_memset(value, 'X', sizeof(value));
        MR_TEST_ASSERT_EQ_INT(mr_sscanf(cases[i].input, cases[i].format, value),
                              1);
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(value, cases[i].expected, len + 1), 0);
        MR_TEST_EXPECT_EQ_INT(value[len + 1], 'X');
    }
    mr_memset(value, 'X', sizeof(value));
    MR_TEST_EXPECT_EQ_INT(mr_sscanf("123", "%7[^0-9]", value), 0);
    MR_TEST_EXPECT_EQ_INT(value[0], 'X');
}

MR_TEST(sscanf_matrix, chars_width) {
    char first[3] = {'X', 'X', 'X'};
    char second[3] = {'Y', 'Y', 'Y'};

    /* Unlike %s, %c preserves whitespace and does not append a terminator. */
    MR_TEST_ASSERT_EQ_INT(mr_sscanf(" abZ", "%2c%2c", first, second), 2);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(first, " aX", 3), 0);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(second, "bZY", 3), 0);
    MR_TEST_ASSERT_EQ_INT(mr_sscanf("abcd", "%2s%2s", first, second), 2);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(first, "ab", 3), 0);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(second, "cd", 3), 0);
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_SSCANF) */
